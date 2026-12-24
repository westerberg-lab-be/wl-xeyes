#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "xgaze/camera.hpp"
#include "xgaze/live.hpp"

/// Joins the two eyes' measurements by pulse count, into one sample a pulse.
namespace xgaze {

/// **One sample a pulse, the pulses only rising.** An eye whose measurement is not there in time is marked
/// "late" if its image of that pulse is known to have come, else "no image". What it offers for that pulse
/// afterward is dropped and counted: it never joins another pulse.
///
/// Times are ns on one clock, whichever the caller keeps. It has no thread and no clock of its own, and
/// allocates nothing. For one run of pulses: a count that starts over needs a new `Pair`.
class Pair {
 public:
  static constexpr std::chrono::microseconds kWait{500};  ///< for the other eye, if nothing else is asked
  explicit Pair(std::chrono::nanoseconds wait = kWait) noexcept : wait_(wait.count()) {}

  /// That eye's image of this pulse has come, measured yet or not. Remembered for 64 pulses.
  void arrived(Eye eye, std::uint64_t pulse) noexcept;

  /// That eye's measurement, ready at `now_ns`. Gives the sample this one completes; or, with nothing of
  /// its pulse to come, the one it puts an end to. `mid_ns` is the middle of the exposure: of two, the
  /// earlier is taken. Two barcode readings that differ are "unknown".
  std::optional<live::Sample> offer(Eye eye, std::uint64_t pulse, std::int64_t mid_ns, const live::EyeSample& sample,
                                    std::int64_t now_ns, live::Barcode barcode = live::Barcode::unknown) noexcept;

  /// The sample whose missing eye has had its time, or gives no more.
  std::optional<live::Sample> tick(std::int64_t now_ns) noexcept;

  /// No more will come from that eye: nothing waits for it again.
  void gone(Eye eye) noexcept { gone_[index(eye)] = true; }

  /// When `tick` has something to give; nothing while nothing waits.
  std::optional<std::int64_t> due() const noexcept;
  /// Whether a measurement of that eye's waits here for the other's.
  bool holds(Eye eye) const noexcept { return held_ && held_->has[index(eye)]; }
  /// Measurements of that eye's that came too late to be sent.
  std::uint64_t late(Eye eye) const noexcept { return late_[index(eye)]; }

 private:
  struct Held {
    live::Sample sample;
    std::array<bool, 2> has{};
    std::int64_t since = 0;  // when the first eye's measurement was ready
  };
  static std::size_t index(Eye eye) noexcept { return eye == Eye::right ? 1 : 0; }
  static live::EyeSample& side(live::Sample& sample, std::size_t eye) noexcept {
    return eye == 1 ? sample.right : sample.left;
  }
  static Held held(std::size_t eye, std::uint64_t pulse, std::int64_t mid_ns, const live::EyeSample& sample,
                   std::int64_t now_ns, live::Barcode barcode) noexcept;
  bool came(std::size_t eye, std::uint64_t pulse) const noexcept;
  bool alone() const noexcept { return held_ && ((gone_[0] && !held_->has[0]) || (gone_[1] && !held_->has[1])); }
  live::Sample finished(const Held& held) noexcept;

  static constexpr std::size_t kRemembered = 64;
  std::int64_t wait_;
  std::optional<Held> held_;
  std::optional<std::uint64_t> last_;  // the last pulse given
  std::array<std::array<std::optional<std::uint64_t>, kRemembered>, 2> came_{};
  std::array<bool, 2> gone_{};
  std::array<std::uint64_t, 2> late_{};
};

}  // namespace xgaze
