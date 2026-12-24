#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace xgaze {

inline constexpr int kWide = 400, kHigh = 340;
inline constexpr float kUm = 30;
using Picture = std::vector<std::uint8_t>;

/// A plain eye: a dark disc on gray with a full P1 and a dim P4, where the default model expects them. `p1`: how bright P1 is, in
/// gray levels at its middle before they are cut at 255; P1's own brightness, as the finder measures it, goes with it.
inline Picture eye(double middle_x = 200, double middle_y = 170, double p1 = 7000) {
  // The same noise on every picture, drawn once: with g++'s sanitizers the drawing took longer than what it was drawn for.
  static const std::vector<double> noise = [] {
    std::mt19937 random(1);
    std::normal_distribution<double> one(0, 2);
    std::vector<double> all(kWide * kHigh);
    for (double& value : all) value = one(random);
    return all;
  }();
  Picture out(kWide * kHigh);
  const auto bell = [](double dx, double dy, double sigma) { return std::exp(-(dx * dx + dy * dy) / (2 * sigma * sigma)); };
  for (int y = 0; y < kHigh; ++y) {
    for (int x = 0; x < kWide; ++x) {
      const double dx = x - middle_x, dy = y - middle_y;
      double level = std::hypot(dx, dy) < 70 ? 40 : 90;
      level += p1 * bell(dx + 5.4, dy - 27.5, 1.33) + 90 * bell(dx - 18.9, dy + 13.5, 1.07);
      const std::size_t at = static_cast<std::size_t>(y) * kWide + x;
      out[at] = static_cast<std::uint8_t>(std::clamp(std::round(level + noise[at]), 0.0, 255.0));
    }
  }
  return out;
}

/// The same eye without its P4, and with a second spot just like P1 1.8 mm above it: nothing in the picture says which is P1.
inline Picture two_alike() {
  Picture two = eye();
  for (int y = 140; y < 175; ++y) std::fill_n(two.begin() + y * kWide + 205, 30, std::uint8_t{40});
  for (int y = 185; y < 211; ++y) std::copy_n(two.begin() + y * kWide + 182, 26, two.begin() + (y - 60) * kWide + 182);
  return two;
}

}  // namespace xgaze
