#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "xeyes/camera.hpp"
#include "xeyes/finder.hpp"
#include "xeyes/validity.hpp"

/// From a few seconds of one eye's images: the settings that would find it better, each with its reason in words.
/// **It only says.** Taking a suggestion up is a person's act, or the automatic switch's (`control.hpp`). Ours (the
/// design's §4.5). It takes its time and memory: never on the path's threads.
namespace xeyes {

/// What the images show, in the middle one of those where it was found. NaN where nothing was.
struct EyeNumbers {
  std::size_t images = 0;
  std::size_t open = 0;       ///< with the pupil in view and no blink
  double good_percent = kNotFound;  ///< of the open ones: both signals good, with the settings in use
  double noise_dn = kNotFound;      ///< of one pixel in the dark pupil
  double p1_dn = kNotFound;         ///< P1's brightest above its background; a full pixel hides how bright it is
  double p4_dn = kNotFound;
  double p4_snr = kNotFound;        ///< P4's brightness over the noise
  double p4_dimmest_snr = kNotFound;  ///< what 19 of 20 images reach
  double p4_width_um = kNotFound;   ///< SD: the smaller, the sharper the image
  double pupil_mm = kNotFound, pupil_least_mm = kNotFound, pupil_most_mm = kNotFound;
};

struct SuggestedSetting {
  std::string name;
  std::vector<double> was, is;
  std::string why;
};

struct Suggestion {
  std::vector<SuggestedSetting> settings;  ///< none: nothing better was found, and `why` says so
  std::string why;                         ///< in words, always
  double good_percent = kNotFound;         ///< of the open images, with these
  EyeNumbers now;                          ///< with the settings in use
};

/// `images` are one eye's, in order, `per_second` of them. Eight seconds' worth is plenty; with fewer than 20 that show
/// an eye it says that they are too few.
Suggestion suggest(std::span<const std::vector<std::uint8_t>> images, const CameraFacts& camera, double per_second,
                   const Settings& find, const Limits& judge);

}  // namespace xeyes
