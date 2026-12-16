// What `control.cpp` stands on, by itself. The commands are in tests/test_control.py.
#include <gtest/gtest.h>

#include <random>
#include <vector>

#include "control_shape.hpp"
#include "setting_facts.hpp"
#include "setting_names.hpp"
#include "xeyes/finder.hpp"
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
  Bytes deep(kDeepest, 0x91);
  deep.push_back(0xC0);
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

}  // namespace
}  // namespace xeyes
