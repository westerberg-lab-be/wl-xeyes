#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>

/// **The lamp points into an animal's eyes. This file and `src/lamp.cpp` are all there is that asks it for a level**
/// (the design, §3.2 and §3.3; welfare item 2). The cap itself is in the lamp's sealed current limits, which no program
/// passes; what is here keeps a program from even asking for more.
namespace xgaze {

/// W/m² at the eye. **The highest working level is 70** (the PI, 2026-12-24). The limit for people is 100 W/m² for 1000 s or longer, and
/// the lab plans with about 90, for all lamps together. The behavior cameras' lamps take up to 16 of it, if they stay on; and the eye lamp's
/// two sealed current limits may differ by 2%, so that 70 may be 71.4: 87.4 in all (COMPUTED; the light meter's certificate redoes it).
inline constexpr int kHighestLampLevel = 70;
/// Every level there is, close together at the bottom, where the first pictures may need them. Nothing reads it from a file, and nothing
/// changes it while the program runs. What each really gives is for the light meter to say, before any animal.
inline constexpr std::array kLampLevels{0, 2, 3, 4, 6, 8, 10, 12, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70};
/// What a console offers first at setup: the least light above none. **It is only offered: nothing lights by itself, and nothing here asks the
/// lamp for it.** A person does, or the lamp stays dark. That holds until Task 15 of the eye box's plan (its Call 40), where opening a
/// head-fixed session, a person's act, uses it when no level is known.
inline constexpr int kFirstLampLevel = 2;
static_assert(std::all_of(kLampLevels.begin(), kLampLevels.end(),
                          [](int level) { return level >= 0 && level <= kHighestLampLevel; }));
static_assert(std::find(kLampLevels.begin(), kLampLevels.end(), kFirstLampLevel) != kLampLevels.end());

/// A level from the list. No other can be made.
class LampLevel {
 public:
  /// Nothing for a number that is not on the list. Nothing is rounded.
  static std::optional<LampLevel> of(std::int64_t w_per_m2) noexcept {
    const auto* const at = std::find(kLampLevels.begin(), kLampLevels.end(), w_per_m2);
    return at == kLampLevels.end() ? std::nullopt : std::optional(LampLevel(*at));
  }
  int w_per_m2() const noexcept { return w_per_m2_; }

 private:
  explicit LampLevel(int w_per_m2) noexcept : w_per_m2_(w_per_m2) {}
  int w_per_m2_;
};

/// Whatever sets the lamp's level. **Only a person's word reaches `ask`:** a command's; and after a restart, once, the level that
/// the last command had set, or 0 if that is not known or not on the list any more (`lamp_after_restart`). Nothing else in this
/// program calls it, and nothing ever asks for more than a person did.
class Lamp {
 public:
  virtual ~Lamp() = default;
  /// Empty if the lamp took it, or why it did not.
  virtual std::string ask(LampLevel level) = 0;
  /// Why there is no lamp to ask; empty if there is one.
  virtual std::string absent() const { return {}; }
  /// What it was last asked for and took, W/m². Nothing before.
  std::optional<int> level() const noexcept { return level_; }

 protected:
  std::optional<int> level_;
};

/// No lamp is built yet: every level is refused.
class NoLamp final : public Lamp {
 public:
  std::string ask(LampLevel) override { return absent(); }
  std::string absent() const override { return "no lamp"; }
};

/// Takes every level and lights nothing: for tests, and for trying the console.
class SimLamp final : public Lamp {
 public:
  std::string ask(LampLevel level) override;
};

/// What a person's request for a level comes to: empty if the lamp took it, or why not. **Only between sessions:** the
/// level is set at setup and stays.
std::string set_lamp(Lamp& lamp, std::int64_t w_per_m2, bool recording);

/// After a restart: asks the lamp once, for the level that it had (`was`, nothing if that is not known). **A level that is not known, or that
/// the list does not have any more, becomes 0, never the nearest one.** What a person has to be told, or empty if it is as it was.
std::string lamp_after_restart(Lamp& lamp, std::optional<std::int64_t> was);

}  // namespace xgaze
