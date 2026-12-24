#pragma once

#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "xeyes/finder.hpp"
#include "xeyes/validity.hpp"

/// The names a settings file uses for what is in `Settings` and `Limits`: the fields' own.
namespace xeyes {

/// One number: reads it when given nothing, and writes it when given one.
using Number = std::function<double(const double*)>;

template <class T>
Number number_in(T& at) {
  return [&at](const double* to) {
    if (to) {
      at = static_cast<T>(*to);
      if (static_cast<double>(at) != *to) throw std::invalid_argument("not a whole number");
    }
    return static_cast<double>(at);
  };
}

/// Every setting by name, as the numbers it holds.
inline std::map<std::string, std::vector<Number>> setting_names(Settings& s, Limits& l) {
  std::map<std::string, std::vector<Number>> out{
      {"shrink", {number_in(s.shrink)}},
      {"p4_search_mm", {number_in(s.p4_search_mm)}},
      {"p4_patch_mm", {number_in(s.p4_patch_mm)}},
      {"p1_reach_mm", {number_in(s.p1_reach_mm)}},
      {"p4_model", {}},
      {"fit_steps", {number_in(s.fit_steps)}},
      {"pupil_rays", {number_in(s.pupil_rays)}},
      {"p1_patch_mm", {number_in(s.p1_patch_mm)}},
      {"full_dn", {number_in(s.full_dn)}},
      {"p1_full_mm", {number_in(s.p1_full_mm[0]), number_in(s.p1_full_mm[1])}},
      {"spot_sigma_mm", {number_in(s.spot_sigma_mm)}},
      {"pupil_mm", {number_in(s.pupil_mm[0]), number_in(s.pupil_mm[1])}},
      {"edge_miss_mm", {number_in(s.edge_miss_mm)}},
      {"edge_part", {number_in(s.edge_part)}},
      {"p4_min_snr", {number_in(l.p4_min_snr)}},
      {"p4_widest_mm", {number_in(l.p4_widest_mm)}},
      {"p4_narrowest_mm", {number_in(l.p4_narrowest_mm)}},
      {"p4_longest_mm", {number_in(l.p4_longest_mm)}},
      {"p4_worst_misfit", {number_in(l.p4_worst_misfit)}},
      {"p4_edge_mm", {number_in(l.p4_edge_mm)}},
      {"p4_from_p1_mm", {number_in(l.p4_from_p1_mm)}},
      {"p1_widest_mm", {number_in(l.p1_widest_mm)}},
      {"p1_worst_misfit", {number_in(l.p1_worst_misfit)}},
      {"speed_mm_per_ms", {number_in(l.speed_mm_per_ms)}},
      {"lid_drop", {number_in(l.lid_drop)}},
      {"lid_drop_ms", {number_in(l.lid_drop_ms)}},
      {"covered", {number_in(l.covered)}},
      {"blink_ends_ms", {number_in(l.blink_ends_ms)}},
      {"blink_longest_ms", {number_in(l.blink_longest_ms)}},
  };
  for (double& one : s.p4_model) out["p4_model"].push_back(number_in(one));
  return out;
}

}  // namespace xeyes
