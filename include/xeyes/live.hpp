#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

/// The live sample: what the tracker sends wl-xcon for every image pulse.
/// `docs/contracts/live-sample.md` is the format, byte by byte, and what is refused;
/// `wl_xeyes/live.py` is the same in Python. Nothing here comes from OpenIris's message.
namespace xeyes::live {

inline constexpr std::uint16_t kFormatVersion = 1;
inline constexpr std::size_t kMaxSamples = 5;
inline constexpr std::size_t kHeaderBytes = 48;
inline constexpr std::size_t kSampleBytes = 136;
inline constexpr std::size_t kMaxBytes = kHeaderBytes + kMaxSamples * kSampleBytes;  // 728
inline constexpr std::uint32_t kErrorUnknown = 0xFFFFFFFF;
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
enum class Tracker : std::uint8_t { wl_xeyes = 1, openiris = 2 };
enum class SaidBy : std::uint8_t { measured = 1, inferred = 2 };
enum class Barcode : std::uint8_t { low = 0, high = 1, unknown = 2 };

/// Bits of `Sample::flags`.
inline constexpr std::uint8_t kInStep = 1;
inline constexpr std::uint8_t kClockTrusted = 2;
inline constexpr std::uint8_t kArrivalTime = 4;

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
};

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
  Tracker tracker = Tracker::wl_xeyes;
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

}  // namespace xeyes::live
