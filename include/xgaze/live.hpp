#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

#include "xcore/barcode.hpp"

/// The live sample: what the tracker sends wl-xcon for every image pulse.
/// `docs/contracts/live-sample.md` is the format, byte by byte, and what is refused;
/// `wl_xgaze/live.py` is the same in Python. Nothing here comes from OpenIris's message.
namespace xgaze::live {

inline constexpr std::uint16_t kFormatVersion = 1;
inline constexpr std::size_t kMaxSamples = 5;
inline constexpr std::size_t kHeaderBytes = 48;
inline constexpr std::size_t kSampleBytes = 136;
inline constexpr std::size_t kMaxBytes = kHeaderBytes + kMaxSamples * kSampleBytes;  // 728
using xcore::kErrorUnknown;
inline constexpr std::uint16_t kGapMax = 0xFFFF;
inline constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

enum class Mark : std::uint8_t {
  good = 0,
  blink = 1,
  p1_lost = 2,
  p4_lost = 3,
  pupil_lost = 4,
  late = 5,
  not_believable = 6,
  no_image = 7,
};
enum class Tracker : std::uint8_t { wl_xgaze = 1, openiris = 2 };
enum class SaidBy : std::uint8_t { measured = 1, inferred = 2 };
using Barcode = xcore::Barcode;

/// Bits of `Sample::flags`.
inline constexpr std::uint8_t kInStep = 1;
inline constexpr std::uint8_t kClockTrusted = 2;
inline constexpr std::uint8_t kArrivalTime = 4;

/// Whether it is certain which pulse an eye's image belongs to. 1 and 2 always mean that the clock is good.
enum class PulseMark : std::uint8_t { not_stated = 0, certain = 1, not_certain = 2 };

/// What a reader does with one eye of a sample.
enum class Use : std::uint8_t {
  do_not_use = 0,
  use = 1,
  use_marked = 2,  ///< score it, and record it as marked: its time may be off by one or more pulses
};

/// One eye. As built it is an eye with no image: nothing is good until someone says so.
struct EyeSample {
  Mark fine_mark = Mark::no_image;
  Mark coarse_mark = Mark::no_image;
  SaidBy said_by = SaidBy::measured;
  std::uint8_t lamp = 1;
  std::array<float, 2> fine{kNaN, kNaN};    ///< P1 - P4, px
  std::array<float, 2> coarse{kNaN, kNaN};  ///< pupil - P1, px
  float fine_confidence = 0;
  float coarse_confidence = 0;
  float pupil_mm = kNaN;
  float lid_upper_mm = kNaN;
  float lid_lower_mm = kNaN;
  float torsion_deg = kNaN;
  std::array<float, 2> p1{kNaN, kNaN};  ///< px
  PulseMark pulse_mark = PulseMark::not_stated;
};

/// What decides an eye's `pulse_mark`. **Give each by its name** (`{.box = true, ...}`): five bools in a row are easily
/// swapped. One left out counts as the worse, so it never makes an eye certain.
struct PulseCauses {
  bool box = false;          ///< the tracker was run with an eye box, silent or not
  /// Flag bit 1 would be on if no pulse were in doubt, the limit on the error included. NOT bit 1 itself, which is off
  /// for a pulse in doubt too.
  bool clock_good = false;
  bool arrival_time = true;  ///< the sample's time is an arrival
  bool image = false;        ///< this eye's image is in the sample
  bool in_doubt = true;      ///< it is not certain which pulse that image belongs to
};

/// What one eye of a sample says of its pulse.
constexpr PulseMark pulse_mark(const PulseCauses& of) noexcept {
  if (!of.box || !of.clock_good || of.arrival_time || !of.image) return PulseMark::not_stated;
  return of.in_doubt ? PulseMark::not_certain : PulseMark::certain;
}

/// What a reader does with an eye whose `pulse_mark` is `mark`, in a sample with these `flags`. About the time only:
/// whether the eye has a position is its two marks' to say.
constexpr Use use_of(std::uint8_t flags, PulseMark mark) noexcept {
  if ((flags & kClockTrusted) != 0 || mark == PulseMark::certain) return Use::use;
  return mark == PulseMark::not_certain ? Use::use_marked : Use::do_not_use;
}

struct Sample {
  std::uint64_t pulse = 0;
  std::int64_t mid_ns = 0;
  std::uint32_t error_ns = kErrorUnknown;
  std::uint16_t gap = 0;
  Barcode barcode = Barcode::unknown;
  std::uint8_t flags = 0;
  EyeSample left;
  EyeSample right;
};

struct Message {
  Tracker tracker = Tracker::wl_xgaze;
  std::array<std::uint16_t, 3> version{};
  std::uint16_t setup = 0;
  std::uint32_t settings = 0;
  std::uint32_t run = 0;
  std::uint16_t rate_hz = 0;
  std::array<float, 2> um_per_px{kNaN, kNaN};  ///< left, right
  std::uint32_t optical_setup = 0;             ///< the optical setup's id; 0 not stated
  std::int64_t sent_ns = 0;
  std::uint8_t count = 0;                    ///< samples in use, 1 to 5
  std::array<Sample, kMaxSamples> samples{};  ///< newest first
};

/// Bytes written: 48 + 136 x count. 0, with nothing written, if it does not fit or the format forbids it.
std::size_t pack(const Message& message, std::span<std::byte> out) noexcept;

/// Nothing if `data` is not exactly one message the format allows.
std::optional<Message> unpack(std::span<const std::byte> data) noexcept;

}  // namespace xgaze::live
