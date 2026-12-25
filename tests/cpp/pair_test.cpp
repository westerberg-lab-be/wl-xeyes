// How the two eyes are joined (the design's §4.1): by pulse count, with at most 0.5 ms for the later one.
#include "xgaze/pair.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <random>
#include <utility>
#include <vector>

#include "allocations.hpp"

namespace xgaze {
namespace {

using live::Barcode;
using live::Mark;
using live::Sample;

constexpr std::int64_t kT = 5'000'000'000;  // any time at all
constexpr std::int64_t kWait = 500'000;

/// A good eye, told from any other by `x`.
live::EyeSample seen(float x) {
  live::EyeSample eye;
  eye.fine_mark = eye.coarse_mark = Mark::good;
  eye.fine = {x, 1};
  eye.coarse = {x, 2};
  eye.fine_confidence = eye.coarse_confidence = 1;
  eye.p1 = {x, 3};
  return eye;
}

void is(const live::EyeSample& eye, float x) {
  EXPECT_EQ(eye.fine_mark, Mark::good);
  EXPECT_EQ(eye.fine[0], x);
}

void is(const live::EyeSample& eye, Mark mark) {
  EXPECT_EQ(eye.fine_mark, mark);
  EXPECT_EQ(eye.coarse_mark, mark);
  EXPECT_TRUE(std::isnan(eye.fine[0]) && std::isnan(eye.coarse[0]) && std::isnan(eye.p1[0]));
  EXPECT_EQ(eye.fine_confidence, 0);
}

TEST(Pair, both_in_time) {
  Pair pair;
  EXPECT_FALSE(pair.offer(Eye::left, 10, kT + 5, seen(1), kT, Barcode::high));
  EXPECT_TRUE(pair.holds(Eye::left));
  EXPECT_FALSE(pair.holds(Eye::right));
  EXPECT_EQ(pair.due(), kT + kWait);
  const auto sample = pair.offer(Eye::right, 10, kT + 3, seen(2), kT + kWait - 1, Barcode::high);
  ASSERT_TRUE(sample);
  EXPECT_EQ(sample->pulse, 10U);
  EXPECT_EQ(sample->mid_ns, kT + 3) << "the earlier";
  EXPECT_EQ(sample->gap, 0) << "the first has none before it";
  EXPECT_EQ(sample->barcode, Barcode::high);
  EXPECT_EQ(sample->flags, live::kInStep);
  is(sample->left, 1);
  is(sample->right, 2);
  EXPECT_FALSE(pair.due());
  EXPECT_FALSE(pair.tick(kT + 100 * kWait)) << "given once";
  // The other way round too.
  EXPECT_FALSE(pair.offer(Eye::right, 11, kT, seen(4), kT));
  const auto next = pair.offer(Eye::left, 11, kT + 7, seen(3), kT);
  ASSERT_TRUE(next);
  EXPECT_EQ(next->mid_ns, kT);
  is(next->left, 3);
  is(next->right, 4);
}

TEST(Pair, a_late_eye_is_marked_late_after_500_us) {
  for (const bool came : {true, false}) {
    Pair pair;
    if (came) pair.arrived(Eye::right, 10);
    pair.arrived(Eye::right, 9);  // another pulse's says nothing of this one
    EXPECT_FALSE(pair.offer(Eye::left, 10, kT, seen(1), kT));
    EXPECT_FALSE(pair.tick(kT + 499'999));
    const auto sample = pair.tick(kT + 500'000);
    ASSERT_TRUE(sample);
    is(sample->left, 1);
    is(sample->right, came ? Mark::late : Mark::no_image);
    EXPECT_EQ(sample->flags, 0) << "one eye is in step with nothing";
    // Its measurement, when it comes, is for the file only.
    EXPECT_FALSE(pair.offer(Eye::right, 10, kT, seen(2), kT + 600'000));
    EXPECT_FALSE(pair.holds(Eye::right));
    EXPECT_EQ(pair.late(Eye::right), 1U);
    EXPECT_EQ(pair.late(Eye::left), 0U);
  }
  Pair patient(std::chrono::milliseconds(3));
  patient.offer(Eye::right, 1, kT, seen(1), kT);
  EXPECT_FALSE(patient.tick(kT + 2'999'999));
  EXPECT_TRUE(patient.tick(kT + 3'000'000));
}

TEST(Pair, each_eyes_mark_of_its_pulse_is_kept_and_a_missing_eye_states_none) {
  using live::PulseMark;
  const auto marked = [](float x, PulseMark mark) {
    live::EyeSample eye = seen(x);
    eye.pulse_mark = mark;
    return eye;
  };
  for (const auto& [left, right] : {std::pair{PulseMark::certain, PulseMark::not_certain}, std::pair{PulseMark::not_certain, PulseMark::certain}}) {
    for (const bool left_first : {true, false}) {
      Pair pair;
      const auto offer = [&](bool is_left, std::uint64_t pulse) {
        return pair.offer(is_left ? Eye::left : Eye::right, pulse, kT, marked(is_left ? 1 : 2, is_left ? left : right), kT);
      };
      EXPECT_FALSE(offer(left_first, 10));
      const auto both = offer(!left_first, 10);
      ASSERT_TRUE(both);
      EXPECT_EQ(both->left.pulse_mark, left);
      EXPECT_EQ(both->right.pulse_mark, right);
      // One eye alone: its image never came, or came and is late.
      for (const std::uint64_t pulse : {11U, 12U}) {
        if (pulse == 12) pair.arrived(left_first ? Eye::right : Eye::left, pulse);
        EXPECT_FALSE(offer(left_first, pulse));
        const auto one = pair.tick(kT + kWait);
        ASSERT_TRUE(one);
        const live::EyeSample& missing = left_first ? one->right : one->left;
        is(missing, pulse == 12 ? Mark::late : Mark::no_image);
        EXPECT_EQ(missing.pulse_mark, PulseMark::not_stated);
        EXPECT_EQ((left_first ? one->left : one->right).pulse_mark, left_first ? left : right);
      }
    }
  }
}

TEST(Pair, lateness_is_by_the_clock_not_by_when_it_is_asked) {
  Pair pair;
  pair.offer(Eye::left, 10, kT, seen(1), kT);
  // Nobody ticked in between, and the right eye comes half a millisecond after: late all the same.
  auto sample = pair.offer(Eye::right, 10, kT, seen(2), kT + kWait);
  ASSERT_TRUE(sample);
  is(sample->left, 1);
  is(sample->right, Mark::late);
  EXPECT_EQ(pair.late(Eye::right), 1U);
  // The late one told of first: the eye in time is the one that counts.
  pair.offer(Eye::right, 11, kT, seen(2), kT + kWait);
  sample = pair.offer(Eye::left, 11, kT, seen(1), kT);
  ASSERT_TRUE(sample);
  is(sample->left, 1);
  is(sample->right, Mark::late);
  EXPECT_EQ(pair.late(Eye::right), 2U);
}

TEST(Pair, a_late_eye_is_never_paired_with_another_pulse) {
  Pair pair;
  pair.offer(Eye::left, 10, kT, seen(10), kT);
  ASSERT_TRUE(pair.tick(kT + kWait));
  // The right eye's image of pulse 10 comes just before the left's of 11, within the wait of it.
  EXPECT_FALSE(pair.offer(Eye::right, 10, kT, seen(-10), kT + 900'000));
  EXPECT_FALSE(pair.offer(Eye::left, 11, kT, seen(11), kT + 1'000'000));
  const auto sample = pair.offer(Eye::right, 11, kT, seen(-11), kT + 1'100'000);
  ASSERT_TRUE(sample);
  EXPECT_EQ(sample->pulse, 11U);
  is(sample->left, 11);
  is(sample->right, -11);
}

TEST(Pair, an_eye_that_is_past_a_pulse_will_not_give_it) {
  Pair pair;
  pair.arrived(Eye::right, 10);  // and passed over
  pair.offer(Eye::left, 10, kT, seen(10), kT);
  auto sample = pair.offer(Eye::right, 11, kT, seen(-11), kT + 1);
  ASSERT_TRUE(sample);
  EXPECT_EQ(sample->pulse, 10U);
  is(sample->left, 10);
  is(sample->right, Mark::late);
  // The slower eye's older pulse goes out first, and the newer one still waits for it.
  sample = pair.offer(Eye::left, 12, kT, seen(12), kT + 2);
  ASSERT_TRUE(sample);
  EXPECT_EQ(sample->pulse, 11U);
  is(sample->left, Mark::no_image);
  is(sample->right, -11);
  EXPECT_FALSE(pair.offer(Eye::left, 12, kT, seen(99), kT + 3)) << "the same one twice: the first stands";
  sample = pair.offer(Eye::right, 12, kT, seen(-12), kT + 4);
  ASSERT_TRUE(sample);
  is(sample->left, 12);

  pair.offer(Eye::right, 20, kT, seen(-20), kT);
  sample = pair.offer(Eye::left, 19, kT, seen(19), kT);
  ASSERT_TRUE(sample);
  EXPECT_EQ(sample->pulse, 19U);
  is(sample->right, Mark::no_image);
  sample = pair.offer(Eye::left, 20, kT, seen(20), kT);
  ASSERT_TRUE(sample);
  EXPECT_EQ(sample->pulse, 20U);
  EXPECT_EQ(sample->gap, 0);
  is(sample->right, -20);
}

TEST(Pair, nothing_waits_for_an_eye_that_is_gone) {
  Pair pair;
  pair.offer(Eye::left, 10, kT, seen(10), kT);
  EXPECT_FALSE(pair.tick(kT + 1));
  pair.gone(Eye::right);
  EXPECT_EQ(pair.due(), kT);
  ASSERT_TRUE(pair.tick(kT + 1));
  for (std::uint64_t pulse = 11; pulse < 14; ++pulse) {
    EXPECT_FALSE(pair.offer(Eye::left, pulse, kT, seen(1), kT));
    const auto sample = pair.tick(kT);
    ASSERT_TRUE(sample);
    EXPECT_EQ(sample->pulse, pulse);
    is(sample->right, Mark::no_image);
  }
  // What it gave before it went still pairs.
  Pair other;
  other.offer(Eye::right, 5, kT, seen(-5), kT);
  other.gone(Eye::right);
  EXPECT_FALSE(other.tick(kT + 1));
  const auto sample = other.offer(Eye::left, 5, kT, seen(5), kT + 2);
  ASSERT_TRUE(sample);
  is(sample->right, -5);
}

TEST(Pair, a_gap_is_counted) {
  const auto gap = [](std::uint64_t from, std::uint64_t to) {
    Pair pair;
    for (const std::uint64_t pulse : {from, to}) {
      pair.offer(Eye::left, pulse, kT, seen(1), kT);
      const auto sample = pair.offer(Eye::right, pulse, kT, seen(1), kT);
      if (pulse == to) return static_cast<int>(sample->gap);
    }
    return -1;
  };
  EXPECT_EQ(gap(10, 14), 3);
  EXPECT_EQ(gap(10, 11), 0);
  EXPECT_EQ(gap(1, 2 + 65'534), 65'534);
  EXPECT_EQ(gap(1, 2 + 65'535), 65'535);
  EXPECT_EQ(gap(1, 1'000'000), 65'535) << "it stops there";
}

TEST(Pair, two_barcode_readings_that_differ_are_unknown) {
  const auto line = [](Barcode left, Barcode right) {
    Pair pair;
    pair.offer(Eye::left, 1, kT, seen(1), kT, left);
    return pair.offer(Eye::right, 1, kT, seen(1), kT, right)->barcode;
  };
  EXPECT_EQ(line(Barcode::low, Barcode::low), Barcode::low);
  EXPECT_EQ(line(Barcode::high, Barcode::low), Barcode::unknown);
  EXPECT_EQ(line(Barcode::unknown, Barcode::low), Barcode::low);
  EXPECT_EQ(line(Barcode::high, Barcode::unknown), Barcode::high);
}

/// Whatever comes, in whatever order: the pulses given only rise, each sample holds its own pulse's
/// measurements, the gaps add up, and nothing allocates.
TEST(Pair, pulses_never_go_back) {
  std::mt19937 random(4);
  const auto up_to = [&](int most) { return std::uniform_int_distribution<int>(0, most)(random); };
  Pair pair;
  std::optional<std::uint64_t> last;
  std::uint64_t given = 0, gaps = 0, first = 0;
  std::array<std::uint64_t, 2> at{1, 1};
  std::int64_t now = kT;
  const auto check = [&](const std::optional<Sample>& sample) {
    if (!sample) return;
    if (last && sample->pulse <= *last) ADD_FAILURE() << sample->pulse << " after " << *last;
    if (!last) first = sample->pulse;
    last = sample->pulse;
    ++given;
    gaps += sample->gap;
    const auto own = static_cast<float>(sample->pulse);
    if (sample->left.fine_mark == Mark::good && sample->left.fine[0] != own) ADD_FAILURE() << "another pulse's left eye";
    if (sample->right.fine_mark == Mark::good && sample->right.fine[0] != -own) ADD_FAILURE() << "another pulse's right eye";
  };
  const std::size_t before = allocations();
  for (int k = 0; k < 200'000; ++k) {
    now += up_to(300'000);
    const std::size_t eye = up_to(1);
    // Mostly forward, at times over a few, and at times one that is long over.
    const std::uint64_t pulse = up_to(50) == 0 && at[eye] > 9 ? at[eye] - up_to(8) : (at[eye] += 1 + (up_to(9) == 0 ? up_to(3) : 0));
    const Eye which = eye == 1 ? Eye::right : Eye::left;
    if (up_to(1) == 0) pair.arrived(which, pulse);
    check(pair.offer(which, pulse, now, seen(eye == 1 ? -static_cast<float>(pulse) : static_cast<float>(pulse)), now));
    check(pair.tick(now));
  }
  EXPECT_EQ(allocations(), before);
  EXPECT_GT(given, 50'000U);
  EXPECT_EQ(gaps + given, *last - first + 1);
}

}  // namespace
}  // namespace xgaze
