#include "xeyes/live.hpp"

#include <bit>
#include <cmath>
#include <concepts>
#include <type_traits>

namespace xeyes::live {
namespace {

constexpr std::array kMagic{std::byte{'X'}, std::byte{'E'}, std::byte{'Y'}, std::byte{'E'}};
constexpr std::uint8_t kFlags = kInStep | kClockTrusted | kArrivalTime;

/// Writes little-endian on any machine. Its caller has checked that everything fits.
class Writer {
 public:
  explicit Writer(std::byte* at) : at_(at) {}

  template <std::integral T>
  void put(T value) {
    const auto bits = static_cast<std::uint64_t>(value);
    for (std::size_t n = 0; n < sizeof(T); ++n) *at_++ = static_cast<std::byte>(bits >> (8 * n) & 0xFF);
  }
  template <class E>
    requires std::is_enum_v<E>
  void put(E value) {
    put(static_cast<std::underlying_type_t<E>>(value));
  }
  /// Every NaN as the one NaN, so a message has one set of bytes.
  void put(float value) { put(std::isnan(value) ? 0x7FC00000U : std::bit_cast<std::uint32_t>(value)); }
  void put(const std::array<float, 2>& pair) {
    put(pair[0]);
    put(pair[1]);
  }

 private:
  std::byte* at_;
};

class Reader {
 public:
  explicit Reader(const std::byte* at) : at_(at) {}

  template <std::integral T>
  void get(T& value) {
    std::uint64_t bits = 0;
    for (std::size_t n = 0; n < sizeof(T); ++n) bits |= std::to_integer<std::uint64_t>(*at_++) << (8 * n);
    value = static_cast<T>(bits);
  }
  template <class E>
    requires std::is_enum_v<E>
  void get(E& value) {  // a number outside the list is kept, for `allowed` to refuse
    std::underlying_type_t<E> number{};
    get(number);
    value = static_cast<E>(number);
  }
  void get(float& value) {
    std::uint32_t bits = 0;
    get(bits);
    value = std::bit_cast<float>(bits);
  }
  void get(std::array<float, 2>& pair) {
    get(pair[0]);
    get(pair[1]);
  }
  void skip(std::size_t bytes) { at_ += bytes; }

 private:
  const std::byte* at_;
};

void put(Writer& to, const EyeSample& e) {
  to.put(e.fine_mark);
  to.put(e.coarse_mark);
  to.put(e.said_by);
  to.put(e.lamp);
  to.put(e.fine);
  to.put(e.coarse);
  to.put(e.fine_confidence);
  to.put(e.coarse_confidence);
  to.put(e.pupil_mm);
  to.put(e.lid_upper_mm);
  to.put(e.lid_lower_mm);
  to.put(e.torsion_deg);
  to.put(e.p1);
  to.put(std::uint32_t{0});
}

void get(Reader& from, EyeSample& e) {
  from.get(e.fine_mark);
  from.get(e.coarse_mark);
  from.get(e.said_by);
  from.get(e.lamp);
  from.get(e.fine);
  from.get(e.coarse);
  from.get(e.fine_confidence);
  from.get(e.coarse_confidence);
  from.get(e.pupil_mm);
  from.get(e.lid_upper_mm);
  from.get(e.lid_lower_mm);
  from.get(e.torsion_deg);
  from.get(e.p1);
  from.skip(4);
}

/// A number beside a good mark, none beside any other.
bool allowed(Mark mark, const std::array<float, 2>& pair, float confidence) {
  if (mark == Mark::good) {
    return std::isfinite(pair[0]) && std::isfinite(pair[1]) && confidence >= 0 && confidence <= 1;
  }
  return mark <= Mark::no_image && std::isnan(pair[0]) && std::isnan(pair[1]) && confidence == 0;
}

/// Marks about the whole eye: neither signal can be good, and there is no P1 to report.
bool whole_eye(Mark mark) {
  return mark == Mark::blink || mark == Mark::p1_lost || mark == Mark::late || mark == Mark::no_image;
}

bool allowed(const EyeSample& e) {
  if (!allowed(e.fine_mark, e.fine, e.fine_confidence)) return false;
  if (!allowed(e.coarse_mark, e.coarse, e.coarse_confidence)) return false;
  if (e.said_by != SaidBy::measured && e.said_by != SaidBy::inferred) return false;
  if (e.lamp == 0) return false;
  for (const float v : {e.pupil_mm, e.lid_upper_mm, e.lid_lower_mm, e.torsion_deg, e.p1[0], e.p1[1]}) {
    if (std::isinf(v)) return false;
  }
  if (whole_eye(e.fine_mark) || whole_eye(e.coarse_mark)) {
    if (e.fine_mark == Mark::good || e.coarse_mark == Mark::good) return false;
    if (!std::isnan(e.p1[0]) || !std::isnan(e.p1[1])) return false;
  }
  const bool blink = e.fine_mark == Mark::blink || e.coarse_mark == Mark::blink;
  return !(blink && e.said_by == SaidBy::inferred);
}

/// The contract's "What is refused", but for the magic, the version and the length.
bool allowed(const Message& message) {
  if (message.count < 1 || message.count > kMaxSamples) return false;
  if (message.tracker != Tracker::wl_xeyes && message.tracker != Tracker::openiris) return false;
  for (const float scale : message.um_per_px) {
    if (!std::isnan(scale) && !(std::isfinite(scale) && scale > 0)) return false;
  }
  for (std::size_t n = 0; n < message.count; ++n) {
    const Sample& s = message.samples[n];
    if (n > 0 && s.pulse >= message.samples[n - 1].pulse) return false;
    if (s.barcode > Barcode::unknown || (s.flags & ~kFlags) != 0) return false;
    if (!allowed(s.left) || !allowed(s.right)) return false;
  }
  return true;
}

}  // namespace

std::size_t pack(const Message& message, std::span<std::byte> out) noexcept {
  const std::size_t size = kHeaderBytes + message.count * kSampleBytes;
  if (!allowed(message) || out.size() < size) return 0;
  Writer to(out.data());
  for (const std::byte b : kMagic) to.put(std::to_integer<std::uint8_t>(b));
  to.put(kFormatVersion);
  to.put(message.count);
  to.put(message.tracker);
  for (const std::uint16_t part : message.version) to.put(part);
  to.put(message.setup);
  to.put(message.settings);
  to.put(message.run);
  to.put(message.rate_hz);
  to.put(std::uint16_t{0});
  to.put(message.um_per_px);
  to.put(std::uint32_t{0});
  to.put(message.sent_ns);
  for (std::size_t n = 0; n < message.count; ++n) {
    const Sample& s = message.samples[n];
    to.put(s.pulse);
    to.put(s.mid_ns);
    to.put(s.error_ns);
    to.put(s.gap);
    to.put(s.barcode);
    to.put(s.flags);
    put(to, s.left);
    put(to, s.right);
  }
  return size;
}

std::optional<Message> unpack(std::span<const std::byte> data) noexcept {
  if (data.size() < kHeaderBytes) return std::nullopt;
  for (std::size_t n = 0; n < kMagic.size(); ++n) {
    if (data[n] != kMagic[n]) return std::nullopt;
  }
  Reader from(data.data() + kMagic.size());
  std::uint16_t version = 0;
  from.get(version);
  if (version != kFormatVersion) return std::nullopt;
  std::optional<Message> result(std::in_place);
  Message& message = *result;
  from.get(message.count);
  // The count bounds the loop below, so it is checked before it is used.
  if (message.count > kMaxSamples || data.size() != kHeaderBytes + message.count * kSampleBytes) return std::nullopt;
  from.get(message.tracker);
  for (std::uint16_t& part : message.version) from.get(part);
  from.get(message.setup);
  from.get(message.settings);
  from.get(message.run);
  from.get(message.rate_hz);
  from.skip(2);
  from.get(message.um_per_px);
  from.skip(4);
  from.get(message.sent_ns);
  for (std::size_t n = 0; n < message.count; ++n) {
    Sample& s = message.samples[n];
    from.get(s.pulse);
    from.get(s.mid_ns);
    from.get(s.error_ns);
    from.get(s.gap);
    from.get(s.barcode);
    from.get(s.flags);
    s.flags &= kFlags;
    get(from, s.left);
    get(from, s.right);
  }
  if (!allowed(message)) return std::nullopt;
  return result;
}

}  // namespace xeyes::live
