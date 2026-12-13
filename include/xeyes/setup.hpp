#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "xeyes/camera.hpp"
#include "xeyes/finder.hpp"
#include "xeyes/space.hpp"
#include "xeyes/validity.hpp"

namespace xeyes {

/// What `xeyes-track --settings FILE` reads: TOML, with a table for each eye and what both share above them.
///
///     setup = 2                  # the arrangement of cameras and lamp; left out, not stated
///     number = 14                # of these settings; left out, not stated
///     camera = "example.toml"    # the camera's numbers, beside this file. No default
///     barcode_bit = 0            # how the cameras read the barcode line; left out, the files say "not known"
///     barcode_inverted = false
///     barcode_read_at_ns = 0     # when in the exposure, from its start, and how far that may be off: both, or neither
///     barcode_read_at_error_ns = 1000
///     space_warn_hours = 1       # when to say that the drive fills, and what to give up then: `SpaceLimits`, and so the others
///     lab_clock_every_s = 60     # how often the recording says how this PC's calendar clock stands
///     lamp_dim_part = 0.7        # with P1 less bright than this part of what it was, the lamp is taken to be dim, and that is said
///     p4_edge_mm = 0.15          # any field of `Settings` and `Limits`, under its own name
///     [left]
///     p4_model = [0.467, -0.618, 0.0, 0.105, 0.0, -0.618]   # an eye's own word goes before the shared one
struct Setup {
  struct OneEye {
    CameraFacts camera;
    Settings find;
    Limits judge;
  };
  /// How the cameras read the sync box's line, for whoever reads the files. Nothing here uses it.
  struct BarcodeLine {
    std::optional<std::int64_t> line_bit;  ///< which of the camera's input bits it is
    std::optional<bool> inverted;          ///< whether that bit is 1 while the line is low
    struct At {
      std::int64_t ns = 0, error_ns = 0;
    };
    std::optional<At> read_at;             ///< when it is read, from the start of the exposure
  };
  std::uint16_t setup = 0;
  std::uint32_t number = 0;
  BarcodeLine barcode;
  SpaceLimits space;
  double lab_clock_every_s = 60;
  double lamp_dim_part = 0.7;
  std::array<OneEye, 2> eyes;  ///< left, right
};

/// Throws `CameraError`, naming the file and the value, for one that is missing, unknown, mistyped or not a
/// setting's own kind. Whether the finder can use a number is for the finder to say.
Setup load_setup(const std::string& path);

}  // namespace xeyes
