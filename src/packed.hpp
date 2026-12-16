#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

/// Raw video made smaller without loss, by `docs/contracts/xeyes-files.md` ("Packed video"): blocks of some images, each
/// less the picture they have in common, and each block one zstd frame. `wl_xeyes/packed.py` reads it too.
/// **Any bytes come back as they were**, whole records or not.
namespace xeyes {

/// A block's version: 0 holds raw video's records of version 1, 1 those of version 2. Bytes as they were are 0.
inline constexpr std::uint16_t kPackedVersion = 0;
inline constexpr std::uint16_t kPackedVersionDeep = 1;
inline constexpr std::size_t kBlockImages = 32;
/// The most a block holds, unpacked. A reader need never take more memory than this for one.
inline constexpr std::size_t kMostInBlock = 128 << 20;

/// What a file held when it was written: `bytes` and `crc32` of its description.
struct Sum {
  std::uint64_t bytes = 0;
  std::uint32_t crc32 = 0;
  bool operator==(const Sum&) const = default;
};

/// BLAKE3's 32-byte hash (its reference C implementation, portable code only), as lowercase hex: the sums in a session's `DONE`.
class Blake3 {
 public:
  Blake3();
  ~Blake3();
  Blake3(const Blake3&) = delete;
  Blake3& operator=(const Blake3&) = delete;
  void add(std::span<const std::byte> bytes) noexcept;
  std::string hex() const;

 private:
  struct State;
  State* state_;
};

/// Called with each piece of a file as it is read, as it lies there: to hash what is stored while it is read back.
using Tap = std::function<void(std::span<const std::byte>)>;

/// Not a packed file, or not a whole one; or a file that could not be read (`error` is `errno`).
struct PackError : std::runtime_error {
  explicit PackError(const std::string& why, int its_error = 0) : std::runtime_error(why), error(its_error) {}
  int error;
};

/// How much of a file of raw video to pack at once, from its first bytes: whole records.
std::size_t block_bytes(std::span<const std::byte> start) noexcept;

/// The packed form of some bytes of a file, from the start of a record on.
std::vector<std::byte> pack_block(std::span<const std::byte> bytes);
/// What one frame holds. Throws `PackError`.
std::vector<std::byte> unpack_block(std::span<const std::byte> frame);

/// Reads a file of raw video from where `from` stands, packs it, and gives the packed bytes in order. Returns the sum of what it read.
/// `between` is called often, and may throw. Throws `PackError` if `from` cannot be read.
Sum pack(int from, int threads, const std::function<void(std::span<const std::byte>)>& give, const std::function<void()>& between);
/// The sum of what a packed file holds. Throws `PackError`.
Sum unpacked_sum(int from, int threads, const std::function<void()>& between, const Tap& stored = nullptr);
/// The sum of a file as it is. Throws `PackError`.
Sum plain_sum(int from, const std::function<void()>& between, const Tap& stored = nullptr);

/// Writes a packed file out as the raw video it was made from.
void unpack(int from, int threads, const std::function<void(std::span<const std::byte>)>& give);

/// Has the next reading of this file come from its drive, or over the network from its storage, and not from this PC's memory:
/// what was just written lies there still, whatever became of it on the way. Only what was synced can be let go.
void forget_cached(int fd) noexcept;

/// As many bytes as there are, up to all of `out`. Throws `PackError`.
std::size_t read_from(int fd, std::span<std::byte> out);

}  // namespace xeyes
