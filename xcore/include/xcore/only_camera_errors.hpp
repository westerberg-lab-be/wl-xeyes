#pragma once

#include <exception>
#include <string>

#include "xcore/camera.hpp"

namespace xcore {

/// What was thrown, in words. In a `catch (...)` only.
inline std::string words_of_what_was_thrown() {
  try {
    throw;
  } catch (const std::exception& e) {
    return e.what();
  } catch (...) {
    return "it threw something that is no error, and says nothing";
  }
}

/// Does it, and lets nothing but a `CameraError` out: whoever has two cameras must be able to go on with the other one, whatever a maker's
/// library throws. Its own `CameraError` passes as it is; anything else becomes one, after `who`.
template <class Do>
decltype(auto) only_camera_errors(const std::string& who, Do&& it) {
  try {
    return it();
  } catch (const CameraError&) {
    throw;
  } catch (...) {
    throw CameraError(who + ": " + words_of_what_was_thrown());
  }
}

}  // namespace xcore
