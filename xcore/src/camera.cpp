#include "xcore/camera.hpp"

#include <unistd.h>

#include <algorithm>
#include <array>
#include <limits>
#include <thread>
#include <utility>

#include "xcore/bytes.hpp"
#include "xcore/only_camera_errors.hpp"

namespace xcore {
namespace {

constexpr std::array kMagic{std::byte{'X'}, std::byte{'I'}, std::byte{'M'}, std::byte{'G'}};

bool allowed(const ImageHeader& h) {
  return (h.eye == Eye::left || h.eye == Eye::right) && h.barcode <= Barcode::unknown && h.width > 0 && h.height > 0 &&
         fits(h.format, h.bits);
}

/// How many bits a pixel takes in a packed format; 0 in one that is not packed.
unsigned packed_bits(PixelFormat format) noexcept {
  return format == PixelFormat::mono10p ? 10 : format == PixelFormat::mono12p ? 12 : 0;
}

class RealClock final : public Clock {
 public:
  std::int64_t now() const noexcept override {
    return std::chrono::nanoseconds(std::chrono::steady_clock::now().time_since_epoch()).count();
  }
  void wait_until(std::int64_t ns) noexcept override {
    std::this_thread::sleep_until(std::chrono::steady_clock::time_point(std::chrono::nanoseconds(ns)));
  }
};

}  // namespace

std::optional<PixelFormat> pixel_format_named(std::string_view name) noexcept {
  for (const PixelFormat one : {PixelFormat::mono8, PixelFormat::mono10p, PixelFormat::mono12p, PixelFormat::mono16}) {
    if (name == name_of(one)) return one;
  }
  return std::nullopt;
}

std::string_view name_of(PixelFormat format) noexcept {
  switch (format) {
    case PixelFormat::mono8: return "mono8";
    case PixelFormat::mono10p: return "mono10p";
    case PixelFormat::mono12p: return "mono12p";
    case PixelFormat::mono16: return "mono16";
  }
  return "unknown";
}

bool fits(PixelFormat format, std::uint8_t bits) noexcept {
  switch (format) {
    case PixelFormat::mono8: return bits == 8;
    case PixelFormat::mono10p: return bits == 10;
    case PixelFormat::mono12p: return bits == 12;
    case PixelFormat::mono16: return bits == 10 || bits == 12 || bits == 16;
  }
  return false;
}

std::size_t pixel_bytes(std::uint16_t width, std::uint16_t height, PixelFormat format) noexcept {
  const std::size_t count = std::size_t{width} * height;
  if (const unsigned bits = packed_bits(format)) return (count * bits + 7) / 8;
  return format == PixelFormat::mono16 ? 2 * count : count;
}

std::size_t pack(const ImageHeader& h, std::span<std::byte> out) noexcept {
  if (!allowed(h) || out.size() < kImageHeaderBytes) return 0;
  ByteWriter to(out.data());
  to.put(kMagic);
  to.put(kImageVersion);
  to.put(h.eye);
  to.put(h.barcode);
  to.put(h.frame);
  to.put(h.pulse);
  to.put(h.camera_ns);
  to.put(h.exposure_ns);
  to.put(h.width);
  to.put(h.height);
  to.put(h.arrived_ns);
  to.put(h.bits);
  to.put(h.format);
  to.put(h.lines);
  to.put(h.lines_read);
  to.put(std::uint16_t{0});
  to.put(h.triggers);
  to.put(h.gain_mdb);
  to.put(std::uint32_t{0});
  return kImageHeaderBytes;
}

std::size_t image_header_bytes(std::span<const std::byte> data) noexcept {
  if (data.size() < kImageHeaderLeast) return 0;
  ByteReader from(data.data());
  auto magic = kMagic;
  std::uint16_t version = 0;
  from.get(magic);
  from.get(version);
  if (magic != kMagic) return 0;
  return version == 1 ? kImageHeaderBytesV1 : version == kImageVersion ? kImageHeaderBytes : 0;
}

std::optional<ImageHeader> unpack_image_header(std::span<const std::byte> data) noexcept {
  const std::size_t size = image_header_bytes(data);
  if (size == 0 || data.size() < size) return std::nullopt;
  ByteReader from(data.data() + 6);
  ImageHeader h;
  from.get(h.eye);
  from.get(h.barcode);
  from.get(h.frame);
  from.get(h.pulse);
  from.get(h.camera_ns);
  from.get(h.exposure_ns);
  from.get(h.width);
  from.get(h.height);
  from.get(h.arrived_ns);
  if (size == kImageHeaderBytes) {
    std::uint16_t reserved = 0;
    std::uint32_t more = 0;
    from.get(h.bits);
    from.get(h.format);
    from.get(h.lines);
    from.get(h.lines_read);
    from.get(reserved);
    from.get(h.triggers);
    from.get(h.gain_mdb);
    from.get(more);
  }
  if (!allowed(h)) return std::nullopt;
  return h;
}

std::uint16_t pixel_value(std::span<const std::uint8_t> pixels, PixelFormat format, std::size_t k) noexcept {
  if (format == PixelFormat::mono8) return pixels[k];
  if (format == PixelFormat::mono16) return static_cast<std::uint16_t>(pixels[2 * k] | pixels[2 * k + 1] << 8);
  const unsigned bits = packed_bits(format);
  const std::size_t first = k * bits;  // its lowest bit in the string
  const std::size_t byte = first / 8;
  // Two bytes hold it, or three: 10 or 12 bits beginning anywhere in a byte.
  std::uint32_t word = pixels[byte];
  if (byte + 1 < pixels.size()) word |= std::uint32_t{pixels[byte + 1]} << 8;
  if (byte + 2 < pixels.size()) word |= std::uint32_t{pixels[byte + 2]} << 16;
  return static_cast<std::uint16_t>(word >> (first % 8) & ((1U << bits) - 1));
}

void to_eight(std::span<const std::uint8_t> pixels, PixelFormat format, std::uint8_t bits, std::span<std::uint8_t> out) noexcept {
  const std::size_t count = out.size();
  if (format == PixelFormat::mono8) {
    std::copy_n(pixels.begin(), std::min(count, pixels.size()), out.begin());
    return;
  }
  std::size_t k = 0;
  if (format == PixelFormat::mono10p) {  // four in five bytes: pixel n of them from bit 2n of byte n on
    for (; k + 4 <= count; k += 4) {
      const std::uint8_t* const at = pixels.data() + k / 4 * 5;
      for (std::size_t n = 0; n < 4; ++n) {
        const unsigned value = (at[n] >> (2 * n) | at[n + 1] << (8 - 2 * n)) & 0x3FF;
        out[k + n] = static_cast<std::uint8_t>(value >> 2);
      }
    }
  } else if (format == PixelFormat::mono12p) {  // two in three bytes: the second's highest 8 are the third byte
    for (; k + 2 <= count; k += 2) {
      const std::uint8_t* const at = pixels.data() + k / 2 * 3;
      out[k] = static_cast<std::uint8_t>((at[0] | (at[1] & 0x0F) << 8) >> 4);
      out[k + 1] = at[2];
    }
  } else {
    const unsigned shift = bits - 8U;
    for (; k < count; ++k) out[k] = static_cast<std::uint8_t>((pixels[2 * k] | pixels[2 * k + 1] << 8) >> shift);
  }
  for (; k < count; ++k) out[k] = static_cast<std::uint8_t>(pixel_value(pixels, format, k) >> (bits - 8U));
}

void lay_out(std::span<const std::uint16_t> values, PixelFormat format, std::span<std::uint8_t> out) noexcept {
  std::fill(out.begin(), out.end(), std::uint8_t{0});
  for (std::size_t k = 0; k < values.size(); ++k) {
    const std::uint16_t value = values[k];
    if (format == PixelFormat::mono8) {
      out[k] = static_cast<std::uint8_t>(value);
    } else if (format == PixelFormat::mono16) {
      out[2 * k] = static_cast<std::uint8_t>(value), out[2 * k + 1] = static_cast<std::uint8_t>(value >> 8);
    } else {
      const unsigned bits = packed_bits(format);
      for (unsigned b = 0; b < bits; ++b) {
        const std::size_t at = k * bits + b;
        if (value >> b & 1U) out[at / 8] = static_cast<std::uint8_t>(out[at / 8] | 1U << (at % 8));
      }
    }
  }
}

Clock& real_clock() noexcept {
  static RealClock clock;
  return clock;
}

void SteppedClock::wait_until(std::int64_t ns) noexcept {
  std::int64_t now = now_.load();
  while (now < ns && !now_.compare_exchange_weak(now, ns)) {
  }
}

void Descriptor::reset(int fd) noexcept {
  if (fd_ >= 0) close(fd_);
  fd_ = fd;
}

Camera::Camera(CameraFacts facts) : facts_(std::move(facts)) {
  const auto holds = [](std::int64_t size) { return size > 0 && size <= 0xFFFF; };
  if (!holds(facts_.width) || !holds(facts_.height)) {
    throw CameraError(facts_.name + ": an image of " + std::to_string(facts_.width) + " x " +
                      std::to_string(facts_.height) + " fits no record");
  }
  if (facts_.bits < 8 || facts_.bits > 16 || !xcore::fits(facts_.pixel_format, static_cast<std::uint8_t>(facts_.bits))) {
    throw CameraError(facts_.name + ": " + std::to_string(facts_.bits) + " bits in " + std::string(name_of(facts_.pixel_format)) +
                      ", which a record cannot hold: mono8 is 8, mono10p 10, mono12p 12, mono16 10, 12 or 16");
  }
}

void Camera::open() {
  if (state_ != State::closed) throw CameraError(facts_.name + ": already open");
  only_camera_errors(facts_.name, [this] { do_open(); });
  state_ = State::open;
  over_ = Ended{"not armed"};
}

bool Camera::set(std::string_view name, double value) noexcept { return do_set(name, value); }

void Camera::arm() {
  if (state_ != State::open) throw CameraError(facts_.name + (armed() ? ": already armed" : ": not open"));
  only_camera_errors(facts_.name, [this] { do_arm(); });
  state_ = State::armed;
  over_ = Waited{};
}

Next Camera::next(std::chrono::nanoseconds wait) noexcept {
  if (!std::holds_alternative<Waited>(over_)) return over_;
  const Next next = do_next(wait);
  const bool goes_on = std::visit(Answers{[](const Image&) { return true; }, [](const Waited&) { return true; }, [](const Broken&) { return true; },
                                          [](const Lost&) { return false; }, [](const Ended&) { return false; }}, next);
  if (!goes_on) over_ = next;
  return next;
}

void Camera::stop() noexcept {
  if (state_ != State::closed) do_stop();
  state_ = State::closed;
  over_ = Ended{"stopped"};
}

std::string_view Camera::refuses(const std::optional<ImageHeader>& header) const noexcept {
  if (!header) return "not an image record";
  if (header->width != facts_.width || header->height != facts_.height) return "an image of another size";
  if (header->format != facts_.pixel_format || header->bits != facts_.bits) return "an image of another pixel format";
  return {};
}

std::int64_t Camera::until(std::int64_t now, std::chrono::nanoseconds wait) noexcept {
  constexpr std::int64_t kEnd = std::numeric_limits<std::int64_t>::max();
  if (wait.count() <= 0) return now;
  return now > kEnd - wait.count() ? kEnd : now + wait.count();
}

}  // namespace xcore
