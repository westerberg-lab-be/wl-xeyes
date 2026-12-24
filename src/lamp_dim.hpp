#pragma once

#include <algorithm>
#include <cmath>
#include <string>

#include "setting_facts.hpp"

/// **Welfare item 2, the lamp's warning only** (XY-072): when `lamp_dim` begins and when it ends. The PI, 2026-12-16, asked whether the
/// "lamp looks dim" warning should get a small dead band so that it stops going on and off while the reading hovers at the line: "Yes,
/// small dead band." **Nothing here reads, sets or limits the lamp**: its levels and its cap are `xgaze/lamp.hpp`'s, and stay as they
/// were. This says only when a person is told that P1 looks dim, and so when the files get `lamp_dim` and its `fault_over`.
namespace xgaze {

/// What the console may set it to (`warn`, `docs/contracts/control.md`), in the words `kSettingFacts` uses for the finder's settings.
/// Its default, and why, is `Setup::lamp_dim_band`'s.
inline constexpr SettingFact kLampDimBandFact{
    "lamp_dim_band", "Lamp warning: dead band", "", 0, 0.2, 0.01, false,
    "Once the lamp is said to be dim, it is said until P1 is back above the threshold by this much, so that a reading at the threshold does not turn the warning on and off."};

/// Whether `lamp_dim` is said now, for one eye. `part`: how bright P1 is, as a part of what it was at this level of the lamp; `dim`: the
/// threshold, `lamp_dim_part`; `said`: whether it was said at the last judgement. **It begins below `dim`, as it does without a band, and
/// ends only at `dim + band` or above.** A band of 0 is the rule without one, exactly. A part that is not known (NaN) is never dim here:
/// neither eye showing P1 at all is a warning of its own.
constexpr bool lamp_looks_dim(double part, double dim, double band, bool said) noexcept { return part < dim + (said ? band : 0.0); }

/// Inside the console's limits, which hold for the settings' file too.
constexpr bool lamp_dim_band_allowed(double band) noexcept { return band >= kLampDimBandFact.low && band <= kLampDimBandFact.high; }

/// The widest band that still lets the warning end with P1 as bright as usual with this threshold: 1 - `dim`, and never below 0.
inline double lamp_dim_band_most(double dim) {
  double out = std::max(0.0, 1 - dim);
  while (out > 0 && dim + out > 1) out = std::nextafter(out, 0.0);  // so that the sum is never more than 1 by a rounding
  return out;
}

/// Why a threshold and a band cannot be used together, or nothing. The console and a restart's take-up ask; the settings' file narrows
/// such a band to `lamp_dim_band_most` and says so.
inline std::string lamp_dim_band_refused(double band, double dim) {
  if (!(band >= 0)) return "lamp_dim_band is less than 0";
  if (dim + band > 1) return "lamp_dim_part and lamp_dim_band come to more than all of it: the lamp's warning could not end with P1 as bright as usual";
  return {};
}

}  // namespace xgaze
