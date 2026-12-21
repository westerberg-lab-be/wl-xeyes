// Which trigger an image belongs to, by its camera's own clock (trigger_match.hpp; the PI, 2026-12-21).
#include "trigger_match.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace xeyes {
namespace {

using Said = TriggerMatch::Said;
constexpr std::int64_t kPeriod = 2'000'000;  // 500 a second
constexpr std::int64_t kFrom = 77'000'000'000;

/// The places it gives to images of these counts, exposed so many periods after the first.
std::vector<std::uint64_t> places(TriggerMatch& match, const std::vector<std::pair<std::uint64_t, double>>& images) {
  std::vector<std::uint64_t> out;
  for (const auto& [count, periods] : images) out.push_back(match.take(count, kFrom + static_cast<std::int64_t>(periods * kPeriod)).pulse);
  return out;
}

TEST(TriggerMatch, one_image_a_trigger_is_the_count) {
  TriggerMatch match(500);
  EXPECT_EQ(match.take(40, kFrom).said, Said::first);
  for (std::uint64_t k = 1; k < 1'000; ++k) {
    const auto out = match.take(40 + k, kFrom + static_cast<std::int64_t>(k) * kPeriod);
    ASSERT_EQ(out.pulse, 40 + k);
    ASSERT_EQ(out.said, Said::matched);
  }
}

/// The camera did not see a trigger, so its count did not rise: the clock says two periods, and that eye has a gap.
TEST(TriggerMatch, a_trigger_the_camera_missed_leaves_a_gap) {
  TriggerMatch match(500);
  EXPECT_EQ(places(match, {{10, 0}, {11, 1}, {12, 3}, {13, 4}}), (std::vector<std::uint64_t>{10, 11, 13, 14}));
}

/// The camera exposed and its image was lost on the way: count and clock agree.
TEST(TriggerMatch, an_image_lost_on_the_way_is_a_gap_either_way) {
  TriggerMatch match(500);
  EXPECT_EQ(places(match, {{10, 0}, {12, 2}, {13, 3}}), (std::vector<std::uint64_t>{10, 12, 13}));
}

/// The clock decides where count and clock differ, within a quarter of a period of a whole number of them.
TEST(TriggerMatch, the_clock_decides_within_a_quarter_period) {
  TriggerMatch match(500);
  EXPECT_EQ(places(match, {{10, 0}, {15, 1}, {16, 2.24}, {17, 3.0}}), (std::vector<std::uint64_t>{10, 11, 12, 13}));
}

/// Between whole numbers the clock cannot say: the count's step is taken, and it says so.
TEST(TriggerMatch, between_whole_periods_it_is_unsure_and_takes_the_count) {
  TriggerMatch match(500);
  match.take(10, kFrom);
  const auto out = match.take(11, kFrom + kPeriod * 13 / 10);
  EXPECT_EQ(out.said, Said::unsure);
  EXPECT_EQ(out.pulse, 11U);
  EXPECT_DOUBLE_EQ(out.periods, 1.3);
  const auto next = match.take(12, kFrom + kPeriod * 23 / 10);
  EXPECT_EQ(next.said, Said::matched) << "and goes on from that image";
  EXPECT_EQ(next.pulse, 12U);
  EXPECT_EQ(match.take(13, kFrom).said, Said::clock_set) << "back: set";
  EXPECT_EQ(match.take(14, kFrom).said, Said::clock_set) << "standing still while the count rose: set";
  EXPECT_EQ(match.take(15, kFrom + kPeriod).pulse, 15U) << "matched again from there";
}

/// A clock found set elsewhere (`CameraClock`) takes the count's step at that image.
TEST(TriggerMatch, a_clock_said_to_be_set_takes_the_count) {
  TriggerMatch match(500);
  match.take(10, kFrom);
  const auto out = match.take(11, kFrom + 3 * kPeriod, true);
  EXPECT_EQ(out.said, Said::clock_set);
  EXPECT_EQ(out.pulse, 11U);
}

/// Past 250 periods two clocks 500 ppm apart may have drifted 1/8 of a period: the clock checks the count, and picks none itself.
TEST(TriggerMatch, after_a_long_silence_the_clock_only_checks_the_count) {
  TriggerMatch match(500);
  match.take(10, kFrom);
  const auto agrees = match.take(1'010, kFrom + 1'000 * kPeriod + kPeriod / 2);
  EXPECT_EQ(agrees.said, Said::matched);
  EXPECT_EQ(agrees.pulse, 1'010U);
  const auto disagrees = match.take(2'010, kFrom + 2'010 * kPeriod);
  EXPECT_EQ(disagrees.said, Said::unsure);
  EXPECT_EQ(disagrees.pulse, 2'010U);
}

TEST(TriggerMatch, a_count_that_starts_over_begins_again_at_its_count) {
  TriggerMatch match(500);
  EXPECT_EQ(places(match, {{10, 0}, {11, 1}, {12, 3}}), (std::vector<std::uint64_t>{10, 11, 13}));
  match.start_over();
  const auto out = match.take(0, kFrom + 100 * kPeriod);
  EXPECT_EQ(out.said, Said::first);
  EXPECT_EQ(out.pulse, 0U);
  EXPECT_EQ(match.take(1, kFrom + 102 * kPeriod).pulse, 2U);
}

}  // namespace
}  // namespace xeyes
