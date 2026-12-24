#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>

/// What the console says of one eye's images before anything is lost by it. **A warning in words and nothing more**: no mark, no
/// sample and no lamp changes by it, and no event is written, since the files' version 1 has none for it. Which of them a recording can be
/// asked for afterwards is in `docs/contracts/faults.md`.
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

/// Two or more spots alike, and nothing to say which is P1 (`Found::p1_two`), in any image at all. There is no signal then, and no guess between them
/// (the PI, 2026-12-23), so this says what a person can do.
inline std::optional<std::string> two_words(double images, double two) {
  if (!(images > 0) || !(two > 0)) return std::nullopt;
  return "bright reflection has another beside it that looks the same, and nothing says which is the lamp's, in " + (two < 0.01 * images ? "less than 1%" : percent_of(two / images)) +
         " of its images. Those images give no signal. Take the other away: dry a tear, move whatever "
         "else shines on the eye, clean the optics, or turn the head or the lamp a little";
}

/// No P1, and a spot that would be it but for its brightness (`Found::p1_too_dim`), in at least this part of the images. It lasts until P1 is
/// brighter or the tracker is started again (XY-124). **Started again with the true P1 hidden, the tracker would take the other spot**, so
/// a person looks at the picture first.
inline std::optional<std::string> too_dim_words(double images, double too_dim) {
  if (!(images > 0) || too_dim < kDimPart * images) return std::nullopt;
  return "bright reflection is not taken in " + percent_of(too_dim / images) +
         " of its images: the one in view is less than half as bright as the one last followed. Those images give no signal, and that does not end by "
         "itself. Look at the picture. If a lash, a lid or anything else hides the lamp's reflection, clear that, and do not restart. If you are not sure "
         "which it is, do not restart. If the one in view is "
         "the lamp's and is only dim, look at the lamp and the eye's surface; if it stays dim, press restart, between two trials: the tracker then "
         "forgets how bright it was";
}

/// How wide an eye's spots are and where the eye is in the image, mm at the eye, on average over some seconds; NaN where too few images tell.
struct Watched {
  double p1_wide = std::numeric_limits<double>::quiet_NaN(), p4_wide = p1_wide, x = p1_wide, y = p1_wide;
  bool whole() const { return std::isfinite(p1_wide) && std::isfinite(p4_wide) && std::isfinite(x) && std::isfinite(y); }
};

inline std::string mm_of(double mm, int places) {
  char out[24];
  std::snprintf(out, sizeof out, "%.*f mm", places, mm);
  return out;
}

/// The image softens (weakness A4): P1 or P4 has gone half of the way from the width it had to the one at which it is lost.
inline constexpr double kSoftPart = 0.5;
inline std::optional<std::string> soft_words(const Watched& usual, const Watched& now, double p1_widest, double p4_widest) {
  std::string out;
  const auto look = [&out](const char* name, double was, double is, double widest) {
    if (!(is - was >= kSoftPart * (widest - was)) || !(is > was)) return;  // false beside a NaN
    out += (out.empty() ? "" : ", and ") + std::string(name) + " is " + mm_of(is, 3) + " wide and was " + mm_of(was, 3) + " (it is lost at " + mm_of(widest, 3) + ")";
  };
  look("the bright reflection", usual.p1_wide, now.p1_wide, p1_widest);
  look("the fine one", usual.p4_wide, now.p4_wide, p4_widest);
  if (out.empty()) return std::nullopt;
  return "image is getting softer: " + out + ". Look at the focus, and at how far the head is from the camera";
}

/// The eye has moved in the image while gaze is taken out of it (weakness A5): the head slipped, or the camera moved.
inline constexpr double kSlidMm = 0.5;
inline std::optional<std::string> slid_words(const Watched& usual, const Watched& now, double wide_mm, double high_mm) {
  const double right = now.x - usual.x, down = now.y - usual.y, far = std::hypot(right, down);
  if (!(far >= kSlidMm)) return std::nullopt;
  const double edge = std::min({now.x, wide_mm - now.x, now.y, high_mm - now.y});
  return "place in the image has moved by " + mm_of(far, 1) + " (" + mm_of(std::abs(right), 1) + (right < 0 ? " left, " : " right, ") +
         mm_of(std::abs(down), 1) + (down < 0 ? " up" : " down") + "), and is " + mm_of(edge, 1) +
         " from the image's edge. Where the eye looks is taken out of this: the head has slipped, or the camera has moved. Look at the head and the camera, "
         "and check the calibration";
}

}  // namespace xeyes
