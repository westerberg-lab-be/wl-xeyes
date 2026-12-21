#pragma once

#include <cmath>
#include <cstdint>
#include <optional>

/// **Which trigger an image belongs to, by its camera's own clock** (the PI, 2026-12-21). A camera back end counts the images it
/// gives, so a trigger that one camera did not see would leave that camera's count one behind the other's for the rest of the
/// count, and every later row would pair two exposures one trigger apart. Here each image's place is the last image's place
/// plus the number of trigger periods between their exposures' starts, on the camera's own clock. A trigger that camera
/// missed leaves a gap in that eye only, and the two eyes stay on the same triggers. `docs/contracts/xeyes-files.md` ("Which
/// pulse an image is") has the rules. One thread, the camera's receiving one; nothing allocates, every call is a few sums.
namespace xeyes {

class TriggerMatch {
 public:
  /// Within this much of a whole number of periods, a step between two exposures' starts is that many triggers. Ours.
  static constexpr double kWithin = 0.25;
  /// Two clocks' rates differ by no more than 500 parts per million (`ClockPair::kFastest`), so over this many periods the
  /// camera's clock may have drifted half of `kWithin` from the trigger's: past it, the clock alone picks no single trigger.
  static constexpr double kFastest = 500e-6;
  static constexpr double kMostPeriods = 250;

  enum class Said : std::uint8_t {
    first,      ///< the first image of a count: it takes the back end's count
    matched,    ///< placed by the clock
    clock_set,  ///< the camera's clock was set at this image: it takes the back end's step, and the clock matches again from it
    unsure,     ///< the clock could not say which trigger: it takes the back end's step (`trigger_unsure` in the files)
  };
  struct Out {
    std::uint64_t pulse = 0;
    Said said = Said::first;
    double periods = 0;  ///< from the last image's exposure to this one's, by the camera's clock; 0 for a first
  };

  explicit TriggerMatch(double rate_hz) noexcept : period_ns_(rate_hz > 0 ? 1e9 / rate_hz : 0) {}

  /// The back end's count started over: the next image is the first of a count.
  void start_over() noexcept { last_.reset(); }

  /// An image with a count above the last one's, the start of its exposure on its camera's clock, and whether the clock was
  /// found set at it (`CameraClock::Forgot` other than `silent`, or anything else that says so).
  Out take(std::uint64_t count, std::int64_t camera_ns, bool clock_set = false) noexcept {
    Out out{count, Said::first};
    if (last_ && count > last_->count && period_ns_ > 0) {
      const std::uint64_t counted = count - last_->count;
      const double x = static_cast<double>(camera_ns - last_->camera_ns) / period_ns_;
      out = {last_->pulse + counted, Said::unsure, x};
      if (clock_set || camera_ns <= last_->camera_ns) {
        out.said = Said::clock_set;
      } else if (x <= kMostPeriods) {
        const double k = std::round(x);
        if (k >= 1 && std::abs(x - k) <= kWithin) out = {last_->pulse + static_cast<std::uint64_t>(k), Said::matched, x};
      } else if (std::abs(x - static_cast<double>(counted)) <= kWithin / 2 + x * kFastest) {
        out.said = Said::matched;  // a long silence the count agrees with, as far as the clock can tell
      }
    } else if (last_ && count <= last_->count) {
      return {last_->pulse, Said::matched};  // not for this class: the caller sees a count that stood still or went back
    }
    last_ = Last{count, camera_ns, out.pulse};
    return out;
  }

 private:
  struct Last {
    std::uint64_t count = 0;
    std::int64_t camera_ns = 0;
    std::uint64_t pulse = 0;
  };
  const double period_ns_;
  std::optional<Last> last_;
};

}  // namespace xeyes
