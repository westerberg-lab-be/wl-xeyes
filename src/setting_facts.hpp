#pragma once

#include <array>
#include <string_view>

/// What the console may set, and in what words it says so. The finder and the judge have limits of their own, which
/// hold for a settings file too; these are narrower: what makes sense at an eye.
namespace xgaze {

struct SettingFact {
  std::string_view name;   ///< as in `setting_names.hpp`
  std::string_view label;  ///< for a lab member who never saw this program
  std::string_view unit;
  double low, high;        ///< of each of its numbers
  double step;             ///< one press of + or -
  bool whole = false;
  std::string_view means;
};

inline constexpr std::array<SettingFact, 29> kSettingFacts{{
    {"pupil_mm", "Pupil size", "mm", 0.5, 12, 0.1, false, "The smallest and the largest pupil to look for, across."},
    {"p4_model", "Place of the fine reflection", "mm", -3, 3, 0.005, false,
     "Where P4, the dim reflection from the back of the lens, lies from the pupil's center, and how it moves with P1. Learned from images."},
    {"p4_search_mm", "Search around it", "mm", 0.1, 1, 0.01, false, "How far from that place P4 is looked for."},
    {"p4_min_snr", "Dimmest fine reflection", "x noise", 5, 40, 0.5, false, "P4 counts as lost when it is dimmer than this many times the noise."},
    {"p4_widest_mm", "Widest fine reflection", "mm", 0.03, 0.15, 0.002, false, "P4 counts as lost when it is blurred wider than this."},
    {"p4_narrowest_mm", "Narrowest fine reflection", "mm", 0.005, 0.03, 0.001, false, "P4 counts as lost when it is narrower than any real one can be: a hot pixel or a speck of noise."},
    {"p4_longest_mm", "Longest fine reflection", "mm", 0.005, 0.1, 0.001, false, "P4 counts as lost when it is longer one way than the other by more than this, beyond what noise does: two peaks. Two alike count as half the distance between them."},
    {"p4_worst_misfit", "Worst fit of the fine reflection", "x noise", 1, 10, 0.1, false, "P4 counts as lost when it looks less like a round spot than this."},
    {"p4_edge_mm", "Distance from the pupil's edge", "mm", 0.02, 0.5, 0.01, false, "P4 counts as lost when it is nearer than this to the pupil's edge, where it is cut."},
    {"p4_from_p1_mm", "Distance from the bright reflection", "mm", 0.2, 1, 0.01, false, "P4 counts as lost when it is nearer than this to P1, whose glare moves it."},
    {"p4_patch_mm", "Fit square, fine reflection", "mm", 0.1, 0.6, 0.03, false, "The width of the square of image that P4 is fitted on."},
    {"p1_patch_mm", "Fit square, bright reflection", "mm", 0.2, 1, 0.03, false, "The width of the square of image that P1, the bright reflection from the cornea, is fitted on."},
    {"p1_reach_mm", "Reach of the bright reflection", "mm", 1, 6, 0.1, false, "The farthest P1 can be from the pupil's center."},
    {"p1_full_mm", "Size of the bright reflection", "mm", 0.03, 1, 0.01, false, "The smallest and the largest patch of full pixels that can be P1."},
    {"p1_widest_mm", "Widest bright reflection", "mm", 0.03, 0.15, 0.002, false, "P1 counts as lost when it is wider than this: a glint on a lid often is."},
    {"p1_worst_misfit", "Worst fit of the bright reflection", "x noise", 1, 50, 0.5, false, "P1 counts as lost when it looks less like a round spot than this."},
    {"full_dn", "Full pixel", "gray level", 100, 255, 1, true, "Pixels at this level or above are full, and left out of P1's fit."},
    {"spot_sigma_mm", "Usual spot width", "mm", 0.01, 0.1, 0.001, false, "The width each fit starts from."},
    {"edge_miss_mm", "Pupil edge, miss allowed", "mm", 0.01, 0.2, 0.005, false, "A point this far off the fitted outline is not on the pupil's edge."},
    {"edge_part", "Pupil edge, part needed", "", 0.1, 0.9, 0.05, false, "The part of the outline that must be seen, or there is no pupil."},
    {"pupil_rays", "Pupil edge, points", "", 16, 256, 8, true, "How many points of the pupil's edge are looked for."},
    {"shrink", "Shrink before looking", "x", 2, 16, 1, true, "The pupil is first looked for in an image shrunk this many times."},
    {"fit_steps", "Fit steps", "", 1, 50, 1, true, "How many steps each fit of a spot takes."},
    {"speed_mm_per_ms", "Fastest believable movement", "mm/ms", 0.02, 1, 0.01, false, "A signal that moved faster than this is not believed."},
    {"lid_drop", "Blink: lid falls by", "", 0.05, 0.95, 0.05, false, "A blink begins when the opening between the lids shrinks by this part of its usual size,"},
    {"lid_drop_ms", "Blink: within", "ms", 1, 200, 1, false, "within this time,"},
    {"covered", "Blink: pupil covered", "", 0.05, 0.95, 0.05, false, "or when the upper lid hides this part of the pupil's edge. The fine signal stays while P1 and P4 are clearly seen."},
    {"blink_ends_ms", "Blink: ends after", "ms", 1, 500, 1, false, "It ends when the lids have been open for this long."},
    {"blink_longest_ms", "Blink: longest", "ms", 100, 10'000, 100, false, "An eye shut for longer than this is lost, not blinking."},
}};

constexpr const SettingFact* fact_of(std::string_view name) noexcept {
  for (const SettingFact& one : kSettingFacts) {
    if (one.name == name) return &one;
  }
  return nullptr;
}

}  // namespace xgaze
