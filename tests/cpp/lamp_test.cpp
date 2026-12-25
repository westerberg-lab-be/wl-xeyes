// The lamp points into an animal's eyes, and the slides move in front of its head: what may be asked of either.
#include "xgaze/lamp.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

#include "xgaze/motors.hpp"

namespace xgaze {
namespace {

static_assert(!std::is_default_constructible_v<LampLevel>);
static_assert(!std::is_constructible_v<LampLevel, int>, "a level comes from the list, and from nowhere else");
static_assert(!std::is_convertible_v<int, LampLevel>);

struct CountingLamp final : Lamp {
  int asked = 0;
  std::string ask(LampLevel level) override {
    ++asked;
    level_ = level.w_per_m2();
    return {};
  }
};

/// The PI's list (2026-12-24), written out: a level added, left out or changed is a change for the PI to see.
TEST(Lamp, the_levels_are_exactly_these) {
  EXPECT_EQ(std::vector<int>(kLampLevels.begin(), kLampLevels.end()),
            (std::vector{0, 2, 3, 4, 6, 8, 10, 12, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70}));
  EXPECT_EQ(kHighestLampLevel, 70);
}

TEST(Lamp, none_above_70_can_be_made) {
  CountingLamp lamp;
  for (const int level : {71, 75, 80, 85, 88}) {
    EXPECT_FALSE(LampLevel::of(level)) << level;
    EXPECT_NE(set_lamp(lamp, level, false), "") << level;
  }
  EXPECT_EQ(lamp.asked, 0);
  EXPECT_FALSE(lamp.level());
  for (const int level : kLampLevels) EXPECT_LE(level, 70);
}

/// All lamps share one allowance at the animal's eyes, about 90 W/m². The behavior cameras' lamps come to 16 if they stay on at their own
/// limit, and the eye lamp's two sealed current limits may differ by 2% (COMPUTED; the light meter's certificate redoes it, XY-009).
TEST(Lamp, the_sum_with_the_behavior_lamps_steady_is_under_90) {
  EXPECT_LT(*std::max_element(kLampLevels.begin(), kLampLevels.end()) * 1.02 + 16, 90);
  EXPECT_LT(kHighestLampLevel * 1.02 + 16, 90);
}

TEST(Lamp, a_level_off_the_list_does_not_exist) {
  CountingLamp lamp;
  int taken = 0;
  for (std::int64_t level = -1'000; level <= 100'000; ++level) {
    const bool listed = std::find(kLampLevels.begin(), kLampLevels.end(), level) != kLampLevels.end();
    ASSERT_EQ(LampLevel::of(level).has_value(), listed) << level;
    const std::string why = set_lamp(lamp, level, false);
    ASSERT_EQ(why.empty(), listed) << level;
    taken += listed;
    ASSERT_EQ(lamp.asked, taken) << level;
    if (listed) {
      ASSERT_EQ(lamp.level(), level) << "as it was asked, not rounded";
    }
  }
  // Numbers that a narrower kind of number would turn into one from the list.
  for (const std::int64_t level : {(std::int64_t{1} << 32) + 40, (std::int64_t{1} << 8) + 40, (std::int64_t{1} << 16) + 40, -(std::int64_t{1} << 32) + 40,
                                   std::numeric_limits<std::int64_t>::max(), std::numeric_limits<std::int64_t>::min()}) {
    EXPECT_FALSE(LampLevel::of(level)) << level;
    EXPECT_NE(set_lamp(lamp, level, false), "");
  }
  EXPECT_EQ(lamp.asked, taken);
  EXPECT_NE(set_lamp(lamp, 71, false).find(": 0, 2, 3, 4, 6, 8, 10, 12, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70"), std::string::npos) << "says which there are";
}

TEST(Lamp, stays_as_it_is_while_a_session_is_recorded) {
  CountingLamp lamp;
  ASSERT_EQ(set_lamp(lamp, 40, false), "");
  EXPECT_NE(set_lamp(lamp, 20, true), "");
  EXPECT_EQ(lamp.level(), 40);
  EXPECT_EQ(lamp.asked, 1);
}

struct RefusingLamp final : Lamp {
  std::string ask(LampLevel) override { return "its driver does not answer"; }
};

/// Nobody knows then what it gives: that is said, whatever level it had.
TEST(Lamp, one_that_refuses_after_a_restart_is_said_to_be_at_no_known_level) {
  for (const std::optional<std::int64_t> was : {std::optional<std::int64_t>(40), std::optional<std::int64_t>(80), std::optional<std::int64_t>()}) {
    RefusingLamp lamp;
    const std::string said = lamp_after_restart(lamp, was);
    EXPECT_NE(said.find("its driver does not answer"), std::string::npos) << said;
    EXPECT_NE(said.find("its level is not known"), std::string::npos) << said;
    EXPECT_EQ(said.find("the lamp is off"), std::string::npos) << "nobody knows that: " << said;
    EXPECT_FALSE(lamp.level());
  }
}

TEST(Lamp, one_that_is_not_there_takes_no_level) {
  NoLamp none;
  EXPECT_EQ(set_lamp(none, 0, false), "no lamp");
  EXPECT_EQ(set_lamp(none, 40, false), "no lamp");
  EXPECT_FALSE(none.level());
}

struct CountingMotors final : Motors {
  int moved = 0;
  std::string move(const Move&) override {
    ++moved;
    return {};
  }
};

TEST(Motors, move_for_a_person_at_the_rig_and_never_in_a_session) {
  CountingMotors motors;
  const Move some{Slide::sideways, 200};
  EXPECT_NE(ask_to_move(motors, some, true, true), "");
  EXPECT_NE(ask_to_move(motors, some, false, false), "");
  EXPECT_NE(ask_to_move(motors, {Slide::sideways, 0}, false, true), "");
  EXPECT_NE(ask_to_move(motors, {Slide::sideways, kFarthestMoveUm + 1}, false, true), "");
  EXPECT_NE(ask_to_move(motors, {Slide::sideways, std::numeric_limits<std::int32_t>::min()}, false, true), "");
  EXPECT_EQ(motors.moved, 0);
  EXPECT_EQ(ask_to_move(motors, {Slide::focus_left, -kFarthestMoveUm}, false, true), "");
  EXPECT_EQ(motors.moved, 1);
  NoMotors none;
  EXPECT_EQ(ask_to_move(none, some, false, true), "no motors");
  EXPECT_NE(ask_to_move(none, some, false, false), "no motors") << "the person first";
}

}  // namespace
}  // namespace xgaze
