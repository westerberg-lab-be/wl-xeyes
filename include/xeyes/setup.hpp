#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "xeyes/camera.hpp"
#include "xeyes/finder.hpp"
#include "xeyes/validity.hpp"

namespace xeyes {

/// What `xeyes-track --settings FILE` reads: TOML, with a table for each eye and what both share above them.
///
///     setup = 2                  # the arrangement of cameras and lamp; left out, not stated
///     number = 14                # of these settings; left out, not stated
///     camera = "example.toml"    # the camera's numbers, beside this file. No default
///     p4_edge_mm = 0.15          # any field of `Settings` and `Limits`, under its own name
///     [left]
///     p4_model = [0.467, -0.618, 0.0, 0.105, 0.0, -0.618]   # an eye's own word goes before the shared one
struct Setup {
  struct OneEye {
    CameraFacts camera;
    Settings find;
    Limits judge;
  };
  std::uint16_t setup = 0;
  std::uint32_t number = 0;
  std::array<OneEye, 2> eyes;  ///< left, right
};

/// Throws `CameraError`, naming the file and the value, for one that is missing, unknown, mistyped or not a
/// setting's own kind. Whether the finder can use a number is for the finder to say.
Setup load_setup(const std::string& path);

}  // namespace xeyes
