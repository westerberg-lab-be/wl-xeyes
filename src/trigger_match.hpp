#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

#include "xgaze/camera.hpp"

/// **Which trigger an image belongs to, by its camera's own clock** (the PI, 2026-12-21). A camera back end counts the images it
/// gives, so a trigger that one camera did not see would leave that camera's count one behind the other's for the rest of the
/// count, and every later row would pair two exposures one trigger apart. Here each image's place is the last image's place
/// plus the number of trigger periods between their exposures' starts, on the camera's own clock. A trigger that camera
/// missed leaves a gap in that eye only, and the two eyes stay on the same triggers. A clock set forward would read as triggers
/// missed, so where the clock says more triggers than the count, the image's arrival must agree: one that came half a period
/// or more sooner after its exposure than this camera's recent quickest was stamped by a clock that was set. Where nothing can
/// say, the count is taken and that is said: never a guess. `docs/contracts/xeyes-files.md` ("Which pulse an image is") has the
/// rules. One thread, the camera's receiving one; nothing allocates, every call is a few sums.
namespace xgaze {

// g++ 16 warns that `last_` may hold nothing where it is read. It cannot: each read is behind `if (last_ ...)`, `came_after` and
// `arrival_periods` with it. The pragma changes no instruction.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
class TriggerMatch {
 public:
  /// Within this much of a whole number of periods, a step between two exposures' starts is that many triggers. Ours.
  static constexpr double kWithin = 0.25;
  /// Two clocks' rates differ by no more than 500 parts per million (`ClockPair::kFastest`), so over this many periods the
  /// camera's clock may have drifted half of `kWithin` from the trigger's: past it, the clock alone picks no single trigger.
  static constexpr double kFastest = 500e-6;
  static constexpr double kMostPeriods = 250;
  /// A time this large either way is no time (`knows_time` of `camera.hpp`).
  static constexpr std::int64_t kNoTime = kNoCameraTimeFrom;

  enum class Said : std::uint8_t {
    first,      ///< the first image of a count: it takes the back end's count
    matched,    ///< placed by the clock
    clock_set,  ///< the camera's clock was set at this image: it takes the back end's step, and the clock matches again from it
    unsure,     ///< the clock could not say which trigger (`trigger_unsure` in the files): the back end's step, but see `long_gap`
    no_clock,   ///< the image has no time of its camera's: it takes the back end's step
  };
  /// Why a `clock_set`.
  /// After a long silence (`take`): the whole periods between this PC's two arrivals, which both eyes share; the camera's clock
  /// alone, while its drift cannot reach a quarter of a period; or the back end's count.
  enum class Long : std::uint8_t { count, arrivals, clock };
  enum class Set : std::uint8_t {
    none,
    told,     ///< the caller said so (`CameraClock::Forgot`)
    back,     ///< the camera's time ran backward or stood still while its count rose
    forward,  ///< the clock said more triggers than the count, and the image came too soon after its exposure for that
  };
  struct Out {
    std::uint64_t pulse = 0;
    Said said = Said::first;
    double periods = 0;  ///< from the last image's exposure to this one's, by the camera's clock; 0 for a first
    Set set = Set::none;
    /// More than `kMostPeriods` since the image before, and the count disagreed with the clock: what placed this `unsure` image.
    Long by = Long::count;
    /// The first image after a silence that this PC's arrivals placed came half a period or more later than the camera's quickest
    /// since: at that pulse, `late_periods` late, its place may be a trigger late, and this count's after it with it. Known once 32
    /// images have come since; 0 otherwise.
    std::uint64_t late_pulse = 0;
    double late_periods = 0;
  };

  explicit TriggerMatch(double rate_hz) noexcept : period_ns_(rate_hz > 0 ? 1e9 / rate_hz : 0) {}

  /// The back end's count started over: the next image is the first of a count.
  void start_over() noexcept {
    last_.reset();
    floor_.reset();
    watch_.reset();
  }

  /// The back end's count went from `was` down to `is`: the modulus it wrapped at, where it went round a counter of 16 or 32 bits
  /// by as many images as the clock says, or 0 for a count that started over.
  std::uint64_t wrapped(std::uint64_t was, std::uint64_t is, std::int64_t camera_ns) const noexcept {
    if (!last_ || period_ns_ <= 0 || no_time(camera_ns) || last_->no_time || camera_ns <= last_->camera_ns) return 0;
    const double x = static_cast<double>(camera_ns - last_->camera_ns) / period_ns_;
    for (const std::uint64_t modulus : {std::uint64_t{1} << 16, std::uint64_t{1} << 32}) {
      if (was >= modulus || is >= modulus) continue;
      const std::uint64_t step = (is + modulus - was) % modulus;
      if (step >= 1 && static_cast<double>(step) <= kMostPeriods && std::abs(x - static_cast<double>(step)) <= kWithin) return modulus;
    }
    return 0;
  }

  /// An image with a count above the last one's, the start of its exposure on its camera's clock, when it came here (0 not known),
  /// and whether the clock was found set at it (`CameraClock::Forgot` other than `silent`, or anything else that says so).
  Out take(std::uint64_t count, std::int64_t camera_ns, std::int64_t arrived_ns = 0, bool clock_set = false) noexcept {
    if (last_ && count <= last_->count) return {last_->pulse, Said::matched};  // not for this class: the caller sees a count that stood still or went back
    if (no_time(camera_ns) || (last_ && last_->no_time)) {  // no time, or the first with one after none: the count
      const Out out{last_ ? last_->pulse + (count - last_->count) : count, no_time(camera_ns) ? Said::no_clock : Said::first};
      floor_.reset();
      if (!no_time(camera_ns)) lag(camera_ns, arrived_ns);
      last_ = Last{count, camera_ns, arrived_ns, out.pulse, no_time(camera_ns)};
      return out;
    }
    Out out{count, Said::first};
    bool long_gap = false;
    if (last_ && period_ns_ > 0) {
      const std::uint64_t counted = count - last_->count;
      const double x = static_cast<double>(camera_ns - last_->camera_ns) / period_ns_;
      out = {last_->pulse + counted, Said::unsure, x};
      if (clock_set || camera_ns <= last_->camera_ns) {
        out.said = Said::clock_set, out.set = clock_set ? Set::told : Set::back;
      } else if (x <= kMostPeriods) {
        const double k = std::round(x);
        const bool whole = k >= 1 && std::abs(x - k) <= kWithin;
        if (x - static_cast<double>(counted) > 0.5) {  // the clock says triggers the count did not see
          if (sooner(camera_ns, arrived_ns) && came_after(arrived_ns, counted)) out.said = Said::clock_set, out.set = Set::forward;
          else if (whole && floor_.known() && last_->placed) out = {last_->pulse + static_cast<std::uint64_t>(k), Said::matched, x};
        } else if (whole) {
          out = {last_->pulse + static_cast<std::uint64_t>(k), Said::matched, x};
        }
      } else {
        long_gap = true;
        if (std::abs(x - static_cast<double>(counted)) <= kWithin / 2 + x * kFastest) {
          out.said = Said::matched;  // a long silence the count agrees with, as far as the clock can tell
        } else {
          // The count and the clock disagree after a long silence: the count may be off by the whole silence, and the clock by its
          // drift. Both eyes must come to one answer, and each camera's clock drifts its own way, so the trigger is the whole number
          // of periods between this PC's two arrivals, which both eyes share, where the clock agrees with it within its drift. The
          // image before's lateness is known and taken out; this one's is not, and lateness only adds, so the window is one-sided:
          // up to three quarters of a period late, an eye comes to the other's answer (review 2, (b)). Else the clock alone, while its
          // drift cannot reach a quarter of a period; else the count.
          const double came = arrival_periods(arrived_ns);
          const double a = std::round(came - kWithin), k = std::round(x);
          if (a >= 1 && std::abs(a - x) <= kWithin + x * kFastest)
            out.pulse = last_->pulse + static_cast<std::uint64_t>(a), out.by = Long::arrivals, watch_ = Watch{out.pulse, arrived_ns - camera_ns};
          else if (x * kFastest <= kWithin && std::abs(x - k) <= kWithin + x * kFastest)
            out.pulse = last_->pulse + static_cast<std::uint64_t>(k), out.by = Long::clock;
        }
      }
    }
    if (out.said == Said::clock_set || long_gap) floor_.reset();
    if (out.said == Said::clock_set) watch_.reset();  // its clock moved: that image's lateness can no longer be measured
    if (out.said != Said::unsure || long_gap) lag(camera_ns, arrived_ns);
    if (watch_ && floor_.known() && !(long_gap && out.by == Long::arrivals)) {
      const double late = static_cast<double>(watch_->lag - floor_.least()) / period_ns_;
      if (late >= 0.5) out.late_pulse = watch_->pulse, out.late_periods = late;
      watch_.reset();
    }
    last_ = Last{count, camera_ns, arrived_ns, out.pulse, false, out.said == Said::matched || out.said == Said::first};
    return out;
  }

 private:
  /// The least of the times from an exposure's start to its arrival, over the last 32 to 40 images: in 4 blocks of 8 and the one
  /// being filled, so nothing grows. Over them the two clocks' rates move it by no more than 500 parts per million of that span.
  struct Floor {
    static constexpr std::size_t kBlock = 8, kBlocks = 4;
    std::array<std::int64_t, kBlocks> blocks{};
    std::int64_t open = std::numeric_limits<std::int64_t>::max();
    std::size_t in_open = 0, filled = 0, next = 0;
    void reset() noexcept { open = std::numeric_limits<std::int64_t>::max(), in_open = 0, filled = 0; }
    void add(std::int64_t lag) noexcept {
      open = std::min(open, lag);
      if (++in_open < kBlock) return;
      blocks[next] = open, next = (next + 1) % kBlocks, filled = std::min(filled + 1, kBlocks);
      open = std::numeric_limits<std::int64_t>::max(), in_open = 0;
    }
    bool known() const noexcept { return filled == kBlocks; }
    std::int64_t least() const noexcept {
      std::int64_t least = open;
      for (std::size_t k = 0; k < filled; ++k) least = std::min(least, blocks[k]);
      return least;
    }
  };
  struct Last {
    std::uint64_t count = 0;
    std::int64_t camera_ns = 0, arrived_ns = 0;
    std::uint64_t pulse = 0;
    bool no_time = false;
    /// Placed by its clock, or the first: a miss is counted only from such an image, since an unsure one's time may be the one
    /// that is off.
    bool placed = true;
  };
  static bool no_time(std::int64_t camera_ns) noexcept { return !knows_time(camera_ns); }
  void lag(std::int64_t camera_ns, std::int64_t arrived_ns) noexcept {
    if (arrived_ns != 0) floor_.add(arrived_ns - camera_ns);
  }
  /// This image came `counted` periods after the image before, within half a period, as one does whose clock moved and whose
  /// trigger did not. After a real miss it comes `k` periods after; after a miss that follows a run of late images, sooner than that,
  /// and so "sooner" than the floor those late images raised, but not `counted` periods after (review New-2).
  /// The image before's lateness is taken out, so a step after a late image is still one (review 2, (c)).
  bool came_after(std::int64_t arrived_ns, std::uint64_t counted) const noexcept {
    const double came = arrival_periods(arrived_ns);
    return came >= 0 && std::abs(came - static_cast<double>(counted)) < 0.5;
  }
  /// The periods from the image before's arrival to this one's, as if the one before had come as soon after its exposure as the
  /// camera's quickest recent image: its lateness, known, is taken out. -1: not known.
  double arrival_periods(std::int64_t arrived_ns) const noexcept {
    if (arrived_ns == 0 || last_->arrived_ns == 0) return -1;
    const std::int64_t late = floor_.known() ? std::max<std::int64_t>(0, last_->arrived_ns - last_->camera_ns - floor_.least()) : 0;
    return static_cast<double>(arrived_ns - last_->arrived_ns + late) / period_ns_;
  }
  /// This image came half a period or more sooner after its exposure than any of the camera's recent ones.
  bool sooner(std::int64_t camera_ns, std::int64_t arrived_ns) const noexcept {
    return arrived_ns != 0 && floor_.known() &&
           static_cast<double>(arrived_ns - camera_ns) < static_cast<double>(floor_.least()) - period_ns_ / 2;
  }

  struct Watch {
    std::uint64_t pulse = 0;
    std::int64_t lag = 0;
  };
  const double period_ns_;
  std::optional<Last> last_;
  Floor floor_;
  std::optional<Watch> watch_;  // the first image after a silence that the arrivals placed, until its lateness can be told
};
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

}  // namespace xgaze
