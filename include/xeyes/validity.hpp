#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "xeyes/finder.hpp"
#include "xeyes/live.hpp"

/// Good, or not good and why, for each eye in each picture. Never a guess at a position.
/// `wl_xeyes/validity.py` is the same in Python, explains each rule, and is the judge of this one: a fix
/// made in one is made in the other, in the same commit. Every rule is ours (the design's §4.4).
namespace xeyes {

/// Distances in mm at the eye, times in ms. Starting values, set on simulated eyes; re-set on the bench
/// (XY-008).
struct Limits {
  double p4_min_snr = 8.0;
  double p4_widest_mm = 0.060;
  double p4_longest_mm = 0.016;    ///< longer one way than the other, but for noise and the eye's turning: two peaks (weakness A7)
  double p4_narrowest_mm = 0.015;  ///< narrower than any P4 can be: a hot pixel or a noise spike (XY-090)
  double p4_worst_misfit = 3.0;
  double p4_edge_mm = 0.15;
  double p4_from_p1_mm = 0.40;
  double p1_widest_mm = 0.050;
  double p1_worst_misfit = 10.0;
  double speed_mm_per_ms = 0.12;
  double lid_drop = 0.30;
  double lid_drop_ms = 10.0;
  double covered = 0.25;
  double blink_ends_ms = 10.0;
  double blink_longest_ms = 1000.0;
};

/// A spot's width with the streak of an eye that turned taken out (`Found::p1_smear_px`), px.
double width_at_rest(double sigma_px, double smear_px) noexcept;

/// One eye's judge. It keeps what it needs between pictures; give it every picture, in order. The
/// constructor takes all the memory, and throws `std::invalid_argument` for limits it cannot use.
class Judge {
 public:
  Judge(const Limits& limits, double rate_hz);

  /// This picture's sample. A pulse count that does not rise starts over, as after a restart.
  live::EyeSample judge(const Found& found, double um_per_px, std::uint64_t pulse) noexcept;

  /// Whether the image just before `pulse`, and no older one, gave a good signal, and so a P1 that was believed. For `Finder::find`, before
  /// it looks at the image of `pulse`.
  bool p1_held(std::uint64_t pulse) const noexcept { return started_ && good_ && pulse == pulse_ + 1; }

  /// Other limits from the next picture on. What it knows of the lids and of the last good places stays. They must be
  /// limits a `Judge` was made with, or could have been: nothing is checked here.
  void change(const Limits& limits) noexcept { limits_ = limits; }

 private:
  struct Last {
    bool known = false;
    std::uint64_t pulse = 0;
    std::array<double, 2> at{};
  };
  /// Where a signal was last good; whether a second value agreed with it; and the newest refused, which the next may agree with.
  struct Trail {
    Last at, waits;
    bool sure = false;
  };
  /// The newest so many numbers. Full, it forgets the oldest.
  struct Ring {
    std::vector<double> value;
    std::vector<std::uint64_t> pulse;
    std::size_t first = 0, count = 0;
    void add(double v, std::uint64_t at) noexcept;
    void drop_first() noexcept;
  };

  live::EyeSample judged(const Found& found, double mm, std::uint64_t pulse) noexcept;
  void forget() noexcept;
  double middle(const Ring& ring) noexcept;
  bool blink(const Found& found, bool has_pupil, double hidden, std::uint64_t pulse) noexcept;
  bool clear_of_the_lid(const Found& found, double mm) const noexcept;
  bool split(const Found& found, double mm) const noexcept;
  bool p4_holds(const Found& found, bool has_pupil, double mm) const noexcept;
  live::Mark believed(const std::array<double, 2>& now, Trail& trail, double mm, std::uint64_t pulse) const noexcept;
  double ms_since(std::uint64_t then, std::uint64_t now) const noexcept {
    return static_cast<double>(now - then) * ms_;
  }

  Limits limits_;
  double ms_;
  bool started_ = false, good_ = false;  // good: the last picture gave a good signal
  std::uint64_t pulse_ = 0;
  Ring openings_, uppers_, recent_;
  std::vector<double> sorted_;
  bool blinking_ = false;
  std::uint64_t began_ = 0, held_ = 0, unclear_ = 0;  // unclear: a blink last began, or the lid last fell, or hid the pupil's middle or P4
  double fell_ = 0;  // how far the opening shrank within `lid_drop_ms`, in mm
  Trail fine_, coarse_;
  Last p4_;  // where P4 last was in the picture, good or not
};

/// Which samples lie in a blink, or this near one: `marks` holds one mark for each image pulse, in
/// order. For a file, after the fact; the live mark never reaches back.
std::vector<std::uint8_t> pad(std::span<const live::Mark> marks, double rate_hz, double before_ms = 50.0,
                              double after_ms = 80.0);

}  // namespace xeyes
