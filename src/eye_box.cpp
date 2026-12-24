#include "xgaze/eye_box.hpp"

#include <algorithm>
#include <cmath>

#include "xgaze/version.hpp"

namespace xgaze {

SimEyeBox::SimEyeBox(std::int64_t apart_ns) noexcept
    : apart_(static_cast<std::int16_t>(std::clamp<std::int64_t>(apart_ns >= 0 ? (apart_ns + 50) / 100 : -((-apart_ns + 50) / 100),
                                                                  kApartUnknown + 1, std::numeric_limits<std::int16_t>::max()))) {}

BoxReport SimEyeBox::report() const {
  return {.read = "from the simulation's model", .maker = "wl-xeyes", .model = "simulated", .serial = "none: simulated",
          .firmware = std::string(version())};
}

BoxPulse SimEyeBox::at(std::uint64_t pulse) noexcept {
  ++counts_.pulses, ++counts_.exposures[0], ++counts_.exposures[1];
  return {.pulse = static_cast<std::uint32_t>(pulse % kBoxPulseUnknown), .apart_100ns = apart_};  // the one number it never says
}

}  // namespace xgaze
