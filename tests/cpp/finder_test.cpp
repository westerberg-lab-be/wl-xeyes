// The finder's and the judge's C++ side alone. What they find, and that they agree with Python, is
// tests/test_finder.py's, test_validity.py's and test_agreement.py's, through xgaze-find.
#include "xgaze/finder.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <vector>

#include "allocations.hpp"
#include "plain_eye.hpp"
#include "xgaze/validity.hpp"

namespace xgaze {
namespace {

bool nothing(const Found& f) {
  const std::array all{f.pupil[0], f.pupil[1], f.axes_px[0], f.axes_px[1], f.angle_rad, f.p1[0], f.p1[1], f.p1_height,
                       f.p1_sigma_px, f.p1_misfit, f.p4[0], f.p4[1], f.p4_height, f.p4_sigma_px, f.p4_misfit, f.noise_dn,
                       f.lid_upper_mm, f.lid_lower_mm};
  return f.rays_used == 0 && std::ranges::all_of(all, [](double v) { return std::isnan(v); });
}

TEST(Finder, FindsAnEyeWithoutAskingForMemory) {
  Finder finder(Settings{}, kWide, kHigh, kUm);
  Judge judge(Limits{}, 1000);
  const Picture picture = eye(), moved = eye(230, 150);
  const std::size_t before = allocations();
  Found found;
  live::EyeSample sample;
  for (std::uint64_t k = 0; k < 2000; ++k) {  // past the judge's longest memory
    found = finder.find(k % 100 < 50 ? picture : moved);
    sample = judge.judge(found, kUm, k);
  }
  EXPECT_EQ(allocations(), before);
  EXPECT_NEAR(found.pupil[0], 230, 0.3);
  EXPECT_NEAR(found.pupil[1], 150, 0.3);
  EXPECT_NEAR(found.p1[0], 224.6, 0.1);
  EXPECT_NEAR(found.p4[1], 136.5, 0.2);
  EXPECT_EQ(sample.fine_mark, live::Mark::good);
}

TEST(Finder, FindsNothingInBlackWhiteOrNoise) {
  Finder finder(Settings{}, kWide, kHigh, kUm);
  const std::size_t size = static_cast<std::size_t>(kWide) * kHigh;
  finder.find(eye());  // and what it found before does not help
  std::vector<Picture> pictures{Picture(size, 0), Picture(size, 255), Picture(size, 90)};
  std::mt19937 random(2);
  std::uniform_int_distribution<int> any(0, 255);
  std::normal_distribution<double> dark(30, 3);
  for (int k = 0; k < 5; ++k) {
    Picture noisy(size), dim(size);
    for (auto& p : noisy) p = static_cast<std::uint8_t>(any(random));
    for (auto& p : dim) p = static_cast<std::uint8_t>(std::clamp(std::round(dark(random)), 0.0, 255.0));
    pictures.push_back(noisy), pictures.push_back(dim);
  }
  const std::size_t before = allocations();
  for (std::size_t k = 0; k < pictures.size(); ++k) EXPECT_TRUE(nothing(finder.find(pictures[k]))) << k;
  EXPECT_EQ(allocations(), before);
}

/// The eye near and past every side, pictures of hard edges, and sizes that leave no room: under the
/// sanitizers a step outside the picture stops the test.
TEST(Finder, StaysInsideThePicture) {
  Finder finder(Settings{}, kWide, kHigh, kUm);
  for (int x = -60; x <= kWide + 60; x += 40)
    for (int y = -60; y <= kHigh + 60; y += 40) finder.find(eye(x, y));
  Picture stripes(kWide * kHigh);
  for (int period = 2; period < 200; period += 13) {
    for (std::size_t k = 0; k < stripes.size(); ++k) stripes[k] = (k % kWide + k / kWide) / period % 2 ? 255 : 20;
    finder.find(stripes);
  }
  for (const auto& [wide, high] : {std::pair{1, 1}, {7, 900}, {33, 33}, {40, 300}, {300, 40}, {61, 67}}) {
    Finder small(Settings{}, wide, high, kUm);
    Picture picture(static_cast<std::size_t>(wide) * high, 90);
    for (std::size_t k = 0; k < picture.size(); ++k) {
      const int dx = static_cast<int>(k % wide) - wide / 2, dy = static_cast<int>(k / wide) - high / 2;
      if (dx * dx + dy * dy < 400) picture[k] = 30;
      if (dx * dx + dy * dy < 9) picture[k] = 255;
    }
    small.find(picture);
  }
}

TEST(Finder, APictureOfAnotherSizeGivesNothing) {
  Finder finder(Settings{}, kWide, kHigh, kUm);
  EXPECT_TRUE(nothing(finder.find({})));
  EXPECT_TRUE(nothing(finder.find(Picture(kWide * kHigh - 1, 50))));
}

TEST(Finder, RefusesSettingsThatCannotWork) {
  const auto refused = [](auto change, int wide = kWide, float um = kUm) {
    Settings s;
    change(s);
    EXPECT_THROW(Finder(s, wide, kHigh, um), std::invalid_argument);
  };
  refused([](Settings& s) { s.shrink = 1; });
  refused([](Settings& s) { s.fit_steps = 0; });
  refused([](Settings& s) { s.pupil_rays = 8; });
  refused([](Settings& s) { s.full_dn = 256; });
  refused([](Settings& s) { s.p4_model[2] = kNotFound; });
  refused([](Settings& s) { s.p4_search_mm = 0; });
  refused([](Settings& s) { s.p1_reach_mm = kNotFound; });
  refused([](Settings& s) { s.pupil_mm = {5, 2}; });
  refused([](Settings& s) { s.p1_full_mm = {0.5, 0.2}; });
  refused([](Settings& s) { s.p1_patch_mm = 19; });
  refused([](Settings&) {}, 0);
  refused([](Settings&) {}, kWide, 0);
}

TEST(Finder, LearnsOneAnimalsModel) {
  const std::array<double, 6> model{0.3, -0.5, 0.1, -0.2, 0.05, -0.7};
  std::vector<Found> found(2);  // two pictures with nothing in them
  for (int k = 0; k < 15; ++k) {
    Found f;
    const double u = -0.2 + 0.1 * (k % 5), v = 0.8 + 0.15 * (k / 5);
    f.pupil = {300.0 + k, 200.0 - k};
    f.p1 = {f.pupil[0] + u / 0.03, f.pupil[1] + v / 0.03};
    f.p4 = {f.pupil[0] + (model[0] + model[1] * u + model[2] * v) / 0.03,
            f.pupil[1] + (model[3] + model[4] * u + model[5] * v) / 0.03};
    found.push_back(f);
  }
  const auto learned = learn_p4_model(found, 30);
  ASSERT_TRUE(learned);
  for (std::size_t k = 0; k < 6; ++k) EXPECT_NEAR((*learned)[k], model[k], 1e-9);
  EXPECT_FALSE(learn_p4_model(std::span(found).first(11), 30));  // nine with all three
  for (Found& f : found) f.p1[1] = f.pupil[1];                    // never up or down
  EXPECT_FALSE(learn_p4_model(found, 30));
}

/// Two spots that nothing tells apart are refused, unless the last picture says which is P1: a new finder must know it too.
TEST(Finder, FollowsAnotherFromItsLastPicture) {
  const Picture two = two_alike();
  Finder first(Settings{}, kWide, kHigh, kUm);
  EXPECT_TRUE(std::isnan(first.find(two).p1[0]));
  first.find(eye());
  Settings other;
  other.p4_search_mm = 0.4;
  Finder next(other, kWide, kHigh, kUm);
  next.follow(first);
  EXPECT_NEAR(next.find(two, true).p1[1], 197.5, 0.2);
}

/// One missed image, and where P1 was says nothing: a place carried over a gap is what called the wrong spot good after a blink.
/// `test_validity.py` asks the same of the Python.
TEST(Judge, P1sPlaceIsGoodForTheVeryNextImageOnly) {
  Judge judge(Limits{}, 500);
  Finder finder(Settings{}, kWide, kHigh, kUm);
  const Found well = finder.find(eye());
  Found lost = well, jumped = well;
  lost.p1 = {kNotFound, kNotFound}, jumped.p1 = {100, 100};
  const auto only = [&](std::uint64_t which) {
    for (std::uint64_t pulse = 0; pulse < 2000; ++pulse) EXPECT_EQ(judge.p1_held(pulse), pulse == which) << pulse;
  };
  constexpr std::uint64_t kNone = 5000;
  only(kNone);
  judge.judge(well, kUm, 7);
  only(8);
  judge.judge(lost, kUm, 8);
  only(kNone);
  judge.judge(well, kUm, 9);
  only(10);
  EXPECT_EQ(judge.judge(jumped, kUm, 10).coarse_mark, live::Mark::not_believable);
  only(kNone);
  judge.judge(well, kUm, 3);  // the count starts over
  only(4);
}

/// While images keep coming 10 ms or more apart there is no signal: "Give no eye position" (the PI, 2026-12-24; docs/decisions.md).
TEST(Judge, ImagesThatKeepComing10MsApartGiveNoSignal) {
  using enum live::Mark;
  Finder finder(Settings{}, kWide, kHigh, kUm);
  const Found well = finder.find(eye());
  for (const std::uint64_t apart : {9, 10, 50}) {
    Judge judge(Limits{}, 1000);
    std::uint64_t pulse = 0;
    const auto next = [&](std::uint64_t later, live::Mark mark) {
      const live::EyeSample sample = judge.judge(well, kUm, pulse += later);
      EXPECT_EQ(sample.fine_mark, mark) << apart << " ms apart, at " << pulse;
      EXPECT_EQ(sample.coarse_mark, mark) << apart << " ms apart, at " << pulse;
    };
    next(1, good);  // the very first value of all
    for (int k = 0; k < 200; ++k) next(apart, apart < 10 ? good : not_believable);
    // They come in time again after one more such gap: one image, and then good.
    next(20, not_believable);
    for (int k = 0; k < 20; ++k) next(1, good);
  }
}

TEST(Judge, OtherLimitsKeepWhatIsKnownOfTheEye) {
  Judge judge(Limits{}, 1000);
  Finder finder(Settings{}, kWide, kHigh, kUm);
  const Found well = finder.find(eye());
  Found shut = well;
  shut.lid_upper_mm = shut.lid_lower_mm = -1;
  std::uint64_t pulse = 0;
  Found open = well;
  open.lid_upper_mm = 3.6, open.lid_lower_mm = -4;
  for (; pulse < 50; ++pulse) judge.judge(open, kUm, pulse);
  EXPECT_EQ(judge.judge(shut, kUm, pulse++).fine_mark, live::Mark::blink);
  Limits blind;
  blind.p4_min_snr = 1e6;
  judge.change(blind);
  Found half = well;
  half.lid_upper_mm = 2.3, half.lid_lower_mm = -2;
  for (int k = 0; k < 30; ++k) EXPECT_EQ(judge.judge(half, kUm, pulse++).fine_mark, live::Mark::blink) << "still the same blink";
  pulse += 100;
  for (int k = 0; k < 20; ++k) judge.judge(open, kUm, pulse++);
  EXPECT_EQ(judge.judge(open, kUm, pulse++).fine_mark, live::Mark::p4_lost);
}

TEST(Judge, RefusesLimitsThatCannotWork) {
  const auto refused = [](auto change, double rate = 1000) {
    Limits l;
    change(l);
    EXPECT_THROW(Judge(l, rate), std::invalid_argument);
  };
  refused([](Limits& l) { l.p4_min_snr = 0; });
  refused([](Limits& l) { l.speed_mm_per_ms = kNotFound; });
  refused([](Limits& l) { l.lid_drop = 1; });
  refused([](Limits& l) { l.covered = 1.5; });
  refused([](Limits& l) { l.lid_drop_ms = 2000; });
  refused([](Limits&) {}, 0);
  refused([](Limits&) {}, kNotFound);
}

/// Welfare item 3 (XY-020). A lid at rest over part of the pupil leaves fine good; over the pupil's middle never, not even where
/// P4 is lower still, which no simulated picture shows. And no memory is asked for.
TEST(Judge, KeepsFineUnderALidAtRestAndNeverWithTheMiddleHidden) {
  Found f;
  f.pupil = {200, 170}, f.axes_px = {167, 137}, f.angle_rad = 0, f.rays_used = 64, f.noise_dn = 2;
  f.p1 = {194.6, 197.5}, f.p1_height = 7200, f.p1_sigma_px = 1.33, f.p1_misfit = 1.1;
  f.p4 = {218.9, 156.5}, f.p4_height = 90, f.p4_sigma_px = 1.07, f.p4_misfit = 1;
  f.lid_upper_mm = 3.6, f.lid_lower_mm = -4;
  Judge judge(Limits{}, 1000);
  std::uint64_t pulse = 0;
  live::EyeSample last;
  const std::size_t before = allocations();
  for (int k = 0; k < 100; ++k) last = judge.judge(f, kUm, ++pulse);
  EXPECT_EQ(last.coarse_mark, live::Mark::good);
  f.lid_upper_mm = 0.7;  // 0.295 mm above P4
  for (int k = 0; k < 60; ++k) last = judge.judge(f, kUm, ++pulse);
  EXPECT_EQ(last.fine_mark, live::Mark::good);
  EXPECT_EQ(last.coarse_mark, live::Mark::pupil_lost);
  EXPECT_NEAR(last.fine[0], -24.3, 1e-4);
  EXPECT_GT(last.fine_confidence, 0);
  EXPECT_TRUE(std::isnan(last.coarse[0]));
  f.lid_upper_mm = -0.1, f.p4 = {230, 180};  // 0.2 mm above P4, and past the middle
  for (int k = 0; k < 60; ++k) {
    last = judge.judge(f, kUm, ++pulse);
    ASSERT_EQ(last.fine_mark, live::Mark::blink);
    ASSERT_EQ(last.coarse_mark, live::Mark::blink);
  }
  EXPECT_EQ(allocations(), before);
}

/// Both lids in view, or the upper alone: half open ends no blink, until a second has made that the rest.
TEST(Judge, ABlinkEndsWhenTheLidsAreOpenAgain) {
  for (const double lower : {-4.0, kNotFound}) {
    Judge judge(Limits{}, 1000);
    std::uint64_t pulse = 0;
    const auto blinks = [&](double upper, double low, int pictures) {
      Found f;
      f.pupil = {200, 170};
      f.axes_px = {167, 137};
      f.angle_rad = 0;
      f.rays_used = 64;
      f.lid_upper_mm = upper;
      f.lid_lower_mm = low;
      int blinking = 0;
      for (int k = 0; k < pictures; ++k) blinking += judge.judge(f, kUm, ++pulse).fine_mark == live::Mark::blink;
      return blinking;
    };
    const double half = std::isfinite(lower) ? -1.8 : kNotFound;
    EXPECT_EQ(blinks(3.6, lower, 1100), 0);
    EXPECT_EQ(blinks(0.5, lower, 20), 20);
    EXPECT_EQ(blinks(2.1, half, 200), 200);
    EXPECT_EQ(blinks(3.6, lower, 100), 9);
    EXPECT_EQ(blinks(0.5, lower, 20), 20);
    EXPECT_LT(blinks(2.1, half, 1100), 1000);
    EXPECT_EQ(blinks(0.5, half, 20), 20);
    EXPECT_EQ(blinks(2.1, half, 100), 9);
  }
}

TEST(Pad, MarksBeforeAndAfterABlink) {
  using live::Mark;
  for (const int rate : {500, 1000}) {
    std::vector<Mark> marks(static_cast<std::size_t>(rate), Mark::good);
    const int first = rate / 2, last = first + rate / 10;
    std::fill(marks.begin() + first, marks.begin() + last + 1, Mark::blink);
    marks[5] = Mark::p1_lost;
    const auto padded = pad(marks, rate);
    ASSERT_EQ(padded.size(), marks.size());
    for (int k = 0; k < rate; ++k)
      EXPECT_EQ(padded[static_cast<std::size_t>(k)] != 0, k >= first - rate / 20 && k <= last + rate * 8 / 100) << k;
  }
  EXPECT_EQ(pad(std::vector{Mark::blink, Mark::good}, 1000), (std::vector<std::uint8_t>{1, 1}));
  EXPECT_TRUE(pad({}, 1000).empty());
}

}  // namespace
}  // namespace xgaze
