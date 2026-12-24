#include "packed.hpp"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <blake3.h>
#include <zstd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <future>
#include <memory>
#include <optional>
#include <utility>

#include "bytes.hpp"
#include "record_files.hpp"
#include "xgaze/camera.hpp"

namespace xgaze {
namespace {

// Higher levels are slower and pack noise no better (docs/measurements/dev-mac/2026-12-12-compress.md).
constexpr int kLevel = 1;
constexpr std::array kMagic{std::byte{'X'}, std::byte{'I'}, std::byte{'M'}, std::byte{'Z'}};
constexpr std::size_t kHead = 16;
constexpr std::size_t kPlainAtOnce = 16 << 20;
constexpr std::size_t kReadAtOnce = 8 << 20;

/// A block of version 0 holds records of version 1, 48 bytes of header and one byte a pixel; one of version 1 holds records of
/// version 2, 72 bytes of header and the pixels as their header says, all of one size.
struct Head {
  std::uint16_t version = 0;
  std::uint16_t images = 0;  // 0: the bytes as they were
  std::uint16_t width = 0, height = 0;
  std::uint32_t bytes = 0;  // of what the block holds
  std::size_t header() const noexcept { return version == 0 ? kImageHeaderBytesV1 : kImageHeaderBytes; }
  /// Of one image. In version 1 what is left of a record after its header.
  std::size_t pixels() const noexcept {
    if (version == 0) return std::size_t{width} * height;
    return images == 0 || bytes % images != 0 || bytes / images < kImageHeaderBytes ? 0 : bytes / images - kImageHeaderBytes;
  }
};

std::size_t record_bytes(std::span<const std::byte> start) noexcept {
  const auto header = unpack_image_header(start);
  return header ? image_header_bytes(start) + pixel_bytes(*header) : 0;
}

/// One zstd frame, with its own length and checksum in it.
void compressed(std::span<const std::byte> block, std::vector<std::byte>& out) {
  const std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> zstd(ZSTD_createCCtx(), ZSTD_freeCCtx);
  if (!zstd) throw std::bad_alloc();
  ZSTD_CCtx_setParameter(zstd.get(), ZSTD_c_compressionLevel, kLevel);
  ZSTD_CCtx_setParameter(zstd.get(), ZSTD_c_checksumFlag, 1);
  const std::size_t at = out.size(), most = ZSTD_compressBound(block.size());
  out.resize(at + most);
  const std::size_t size = ZSTD_compress2(zstd.get(), out.data() + at, most, block.data(), block.size());
  if (ZSTD_isError(size)) throw PackError(std::string("zstd: ") + ZSTD_getErrorName(size));
  out.resize(at + size);
}

std::vector<std::byte> begun(const Head& head, std::size_t size) {
  std::vector<std::byte> block(size);
  ByteWriter to(block.data());
  to.put(kMagic), to.put(head.version), to.put(head.images), to.put(head.width), to.put(head.height), to.put(head.bytes);
  return block;
}

void pack_plain(std::span<const std::byte> bytes, std::vector<std::byte>& out) {
  for (; !bytes.empty(); bytes = bytes.subspan(std::min(bytes.size(), kPlainAtOnce))) {
    const auto some = bytes.first(std::min(bytes.size(), kPlainAtOnce));
    auto block = begun({.bytes = static_cast<std::uint32_t>(some.size())}, kHead + some.size());
    std::copy(some.begin(), some.end(), block.begin() + kHead);
    compressed(block, out);
  }
}

/// Images that all have as many pixels: their headers, the picture they have in common, and what each differs from it by.
/// Most of an image's bytes are the same from one to the next but for the noise, and no packer can shrink that;
/// the mean of many carries hardly any noise of its own into the difference, as the image before would.
/// Bytes, not pixels: a deeper pixel's bytes are taken one by one alike, and come back as they were.
void pack_images(std::span<const std::byte> bytes, std::size_t record, std::vector<std::byte>& out) {
  const ImageHeader first = *unpack_image_header(bytes);
  const std::size_t header = image_header_bytes(bytes);
  const Head head{header == kImageHeaderBytesV1 ? kPackedVersion : kPackedVersionDeep, static_cast<std::uint16_t>(bytes.size() / record),
                  first.width, first.height, static_cast<std::uint32_t>(bytes.size())};
  const std::size_t pixels = record - header, n = head.images;
  auto block = begun(head, kHead + n * header + (n + 1) * pixels);
  std::vector<std::uint16_t> sum(pixels);  // 32 images of 255 fit
  static_assert(kBlockImages * 255 + kBlockImages / 2 <= 0xFFFF);
  const auto image = [&](std::size_t k) { return reinterpret_cast<const std::uint8_t*>(bytes.data() + k * record + header); };
  for (std::size_t k = 0; k < n; ++k) {
    std::memcpy(block.data() + kHead + k * header, bytes.data() + k * record, header);
    const std::uint8_t* const from = image(k);
    for (std::size_t p = 0; p < pixels; ++p) sum[p] = static_cast<std::uint16_t>(sum[p] + from[p]);
  }
  auto* const common = reinterpret_cast<std::uint8_t*>(block.data() + kHead + n * header);
  for (std::size_t p = 0; p < pixels; ++p) common[p] = static_cast<std::uint8_t>((sum[p] + n / 2) / n);
  for (std::size_t k = 0; k < n; ++k) {
    const std::uint8_t* const from = image(k);
    std::uint8_t* const to = common + (k + 1) * pixels;
    for (std::size_t p = 0; p < pixels; ++p) to[p] = static_cast<std::uint8_t>(from[p] - common[p]);
  }
  compressed(block, out);
}

/// The frames of a packed file, one after another.
class Frames {
 public:
  explicit Frames(int fd, const Tap& stored = nullptr) : fd_(fd), stored_(stored) {}
  /// Nothing at the file's end.
  std::optional<std::vector<std::byte>> next() {
    for (;;) {
      const std::size_t size = held_.empty() ? 0 : ZSTD_findFrameCompressedSize(held_.data(), held_.size());
      if (!held_.empty() && !ZSTD_isError(size)) {
        std::vector<std::byte> frame(held_.begin(), held_.begin() + static_cast<std::ptrdiff_t>(size));
        held_.erase(held_.begin(), held_.begin() + static_cast<std::ptrdiff_t>(size));
        return frame;
      }
      if (held_.size() > ZSTD_compressBound(kHead + kMostInBlock)) throw PackError("what is in it is no packed video");
      const std::size_t had = held_.size();
      held_.resize(had + kReadAtOnce);
      held_.resize(had + read_from(fd_, std::span(held_).subspan(had)));
      if (stored_ && held_.size() > had) stored_(std::span(held_).subspan(had));
      if (held_.size() > had) continue;
      if (held_.empty()) return std::nullopt;
      throw PackError("it is cut short, or damaged");
    }
  }

 private:
  const int fd_;
  const Tap stored_;
  std::vector<std::byte> held_;
};

/// Does `work` on each thing `next` gives, some at a time, and hands the results to `give` in order.
template <class Thing>
void in_parallel(int threads, const std::function<std::optional<Thing>()>& next, std::vector<std::byte> (*work)(std::span<const std::byte>),
                 const std::function<void(std::span<const std::byte>)>& give, const std::function<void()>& between) {
  for (bool more = true; more;) {
    std::vector<Thing> things;
    while (more && things.size() < static_cast<std::size_t>(std::max(1, threads))) {
      if (between) between();
      if (auto one = next()) things.push_back(std::move(*one));
      else more = false;
    }
    std::vector<std::future<std::vector<std::byte>>> done;
    for (const Thing& one : things) {
      done.push_back(std::async(things.size() > 1 ? std::launch::async : std::launch::deferred, [work, &one] { return work(one); }));
    }
    for (auto& one : done) give(one.get());  // a throw waits for the others first, as their futures go
  }
}

void unpack(int from, int threads, const std::function<void(std::span<const std::byte>)>& give, const std::function<void()>& between,
            const Tap& stored = nullptr) {
  Frames frames(from, stored);
  in_parallel<std::vector<std::byte>>(threads, [&] { return frames.next(); }, unpack_block, give, between);
}

}  // namespace

void forget_cached(int fd) noexcept {
#ifdef __linux__
  posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
#else
  fcntl(fd, F_NOCACHE, 1);
  struct stat is;
  if (fstat(fd, &is) != 0 || is.st_size == 0) return;
  void* const all = mmap(nullptr, static_cast<std::size_t>(is.st_size), PROT_READ, MAP_SHARED, fd, 0);
  if (all == MAP_FAILED) return;
  msync(all, static_cast<std::size_t>(is.st_size), MS_INVALIDATE);
  munmap(all, static_cast<std::size_t>(is.st_size));
#endif
}

std::size_t read_from(int fd, std::span<std::byte> out) {
  std::size_t got = 0;
  while (got < out.size()) {
    const ssize_t some = ::read(fd, out.data() + got, out.size() - got);
    if (some == 0) break;
    if (some > 0) got += static_cast<std::size_t>(some);
    else if (errno != EINTR) throw PackError(std::string("cannot be read: ") + std::strerror(errno), errno);
  }
  return got;
}

std::size_t block_bytes(std::span<const std::byte> start) noexcept {
  const std::size_t record = record_bytes(start);
  return record == 0 || record > kMostInBlock ? kPlainAtOnce : record * std::min(kBlockImages, kMostInBlock / record);
}

std::vector<std::byte> pack_block(std::span<const std::byte> bytes) {
  std::vector<std::byte> out;
  const std::size_t record = record_bytes(bytes);
  std::size_t whole = 0;  // records alike in size, from the first on
  if (record > 0 && record <= kMostInBlock) {
    const std::size_t most = std::min(kBlockImages, kMostInBlock / record) * record;
    const std::size_t header = image_header_bytes(bytes);
    while (whole < most && bytes.size() - whole >= record && record_bytes(bytes.subspan(whole)) == record &&
           image_header_bytes(bytes.subspan(whole)) == header) {
      whole += record;
    }
  }
  if (whole > 0) pack_images(bytes.first(whole), record, out);
  pack_plain(bytes.subspan(whole), out);
  return out;
}

std::vector<std::byte> unpack_block(std::span<const std::byte> frame) {
  const unsigned long long size = ZSTD_getFrameContentSize(frame.data(), frame.size());
  // A block of images is more than it holds by their common picture and its own head.
  if (size == ZSTD_CONTENTSIZE_UNKNOWN || size == ZSTD_CONTENTSIZE_ERROR || size < kHead || size > kHead + 2 * kMostInBlock) {
    throw PackError("what is in it is no packed video");
  }
  std::vector<std::byte> block(size);
  const std::size_t got = ZSTD_decompress(block.data(), block.size(), frame.data(), frame.size());
  if (ZSTD_isError(got) || got != block.size()) throw PackError("it is damaged");
  Head head;
  auto magic = kMagic;
  ByteReader from(block.data());
  from.get(magic), from.get(head.version), from.get(head.images), from.get(head.width), from.get(head.height), from.get(head.bytes);
  if (magic != kMagic || (head.version != kPackedVersion && head.version != kPackedVersionDeep)) {
    throw PackError("what is in it is no packed video of a known version");
  }
  const std::size_t n = head.images, pixels = head.pixels(), header = head.header(), record = header + pixels;
  if (head.bytes > kMostInBlock || (n > 0 && pixels == 0) || (n == 0 && head.version != kPackedVersion) || block.size() != (n == 0 ? kHead + head.bytes : kHead + n * record + pixels) ||
      (n > 0 && head.bytes != n * record)) {
    throw PackError("what is in it does not add up");
  }
  if (n == 0) return {block.begin() + kHead, block.end()};
  std::vector<std::byte> out(head.bytes);
  const auto* const common = reinterpret_cast<const std::uint8_t*>(block.data() + kHead + n * header);
  for (std::size_t k = 0; k < n; ++k) {
    std::memcpy(out.data() + k * record, block.data() + kHead + k * header, header);
    const std::uint8_t* const less = common + (k + 1) * pixels;
    auto* const to = reinterpret_cast<std::uint8_t*>(out.data() + k * record + header);
    for (std::size_t p = 0; p < pixels; ++p) to[p] = static_cast<std::uint8_t>(less[p] + common[p]);
  }
  return out;
}

Sum pack(int from, int threads, const std::function<void(std::span<const std::byte>)>& give, const std::function<void()>& between) {
  Sum sum;
  Crc32 crc;
  std::vector<std::byte> start(kImageHeaderBytes);  // read already, and part of the first block
  start.resize(read_from(from, start));
  const std::size_t at_once = block_bytes(start);
  const auto next = [&]() -> std::optional<std::vector<std::byte>> {
    std::vector<std::byte> bytes = std::exchange(start, {});
    const std::size_t had = bytes.size();
    bytes.resize(at_once);
    bytes.resize(had + read_from(from, std::span(bytes).subspan(had)));
    if (bytes.empty()) return std::nullopt;
    crc.add(bytes);
    sum.bytes += bytes.size();
    return bytes;
  };
  in_parallel<std::vector<std::byte>>(threads, next, pack_block, give, between);
  sum.crc32 = crc.value();
  return sum;
}

Sum unpacked_sum(int from, int threads, const std::function<void()>& between, const Tap& stored) {
  Sum sum;
  Crc32 crc;
  unpack(from, threads, [&](std::span<const std::byte> bytes) { crc.add(bytes), sum.bytes += bytes.size(); }, between, stored);
  sum.crc32 = crc.value();
  return sum;
}

Sum plain_sum(int from, const std::function<void()>& between, const Tap& stored) {
  Sum sum;
  Crc32 crc;
  std::vector<std::byte> bytes(kReadAtOnce);
  while (const std::size_t got = read_from(from, bytes)) {
    crc.add(std::span(bytes).first(got));
    if (stored) stored(std::span(bytes).first(got));
    sum.bytes += got;
    if (between) between();
  }
  sum.crc32 = crc.value();
  return sum;
}

void unpack(int from, int threads, const std::function<void(std::span<const std::byte>)>& give) { unpack(from, threads, give, nullptr); }

struct Blake3::State {
  blake3_hasher hasher;
};
Blake3::Blake3() : state_(new State) { blake3_hasher_init(&state_->hasher); }
Blake3::~Blake3() { delete state_; }
void Blake3::add(std::span<const std::byte> bytes) noexcept { blake3_hasher_update(&state_->hasher, bytes.data(), bytes.size()); }
std::string Blake3::hex() const {
  std::array<std::uint8_t, BLAKE3_OUT_LEN> out;
  blake3_hasher_finalize(&state_->hasher, out.data(), out.size());
  std::string text;
  for (const std::uint8_t b : out) text += "0123456789abcdef"[b >> 4], text += "0123456789abcdef"[b & 15];
  return text;
}

}  // namespace xgaze
