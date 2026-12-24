#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>

/// Pupil, P1 and P4 in one picture. `wl_xeyes/finder.py` is the same in Python, slow and plain, and is
/// the judge: a fix made in one is made in the other, in the same commit. It also says what each setting
/// and each number means. Written from papers and ours (`CLEANROOM.md`, "Each choice of method").
namespace xeyes {

inline constexpr double kNotFound = std::numeric_limits<double>::quiet_NaN();

/// Distances in mm at the eye. Starting values, set on simulated eyes; re-set on the bench (XY-008).
struct Settings {
  int shrink = 4;
  double p4_search_mm = 0.30;
  double p4_patch_mm = 0.21;
  double p1_reach_mm = 3.0;
  std::array<double, 6> p4_model{0.467, -0.618, 0.0, 0.105, 0.0, -0.618};
  int fit_steps = 6;
  int pupil_rays = 64;
  double p1_patch_mm = 0.39;
  int full_dn = 250;
  std::array<double, 2> p1_full_mm{0.09, 0.45};
  double spot_sigma_mm = 0.035;
  std::array<double, 2> pupil_mm{1.5, 9.0};
  double edge_miss_mm = 0.035;
  double edge_part = 0.30;
};

/// What one picture shows. Anything not found is NaN.
struct Found {
  std::array<double, 2> pupil{kNotFound, kNotFound};
  std::array<double, 2> axes_px{kNotFound, kNotFound};  ///< full widths, long and short
  double angle_rad = kNotFound;
  int rays_used = 0;
  std::array<double, 2> p1{kNotFound, kNotFound};
  double p1_height = kNotFound;
  double p1_sigma_px = kNotFound;
  double p1_misfit = kNotFound;
  std::array<double, 2> p4{kNotFound, kNotFound};
  double p4_height = kNotFound;
  double p4_sigma_px = kNotFound;
  double p4_misfit = kNotFound;
  double noise_dn = kNotFound;
  double lid_upper_mm = kNotFound;
  double lid_lower_mm = kNotFound;
  /// How long each reflection's streak is, from end to end, where the eye moved during the exposure; 0 at rest. For `Judge`
  /// only: the files have no column for it. A width above is the streak's too.
  double p1_smear_px = 0;
  double p4_smear_px = 0;
  /// How far from round P4 is: its spread one way less that the other way, as a length; 0 for a streak, whose line has it.
  double p4_stretch_px = 0;
  /// P1 had too few full pixels to be told by them, and was told by its P4, or by where it last was. For the console.
  bool p1_dim = false;
  /// Two or more spots could each be P1, nothing said which, and so there is none. For the console.
  bool p1_two = false;
  /// There is no P1, and a spot without full pixels, with a P4 of its own, would have been it but for its brightness: less than half of what P1's
  /// was when last believed (`p1_was`). It stays so until P1 is brighter or the tracker is started again (XY-124). For the console.
  bool p1_too_dim = false;
  /// How bright P1 was, `p1_height`, when it was last believed before this picture, however long ago. A spot without full pixels is held to it.
  double p1_was = kNotFound;
  double p4_was = kNotFound;  ///< and P4, in the last such picture that had one to tell by
};

/// `Settings::p4_model` for one animal; nothing if the pictures are too few or the eye looked to too few
/// places.
std::optional<std::array<double, 6>> learn_p4_model(std::span<const Found> found, double um_per_px);

/// One eye's finder, for one size of picture. The constructor takes all the memory it will need, and
/// throws `std::invalid_argument` for settings it cannot use.
class Finder {
 public:
  Finder(const Settings& settings, int width, int height, float um_per_px);
  ~Finder();
  Finder(Finder&&) noexcept;
  Finder& operator=(Finder&&) noexcept;

  /// One picture, row by row. Nothing is found in a picture of another size. What it finds helps it to
  /// choose in the next picture. `held` is `Judge::p1_held`: the last picture's P1 was believed, and is of the image just before this one.
  /// Only then does its place say which of two spots is P1; left out, two that P4 does not tell apart are always refused. `noise_dn`, where
  /// given, is the noise the reflections are judged by, for a picture drawn around kept pixels (`record_again`).
  Found find(std::span<const std::uint8_t> image, bool held = false, double noise_dn = kNotFound) noexcept;

  /// Goes on where another finder of this eye stops: its last picture helps to choose in the next. In Python that is
  /// `find`'s `previous`.
  void follow(const Finder& other) noexcept;

 private:
  struct Work;
  std::unique_ptr<Work> work_;
};

}  // namespace xeyes
