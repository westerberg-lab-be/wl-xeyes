// What `control.cpp` stands on, by itself. The commands are in tests/test_control.py.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <vector>

#include "control_shape.hpp"
#include "lamp_dim.hpp"
#include "setting_facts.hpp"
#include "setting_names.hpp"
#include "watch.hpp"
#include "xeyes/finder.hpp"
#include "xeyes/setup.hpp"
#include "xeyes/validity.hpp"

namespace xeyes {
namespace {

using Bytes = std::vector<std::uint8_t>;

TEST(Shape, one_whole_value_and_nothing_more) {
  for (const Bytes& good : {Bytes{0xC0}, Bytes{0x05}, Bytes{0xFF}, Bytes{0x80}, Bytes{0x81, 0xA1, 'v', 0x01}, Bytes{0x92, 0x01, 0xA0},
                            Bytes{0xCB, 0, 0, 0, 0, 0, 0, 0, 0}, Bytes{0xCF, 0, 0, 0, 0, 0, 0, 0, 0}, Bytes{0xCA, 0, 0, 0, 0}, Bytes{0xCD, 0, 0},
                            Bytes{0xD0, 0}, Bytes{0xD9, 1, 'a'}, Bytes{0xDA, 0, 1, 'a'}, Bytes{0xDB, 0, 0, 0, 1, 'a'}, Bytes{0xC4, 1, 7},
                            Bytes{0xC5, 0, 1, 7}, Bytes{0xC6, 0, 0, 0, 1, 7}, Bytes{0xDC, 0, 1, 7}, Bytes{0xDD, 0, 0, 0, 1, 7},
                            Bytes{0xDE, 0, 1, 7, 7}, Bytes{0xDF, 0, 0, 0, 1, 7, 7}, Bytes{0x91, 0x91, 0x90}}) {
    EXPECT_TRUE(one_msgpack_value(good)) << int{good[0]};
    Bytes more = good;
    more.push_back(0xC0);
    EXPECT_FALSE(one_msgpack_value(more)) << "two values, " << int{good[0]};
    EXPECT_FALSE(one_msgpack_value(std::span(good).first(good.size() - 1))) << "half a value, " << int{good[0]};
  }
  for (const Bytes& bad : {Bytes{}, Bytes{0xC1}, Bytes{0xD4, 1, 1}, Bytes{0xC7, 1, 1, 1}, Bytes{0xDD, 0xFF, 0xFF, 0xFF, 0xFF},
                           Bytes{0xDF, 0xFF, 0xFF, 0xFF, 0xFF}, Bytes{0xC6, 0xFF, 0xFF, 0xFF, 0xFF, 1}, Bytes{0xDF, 0x80, 0, 0, 0}}) {
    EXPECT_FALSE(one_msgpack_value(bad));
  }
}

TEST(Shape, lists_in_lists_go_only_so_deep) {
  Bytes deep(kDeepest + 1, 0x91);
  deep.back() = 0xC0;
  EXPECT_TRUE(one_msgpack_value(deep));
  deep.insert(deep.begin(), 0x91);
  EXPECT_FALSE(one_msgpack_value(deep));
  EXPECT_FALSE(one_msgpack_value(Bytes(kLongestRequest, 0x91)));
}

TEST(Shape, any_bytes_at_all_come_to_an_end) {
  std::mt19937 random(7);
  std::size_t whole = 0;
  for (int k = 0; k < 200'000; ++k) {
    Bytes bytes(random() % 40);
    for (auto& one : bytes) one = static_cast<std::uint8_t>(random());
    whole += one_msgpack_value(bytes);
  }
  EXPECT_GT(whole, 0U);
}

TEST(SettingFacts, every_setting_is_there_and_both_ends_can_be_used) {
  Settings find;
  Limits judge;
  const auto names = setting_names(find, judge);
  EXPECT_EQ(names.size(), kSettingFacts.size());
  for (const SettingFact& fact : kSettingFacts) {
    ASSERT_TRUE(names.contains(std::string(fact.name))) << fact.name;
    EXPECT_FALSE(fact.label.empty() || fact.means.empty()) << fact.name;
    EXPECT_TRUE(fact.low < fact.high && fact.step > 0) << fact.name;
    const auto& numbers = names.at(std::string(fact.name));
    for (const Number& one : numbers) {
      EXPECT_TRUE(one(nullptr) >= fact.low && one(nullptr) <= fact.high) << fact.name << ": the usual value is not allowed";
    }
    for (const double end : {fact.low, fact.high}) {
      Settings s;
      Limits l;
      const auto here = setting_names(s, l);
      const auto& all = here.at(std::string(fact.name));
      if (fact.name == "p1_full_mm" || fact.name == "pupil_mm") {  // the smallest, then the largest
        all[end == fact.low ? 0 : 1](&end);
      } else {
        for (const Number& one : all) one(&end);
      }
      EXPECT_NO_THROW(Finder(s, 400, 340, 30.F)) << fact.name << " = " << end;
      EXPECT_NO_THROW(Judge(l, 1000)) << fact.name << " = " << end;
    }
  }
  EXPECT_EQ(fact_of("shrinkage"), nullptr);
}

/// XY-072, welfare item 2, the lamp's warning only: where `lamp_dim` begins and ends, at the very edges. The threshold and the band are
/// the defaults and others; "just below" is the next number down.
TEST(LampDim, begins_below_the_threshold_and_ends_only_past_its_band) {
  const auto below = [](double x) { return std::nextafter(x, -1.0); };
  for (const double dim : {xeyes::Setup{}.lamp_dim_part, 0.5, 0.9}) {
    for (const double band : {xeyes::Setup{}.lamp_dim_band, 0.01, 0.1}) {
      const double end = dim + band;  // as the rule adds them
      // Not said yet: it begins where it always did, whatever the band.
      EXPECT_FALSE(lamp_looks_dim(dim, dim, band, false)) << dim << " " << band << ": at the threshold, not yet";
      EXPECT_TRUE(lamp_looks_dim(below(dim), dim, band, false)) << dim << " " << band;
      EXPECT_TRUE(lamp_looks_dim(dim - band, dim, band, false)) << dim << " " << band;
      EXPECT_FALSE(lamp_looks_dim(below(end), dim, band, false)) << dim << " " << band << ": inside the band, not begun";
      // Said: it holds at the threshold and inside the band, and ends at the threshold plus the band.
      EXPECT_TRUE(lamp_looks_dim(dim - band, dim, band, true)) << dim << " " << band;
      EXPECT_TRUE(lamp_looks_dim(dim, dim, band, true)) << dim << " " << band;
      EXPECT_TRUE(lamp_looks_dim(below(end), dim, band, true)) << dim << " " << band << ": just inside the band, held";
      EXPECT_FALSE(lamp_looks_dim(end, dim, band, true)) << dim << " " << band << ": at the threshold plus the band, over";
      EXPECT_FALSE(lamp_looks_dim(1.0, dim, band, true)) << dim << " " << band;
      // A P1 not seen in enough images is not dim by this rule, said or not.
      EXPECT_FALSE(lamp_looks_dim(std::numeric_limits<double>::quiet_NaN(), dim, band, true));
    }
  }
}

/// A band of 0 is the rule before XY-072, for every reading and whether it was said or not.
TEST(LampDim, a_band_of_0_is_the_rule_without_one) {
  const double dim = xeyes::Setup{}.lamp_dim_part;
  for (const double part : {0.0, 0.5, std::nextafter(dim, -1.0), dim, std::nextafter(dim, 2.0), 0.75, 1.0, 1.5, std::numeric_limits<double>::quiet_NaN()}) {
    for (const bool said : {false, true}) EXPECT_EQ(lamp_looks_dim(part, dim, 0, said), part < dim) << part << " " << said;
  }
}

TEST(LampDim, the_console_can_set_the_default_and_both_ends) {
  const SettingFact& fact = kLampDimBandFact;
  EXPECT_TRUE(fact.low == 0 && fact.low < fact.high && fact.step > 0 && !fact.whole && !fact.label.empty() && fact.means.ends_with("."));
  const double usual = xeyes::Setup{}.lamp_dim_band;
  EXPECT_TRUE(usual > fact.low && usual < fact.high) << "a small band, inside what the console allows";
  for (const double band : {fact.low, usual, fact.high}) EXPECT_EQ(lamp_dim_band_refused(band, xeyes::Setup{}.lamp_dim_part), "") << band;
  EXPECT_NE(lamp_dim_band_refused(-0.01, 0.7), "");
  EXPECT_NE(lamp_dim_band_refused(std::numeric_limits<double>::quiet_NaN(), 0.7), "");
  EXPECT_NE(lamp_dim_band_refused(0.2, 0.9), "") << "it could not end with P1 as bright as usual";
  EXPECT_EQ(lamp_dim_band_refused(0, 1), "") << "a threshold the file allows, with no band, as before";
  EXPECT_TRUE(lamp_dim_band_allowed(0) && lamp_dim_band_allowed(0.2) && !lamp_dim_band_allowed(0.21) && !lamp_dim_band_allowed(-0.01));
  EXPECT_FALSE(lamp_dim_band_allowed(std::numeric_limits<double>::quiet_NaN()));
  for (const double dim : {0.7, 0.8, 0.9, 0.96, 0.97, 0.99, 1.0, 1.0 / 3}) {
    const double most = lamp_dim_band_most(dim);
    EXPECT_EQ(lamp_dim_band_refused(most, dim), "") << dim << ": the widest the file is narrowed to is allowed";
    EXPECT_NEAR(most, std::max(0.0, 1 - dim), 1e-12) << dim;
  }
}

/// What the console says of P1 before it is lost (weakness A2 of the comparison): in a tenth of the images that show it, and in words.
TEST(Watch, says_that_p1_fills_the_range_no_longer) {
  EXPECT_FALSE(dim_words(0, 0));
  EXPECT_FALSE(dim_words(1000, 99));
  ASSERT_TRUE(dim_words(1000, 100));
  EXPECT_NE(dim_words(1000, 604)->find("in 60% of the images"), std::string::npos);
}

TEST(Watch, says_that_two_spots_are_alike_however_seldom_and_what_to_do) {
  EXPECT_FALSE(two_words(1000, 0));
  EXPECT_FALSE(two_words(0, 0));
  EXPECT_NE(two_words(1000, 1)->find("less than 1% of its images"), std::string::npos);
  EXPECT_NE(two_words(1000, 400)->find("in 40% of its images. Those images give no signal"), std::string::npos);
  EXPECT_NE(two_words(1000, 400)->find("Take the other away"), std::string::npos);
}

TEST(Watch, says_that_p1_is_held_too_dim_and_when_to_restart) {
  EXPECT_FALSE(too_dim_words(0, 0));
  EXPECT_FALSE(too_dim_words(1000, 99));
  ASSERT_TRUE(too_dim_words(1000, 100));
  const std::string words = *too_dim_words(1000, 1000);
  EXPECT_NE(words.find("in 100% of its images"), std::string::npos);
  EXPECT_LT(words.find("do not restart"), words.find("press restart, between two trials"));
  EXPECT_LT(words.find("If you are not sure which it is, do not restart. "), words.find("press restart, between two trials"));
}

TEST(Watch, says_that_the_image_is_getting_softer_half_way_to_the_limit) {
  const Watched usual{0.040, 0.032, 6, 5}, none;
  EXPECT_FALSE(soft_words(usual, usual, 0.05, 0.06));
  EXPECT_FALSE(soft_words(usual, {0.0449, 0.0459, 6, 5}, 0.05, 0.06));
  EXPECT_NE(soft_words(usual, {0.0451, 0.032, 6, 5}, 0.05, 0.06)->find("the bright reflection is 0.045 mm wide and was 0.040 mm"), std::string::npos);
  EXPECT_NE(soft_words(usual, {0.040, 0.0461, 6, 5}, 0.05, 0.06)->find("the fine one is 0.046 mm"), std::string::npos);
  EXPECT_FALSE(soft_words(none, usual, 0.05, 0.06));
  EXPECT_FALSE(soft_words(usual, none, 0.05, 0.06));
  EXPECT_FALSE(soft_words({0.055, 0.032, 6, 5}, {0.054, 0.032, 6, 5}, 0.05, 0.06)) << "past the limit from the start, and no softer";
}

TEST(Watch, says_how_far_and_which_way_the_eye_has_moved_in_the_image) {
  const Watched usual{0.040, 0.032, 6, 5}, none;
  EXPECT_FALSE(slid_words(usual, {0.040, 0.032, 6.3, 5.3}, 12, 10));
  const auto said = slid_words(usual, {0.040, 0.032, 5.4, 5.8}, 12, 10);
  ASSERT_TRUE(said);
  EXPECT_NE(said->find("moved by 1.0 mm (0.6 mm left, 0.8 mm down), and is 4.2 mm from the image's edge"), std::string::npos) << *said;
  EXPECT_FALSE(slid_words(none, usual, 12, 10));
  EXPECT_FALSE(slid_words(usual, none, 12, 10));
}

}  // namespace
}  // namespace xeyes
