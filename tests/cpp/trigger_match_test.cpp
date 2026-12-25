// Which trigger an image belongs to, by its camera's own clock (trigger_match.hpp; the PI, 2026-12-21).
#include "trigger_match.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace xgaze {
namespace {

using Said = TriggerMatch::Said;
using Set = TriggerMatch::Set;
constexpr std::int64_t kPeriod = 2'000'000;  // 500 a second
constexpr std::int64_t kFrom = 77'000'000'000;
constexpr std::int64_t kHere = 5'000'000'000;  // this PC's time of trigger 0's exposure
constexpr std::int64_t kLag = 3'000'000;       // from an exposure's start to its arrival here

/// A camera on one trigger: its image of trigger `t`, counted `count` by its back end, its clock `off` ns from the truth, `late`
/// ns later to arrive.
TriggerMatch::Out image(TriggerMatch& match, std::uint64_t count, double t, std::int64_t off = 0, std::int64_t late = 0) {
  const auto at = static_cast<std::int64_t>(t * kPeriod);
  return match.take(count, kFrom + at + off, kHere + at + kLag + late);
}

/// 40 images, counts and triggers 0 to 39: enough for the quickest arrival to be known.
TriggerMatch warmed() {
  TriggerMatch match(500);
  for (std::uint64_t k = 0; k < 40; ++k) image(match, k, static_cast<double>(k));
  return match;
}

TEST(TriggerMatch, one_image_a_trigger_is_the_count) {
  TriggerMatch match(500);
  EXPECT_EQ(image(match, 40, 0).said, Said::first);
  for (std::uint64_t k = 1; k < 1'000; ++k) {
    const auto out = image(match, 40 + k, static_cast<double>(k));
    ASSERT_EQ(out.pulse, 40 + k);
    ASSERT_EQ(out.said, Said::matched);
  }
}

/// The camera did not see a trigger, so its count did not rise: the clock says two periods, the image came as soon after its
/// exposure as any, and that eye has a gap.
TEST(TriggerMatch, a_trigger_the_camera_missed_leaves_a_gap) {
  TriggerMatch match = warmed();
  EXPECT_EQ(image(match, 40, 40).pulse, 40U);
  const auto out = image(match, 41, 42);
  EXPECT_EQ(out.said, Said::matched);
  EXPECT_EQ(out.pulse, 42U);
  EXPECT_EQ(image(match, 42, 43).pulse, 43U);
}

/// Before the camera's quickest arrival is known, a clock that says more triggers than the count cannot be told from one set
/// forward: the count is taken, and said.
TEST(TriggerMatch, before_its_arrivals_are_known_a_miss_is_unsure_and_takes_the_count) {
  TriggerMatch match(500);
  image(match, 10, 0), image(match, 11, 1);
  const auto out = image(match, 12, 3);
  EXPECT_EQ(out.said, Said::unsure);
  EXPECT_EQ(out.pulse, 12U);
}

/// The camera exposed and its image was lost on the way: count and clock agree.
TEST(TriggerMatch, an_image_lost_on_the_way_is_a_gap_either_way) {
  TriggerMatch match(500);
  image(match, 10, 0);
  EXPECT_EQ(image(match, 12, 2).pulse, 12U);
  EXPECT_EQ(image(match, 13, 3).pulse, 13U);
}

/// The clock decides where count and clock differ, within a quarter of a period of a whole number of them; a count that rose
/// more than the clock (k below the count's step) is the clock's too.
TEST(TriggerMatch, the_clock_decides_within_a_quarter_period) {
  TriggerMatch match(500);
  image(match, 10, 0);
  EXPECT_EQ(image(match, 15, 1).pulse, 11U) << "the count rose by 5, the clock by 1";
  EXPECT_EQ(image(match, 16, 2.24).pulse, 12U);
  EXPECT_EQ(image(match, 17, 3.0).pulse, 13U);
  EXPECT_EQ(image(match, 18, 4.25).said, Said::matched) << "a quarter is within";
  EXPECT_EQ(image(match, 19, 5.5101).said, Said::unsure) << "just past a quarter is not";
}

/// Between whole numbers the clock cannot say: the count's step is taken, and it says so.
TEST(TriggerMatch, between_whole_periods_it_is_unsure_and_takes_the_count) {
  TriggerMatch match(500);
  image(match, 10, 0);
  const auto out = image(match, 11, 1.3);
  EXPECT_EQ(out.said, Said::unsure);
  EXPECT_EQ(out.pulse, 11U);
  EXPECT_DOUBLE_EQ(out.periods, 1.3);
  const auto next = image(match, 12, 2.3);
  EXPECT_EQ(next.said, Said::matched) << "and goes on from that image";
  EXPECT_EQ(next.pulse, 12U);
  const auto back = image(match, 13, 0);
  EXPECT_EQ(back.said, Said::clock_set) << "back: set";
  EXPECT_EQ(back.set, Set::back);
  EXPECT_EQ(image(match, 14, 0).said, Said::clock_set) << "standing still while the count rose: set";
  EXPECT_EQ(image(match, 15, 1).pulse, 15U) << "matched again from there";
}

/// A clock found set elsewhere (`CameraClock`) takes the count's step at that image.
TEST(TriggerMatch, a_clock_said_to_be_set_takes_the_count) {
  TriggerMatch match(500);
  image(match, 10, 0);
  const auto out = match.take(11, kFrom + 3 * kPeriod, kHere + kPeriod + kLag, true);
  EXPECT_EQ(out.said, Said::clock_set);
  EXPECT_EQ(out.set, Set::told);
  EXPECT_EQ(out.pulse, 11U);
}

/// A camera's clock set forward by whole periods, or by any step near a whole number of them, reads as triggers missed by its
/// clock alone: its image came that many periods sooner after its stamped exposure than the camera's quickest. It is a clock
/// set, and the count is taken (review C1 of 2026-12-21). A late image only comes later, so it never looks so.
TEST(TriggerMatch, a_clock_set_forward_is_no_missed_trigger) {
  for (const double by : {1.0, 2.0, 2.2, 7.0}) {
    TriggerMatch match = warmed();
    const auto off = static_cast<std::int64_t>(by * kPeriod);
    const auto out = image(match, 40, 40, off);
    EXPECT_EQ(out.said, Said::clock_set) << by;
    EXPECT_EQ(out.set, Set::forward) << by;
    EXPECT_EQ(out.pulse, 40U) << by;
    for (std::uint64_t k = 41; k < 100; ++k) ASSERT_EQ(image(match, k, static_cast<double>(k), off).pulse, k) << by;
  }
  TriggerMatch match = warmed();
  image(match, 40, 40, 0, kPeriod / 2);  // late, as the goldens' late images are
  EXPECT_EQ(image(match, 41, 42).pulse, 42U) << "a late image moves no floor down";
}

/// One image stamped a period late, then the clock as it was: each takes the count, and the eye stays on its triggers (M1).
TEST(TriggerMatch, one_stamp_a_period_off_shifts_nothing) {
  TriggerMatch match = warmed();
  const auto glitch = image(match, 40, 40, kPeriod * 105 / 100);
  EXPECT_EQ(glitch.said, Said::clock_set);
  EXPECT_EQ(glitch.pulse, 40U);
  const auto after = image(match, 41, 41);
  EXPECT_EQ(after.said, Said::clock_set) << "back from the glitch";
  EXPECT_EQ(after.pulse, 41U);
  for (std::uint64_t k = 42; k < 100; ++k) ASSERT_EQ(image(match, k, static_cast<double>(k)).pulse, k);
}

/// Stamped 0.9 of a period early, an image cannot be placed; the next one's step from it looks like a miss, and is not counted as one.
TEST(TriggerMatch, one_stamp_most_of_a_period_early_shifts_nothing) {
  TriggerMatch match = warmed();
  const auto glitch = image(match, 40, 40 - 0.9);
  EXPECT_EQ(glitch.said, Said::unsure);
  EXPECT_EQ(glitch.pulse, 40U);
  const auto after = image(match, 41, 41);
  EXPECT_EQ(after.said, Said::unsure) << "1.9 periods from an image whose time was off";
  EXPECT_EQ(after.pulse, 41U);
  for (std::uint64_t k = 42; k < 100; ++k) ASSERT_EQ(image(match, k, static_cast<double>(k)).pulse, k);
  EXPECT_EQ(image(match, 101, 101).pulse, 101U) << "and a miss after it is counted again";
}

/// A clock 500 ppm fast over a gap of 249 periods is an eighth of a period off: still within a quarter, and its arrival no sooner.
TEST(TriggerMatch, a_clock_500_ppm_off_still_places_a_249_period_gap) {
  TriggerMatch match = warmed();
  const auto out = image(match, 40, 39 + 249, static_cast<std::int64_t>(249 * 500e-6 * kPeriod));
  EXPECT_EQ(out.said, Said::matched);
  EXPECT_EQ(out.pulse, 39U + 249);
}

/// Up to 250 periods the clock places a gap; past it, it only checks the count, unless the two arrivals agree with it (I1).
TEST(TriggerMatch, after_a_long_silence_the_clock_checks_the_count_and_the_arrivals) {
  {
    TriggerMatch match = warmed();
    EXPECT_EQ(image(match, 40, 39 + 250).pulse, 39U + 250) << "250 periods: the clock";
  }
  TriggerMatch match(500);
  image(match, 10, 0);
  const auto agrees = image(match, 1'010, 1'000.5);
  EXPECT_EQ(agrees.said, Said::matched);
  EXPECT_EQ(agrees.pulse, 1'010U);
  // The camera stopped exposing for 300 triggers and its count rose by one: the arrivals agree with the clock, which is taken.
  const auto stopped = image(match, 1'011, 1'000.5 + 301);
  EXPECT_EQ(stopped.said, Said::unsure);
  EXPECT_EQ(stopped.by, TriggerMatch::Long::arrivals);
  EXPECT_EQ(stopped.pulse, 1'010U + 301);
  EXPECT_EQ(image(match, 1'012, 1'000.5 + 302).pulse, 1'010U + 302);
  // The clock was set during a silence: its 2,001 periods are not the arrivals' 1, so the count is taken.
  const auto set = match.take(1'013, kFrom + 3'302.5 * kPeriod, kHere + 1'303.5 * kPeriod + kLag);
  EXPECT_EQ(set.said, Said::unsure);
  EXPECT_EQ(set.by, TriggerMatch::Long::count);
  EXPECT_EQ(set.pulse, 1'010U + 303);
}

/// Review New-1, its probe E: the box stops for 5,500 periods (11 s at 500/s) and both counts rise by one. The left camera's clock runs
/// 300 parts per million fast against this PC's, the right's 200 slow: 1.65 periods over and 1.1 under. Both eyes are placed by this
/// PC's two arrivals, which they share, and stay on one trigger.
TEST(TriggerMatch, after_a_long_pause_in_both_eyes_they_come_to_one_trigger) {
  TriggerMatch left = warmed(), right = warmed();
  const auto offset = [](double ppm) { return static_cast<std::int64_t>(5'500 * kPeriod * ppm * 1e-6); };
  const auto l = image(left, 40, 39 + 5'500, offset(300)), r = image(right, 40, 39 + 5'500, offset(-200));
  EXPECT_EQ(l.pulse, r.pulse);
  EXPECT_EQ(l.pulse, 39U + 5'500);
  EXPECT_EQ(l.by, TriggerMatch::Long::arrivals);
  EXPECT_EQ(r.by, TriggerMatch::Long::arrivals);
  EXPECT_EQ(image(left, 41, 39 + 5'501, offset(300)).pulse, image(right, 41, 39 + 5'501, offset(-200)).pulse);
}

/// Review 2, (b): the same pause, with one eye's boundary image late. The right camera's last image before it came a whole period late,
/// which is known and taken out; or its first after it came 0.6 of a period late, which only adds. Both eyes come to one trigger.
TEST(TriggerMatch, after_a_long_pause_an_eye_whose_boundary_image_came_late_comes_to_the_same_trigger) {
  const auto offset = [](double ppm) { return static_cast<std::int64_t>(5'500 * kPeriod * ppm * 1e-6); };
  for (const auto& [before, after] : {std::pair{kPeriod, std::int64_t{0}}, std::pair{std::int64_t{0}, kPeriod * 6 / 10}}) {
    TriggerMatch left = warmed(), right = warmed();
    image(left, 40, 40), image(right, 40, 40, 0, before);
    const auto l = image(left, 41, 40 + 5'500, offset(300)), r = image(right, 41, 40 + 5'500, offset(-200), after);
    EXPECT_EQ(l.pulse, 40U + 5'500) << before << " " << after;
    EXPECT_EQ(r.pulse, 40U + 5'500) << before << " " << after;
    EXPECT_EQ(r.by, TriggerMatch::Long::arrivals) << before << " " << after;
  }
}

/// What still splits the eyes after a pause: the first image after it 0.8 of a period late is placed a trigger late, by this PC's
/// arrivals, as the other eye's is not. 32 images later its lateness is known, and it is said at that image's pulse.
TEST(TriggerMatch, an_image_after_a_pause_too_late_to_place_is_said_once_its_lateness_is_known) {
  TriggerMatch match = warmed();
  const auto boundary = image(match, 40, 39 + 5'500, 0, kPeriod * 8 / 10);
  EXPECT_EQ(boundary.pulse, 39U + 5'501) << "a trigger late";
  std::uint64_t told = 0;
  double late = 0;
  for (std::uint64_t k = 1; k <= 40; ++k) {
    const auto out = image(match, 40 + k, 39 + 5'500 + static_cast<double>(k));
    if (out.late_pulse != 0) told = out.late_pulse, late = out.late_periods;
  }
  EXPECT_EQ(told, 39U + 5'501);
  EXPECT_NEAR(late, 0.8, 0.01);
  TriggerMatch on_time = warmed();
  image(on_time, 40, 39 + 5'500, 0, kPeriod * 3 / 10);
  for (std::uint64_t k = 1; k <= 40; ++k) ASSERT_EQ(image(on_time, 40 + k, 39 + 5'500 + static_cast<double>(k)).late_pulse, 0U) << "0.3: placed right";
}

/// Review 2, (c): the image before a clock set forward by 2 periods came a period late. Taking its lateness out, this one came one
/// period after it, as the count rose: a clock set, not two missed triggers.
TEST(TriggerMatch, a_clock_set_forward_after_a_late_image_is_still_a_clock_set) {
  TriggerMatch match = warmed();
  EXPECT_EQ(image(match, 40, 40, 0, kPeriod).pulse, 40U);
  const auto step = image(match, 41, 41, 2 * kPeriod);
  EXPECT_EQ(step.said, Said::clock_set);
  EXPECT_EQ(step.set, Set::forward);
  EXPECT_EQ(step.pulse, 41U);
}

/// Without this PC's arrivals, the clock places a long silence while its drift cannot reach a quarter of a period, 500 periods at
/// 500 parts per million; past that, both eyes take the count.
TEST(TriggerMatch, without_arrivals_a_long_pause_is_the_clock_s_to_500_periods_then_the_count_s) {
  for (const double ppm : {300.0, -200.0, 500.0, -500.0}) {
    TriggerMatch match(500);
    for (std::uint64_t k = 0; k < 40; ++k) match.take(k, kFrom + static_cast<std::int64_t>(k) * kPeriod, 0);
    const auto in_reach = match.take(40, kFrom + static_cast<std::int64_t>((39 + 499 * (1 + ppm * 1e-6)) * kPeriod), 0);
    EXPECT_EQ(in_reach.pulse, 39U + 499) << ppm;
    EXPECT_EQ(in_reach.by, TriggerMatch::Long::clock) << ppm;
    const auto beyond = match.take(41, kFrom + static_cast<std::int64_t>((39 + 499 * (1 + ppm * 1e-6) + 501 * (1 + ppm * 1e-6)) * kPeriod), 0);
    EXPECT_EQ(beyond.pulse, 39U + 499 + 1) << ppm;
    EXPECT_EQ(beyond.by, TriggerMatch::Long::count) << ppm;
  }
}

/// Review New-2, its probe F: this PC stood still and 40 images came 3 periods late; the next comes on time after a trigger its camera
/// missed. It is "sooner" than those late ones, but it came 2 periods after the image before less the 3 they were late, not 1: a miss.
TEST(TriggerMatch, a_miss_after_a_run_of_late_images_is_no_clock_set) {
  TriggerMatch match = warmed();
  for (std::uint64_t k = 40; k < 80; ++k) ASSERT_EQ(image(match, k, static_cast<double>(k), 0, 3 * kPeriod).pulse, k);
  const auto miss = image(match, 80, 81);
  EXPECT_EQ(miss.said, Said::matched);
  EXPECT_EQ(miss.pulse, 81U);
}

/// An image with no time of its camera's takes the count.
TEST(TriggerMatch, no_time_takes_the_count) {
  for (const std::int64_t none : {TriggerMatch::kNoTime, -TriggerMatch::kNoTime, kCameraTimeUnknown}) {
    TriggerMatch match(500);
    EXPECT_EQ(match.take(10, none, kHere).said, Said::no_clock);
    const auto out = match.take(12, none, kHere);
    EXPECT_EQ(out.said, Said::no_clock);
    EXPECT_EQ(out.pulse, 12U);
    EXPECT_EQ(match.wrapped(65'535, 0, none), 0U) << "no clock says that a counter went round";
    EXPECT_EQ(image(match, 13, 0).pulse, 13U) << "a time again: the count, and the clock from there";
    EXPECT_EQ(image(match, 14, 1).said, Said::matched);
    EXPECT_EQ(match.take(16, none, kHere).pulse, 16U) << "and none again";
  }
}

/// A counter of 16 or 32 bits that goes round by as many images as the clock says is no new count (M4, XY-050).
TEST(TriggerMatch, a_counter_that_goes_round_is_no_new_count) {
  TriggerMatch match(500);
  image(match, 65'534, 0), image(match, 65'535, 1);
  EXPECT_EQ(match.wrapped(65'535, 0, kFrom + 2 * kPeriod), 65'536U);
  EXPECT_EQ(match.wrapped(65'535, 2, kFrom + 4 * kPeriod), 65'536U) << "one image lost on the way";
  EXPECT_EQ(match.wrapped(65'535, 0, kFrom + 90 * kPeriod), 0U) << "the clock disagrees: a count that started over";
  EXPECT_EQ(match.wrapped(65'535, 0, kFrom), 0U) << "the clock went back with it";
  TriggerMatch wide(500);
  image(wide, 4'294'967'295, 0);
  EXPECT_EQ(wide.wrapped(4'294'967'295, 0, kFrom + kPeriod), std::uint64_t{1} << 32);
}

TEST(TriggerMatch, a_count_that_starts_over_begins_again_at_its_count) {
  TriggerMatch match = warmed();
  EXPECT_EQ(image(match, 40, 41).pulse, 41U);
  match.start_over();
  const auto out = image(match, 0, 100);
  EXPECT_EQ(out.said, Said::first);
  EXPECT_EQ(out.pulse, 0U);
  EXPECT_EQ(image(match, 1, 102).said, Said::unsure) << "its arrivals are learned again";
}

}  // namespace
}  // namespace xgaze
