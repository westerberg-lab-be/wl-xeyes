#include "xgaze/live.hpp"

#include <cmath>

#include "bytes.hpp"

namespace xgaze::live {
namespace {

constexpr std::array kMagic{std::byte{'X'}, std::byte{'E'}, std::byte{'Y'}, std::byte{'E'}};
constexpr std::uint8_t kFlags = kInStep | kClockTrusted | kArrivalTime;

void put(ByteWriter& to, const EyeSample& e) {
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
  to.put(e.pulse_mark);
  to.put(std::array<std::uint8_t, 3>{});
}

void get(ByteReader& from, EyeSample& e) {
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
  from.get(e.pulse_mark);
  if (e.pulse_mark > PulseMark::not_certain) e.pulse_mark = PulseMark::not_stated;  // never refused for it
  from.skip(3);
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
  if (e.lamp == 0 || e.pulse_mark > PulseMark::not_certain) return false;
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
  if (message.tracker != Tracker::wl_xgaze && message.tracker != Tracker::openiris) return false;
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
  ByteWriter to(out.data());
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
  to.put(message.optical_setup);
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
  ByteReader from(data.data() + kMagic.size());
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
  from.get(message.optical_setup);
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

}  // namespace xgaze::live
