#include "xcore/backends.hpp"

#include <stdexcept>

#include "xcore/only_camera_errors.hpp"

namespace xcore {

std::unique_ptr<Camera> BackEnd::camera(const BackEndAsked<kBackEndInterface>& asked) const {
  const std::string who = std::string(name) + ":" + asked.serial;
  std::unique_ptr<Camera> made = only_camera_errors(who, [&] { return make(asked); });
  if (!made) throw CameraError(who + ": its back end gave no camera, and no reason");
  return made;
}

const BackEnd& back_end_named(std::string_view name, std::span<const BackEnd> among) {
  std::string there;
  for (const BackEnd& one : among) {
    if (one.name == name) return one;
    there += (there.empty() ? "" : ", ") + std::string(one.name);
  }
  throw std::invalid_argument(std::string(name) + ": not in this build. Always there: sim, file, push. Camera back ends built in: " + (there.empty() ? "none" : there));
}

}  // namespace xcore
