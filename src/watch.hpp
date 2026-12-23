#pragma once

#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

/// What the console says of one eye's images before anything is lost by it. **A warning in words and nothing more**: no mark, no
/// sample and no lamp changes by it, and no event is written, since the files' version 1 has none for it; what each is judged from is in
/// every row (`docs/contracts/faults.md`).
namespace xeyes {

/// A part of the images, as a person reads it.
inline std::string percent_of(double part) {
  char out[16];
  std::snprintf(out, sizeof out, "%.0f%%", std::floor(100 * part + 0.5));
  return out;
}

/// P1 without its full pixels (`Found::p1_dim`) in at least this part of the images that show it.
inline constexpr double kDimPart = 0.1;
inline std::optional<std::string> dim_words(double seen, double dim) {
  if (!(seen > 0) || dim < kDimPart * seen) return std::nullopt;
  return "bright reflection no longer fills the camera's range in " + percent_of(dim / seen) +
         " of the images that show it. It is still measured there, but much dimmer and it is lost, and both signals with it. Look at the "
         "lamp, the exposure and the eye's surface";
}

/// Two spots alike, and nothing but a guess to say which is P1 (`Found::p1_guessed`), in any image at all.
inline std::optional<std::string> guessed_words(double images, double guessed) {
  if (!(images > 0) || !(guessed > 0)) return std::nullopt;
  return "bright reflection was chosen by a guess in " + (guessed < 0.01 * images ? "less than 1%" : percent_of(guessed / images)) +
         " of its images: two spots look alike and the fine reflection does not say which it belongs to. The coarse signal may be off by the "
         "distance between them. Look for a second glint, on a tear or in the optics";
}

}  // namespace xeyes
