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

/// W/m² at the eye. **The highest working level is 0.88 of the limit for people**, 100 W/m² for 1000 s or longer.
inline constexpr int kHighestLampLevel = 88;
/// Every level there is. Nothing reads it from a file, and nothing changes it while the program runs. What each really
/// gives is for the light meter to say, before any animal.
inline constexpr std::array kLampLevels{0, 10, 20, 30, 40, 50, 60, 70, 80, 88};
static_assert(std::all_of(kLampLevels.begin(), kLampLevels.end(),
                          [](int level) { return level >= 0 && level <= kHighestLampLevel; }));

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
/// the last command had set, or 0 if that is not known (`Control`, `take_up_lamp`). Nothing else in this program calls it, and
/// nothing ever asks for more than a person did.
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

}  // namespace xgaze
