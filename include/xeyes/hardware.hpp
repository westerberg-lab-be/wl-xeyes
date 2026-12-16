#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "xeyes/camera.hpp"
#include "xeyes/eye_box.hpp"
#include "xeyes/setup.hpp"

/// **The hardware around the measurement, as it says itself**, for the files: which cameras, set how, how warm, triggered by an eye
/// box that counted what. It exists only while the session runs, so what is not written then is lost for good
/// (the completeness review of 2026-12-13, G1, G3 and G5).
namespace xeyes {

/// How warm this PC is, and how fast its cores run: a PC that slows when hot makes late images. Nothing where the system does not say.
struct PcHeat {
  std::optional<double> cpu_c;                ///< the warmest sensor the system calls the processor's
  std::optional<double> mhz_least, mhz_most;  ///< of its cores now
};
/// On Linux from `/sys` (the thermal zones, the hwmon drivers k10temp and coretemp, and cpufreq, read from `sys`); elsewhere nothing.
PcHeat pc_heat(const std::string& sys = "/sys");

/// What a recording is told of the rig. Each part may be left out: the files then say that nothing is known.
struct Hardware {
  /// What each camera said of itself once open: left, right.
  std::array<CameraReport, 2> cameras{CameraReport{.read = "not told"}, CameraReport{.read = "not told"}};
  /// Each camera's temperatures, from the recorder's own thread, once a minute. None: not asked.
  std::function<std::optional<CameraHeat>(Eye)> heat = nullptr;
  /// This PC's. None: `pc_heat`.
  std::function<PcHeat()> pc = nullptr;
  /// The eye box. None: not known, as `NoEyeBox`. It must outlive the recorder, which alone calls it.
  EyeBox* box = nullptr;
  /// The slides moved since the recording before, for its first lines; a moved slide has no position anybody can read (XY-004).
  struct Moved {
    std::string slide;
    std::int64_t um = 0;
    std::string who;
    std::int64_t lab_ns = 0;
  };
  std::vector<Moved> moved = {};
};

/// **The id of the optical setup**: the same number while the setup, each eye's optics and the lamp stay as the settings' file
/// says, another when anything there changes. wl-xcon keeps its calibration maps under it. 0 is "not stated": unless the file
/// states both eyes' `optics` and the `lamp`, nobody could tell a change. The CRC-32 of the canonical JSON in
/// `docs/contracts/xeyes-files.md`, and never 0.
std::uint32_t optical_setup(const Setup& setup);
/// That canonical JSON: `setup`, `left`, `right` and `lamp`, keys sorted, no spaces.
std::string optical_setup_text(const Setup& setup);

}  // namespace xeyes
