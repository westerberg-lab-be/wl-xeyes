#include "xgaze/lamp.hpp"

namespace xgaze {

std::string SimLamp::ask(LampLevel level) {
  level_ = level.w_per_m2();
  return {};
}

std::string set_lamp(Lamp& lamp, std::int64_t w_per_m2, bool recording) {
  const auto level = LampLevel::of(w_per_m2);
  if (!level) {
    std::string list;
    for (const int one : kLampLevels) list += (list.empty() ? "" : ", ") + std::to_string(one);
    return std::to_string(w_per_m2) + " W/m2 is not one of the lamp's levels: " + list;
  }
  if (recording) return "the lamp's level is set between sessions, and a session is being recorded";
  return lamp.ask(*level);
}

std::string lamp_after_restart(Lamp& lamp, std::optional<std::int64_t> was) {
  const bool listed = was && LampLevel::of(*was);
  if (const std::string why = set_lamp(lamp, listed ? *was : 0, false); !why.empty())
    return "the lamp did not take its level again: " + why + ". It may still be on: its level is not known";
  if (!was) return "the lamp is off: no level is known from before the restart";
  if (!listed) return "the lamp is off: its level from before the restart, " + std::to_string(*was) + " W/m2, is not one of its levels";
  return {};
}

}  // namespace xgaze
