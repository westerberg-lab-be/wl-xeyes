#include "xeyes/lamp.hpp"

namespace xeyes {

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

}  // namespace xeyes
