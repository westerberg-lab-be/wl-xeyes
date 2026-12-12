#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace xeyes {

inline constexpr int kWide = 400, kHigh = 340;
inline constexpr float kUm = 30;
using Picture = std::vector<std::uint8_t>;

/// A plain eye: a dark disc on gray with a full P1 and a dim P4, where the default model expects them.
inline Picture eye(double middle_x = 200, double middle_y = 170) {
  Picture out(kWide * kHigh);
  std::mt19937 random(1);
  std::normal_distribution<double> noise(0, 2);
  const auto bell = [](double dx, double dy, double sigma) { return std::exp(-(dx * dx + dy * dy) / (2 * sigma * sigma)); };
  for (int y = 0; y < kHigh; ++y) {
    for (int x = 0; x < kWide; ++x) {
      const double dx = x - middle_x, dy = y - middle_y;
      double level = std::hypot(dx, dy) < 70 ? 40 : 90;
      level += 7000 * bell(dx + 5.4, dy - 27.5, 1.33) + 90 * bell(dx - 18.9, dy + 13.5, 1.07);
      out[static_cast<std::size_t>(y) * kWide + x] = static_cast<std::uint8_t>(std::clamp(std::round(level + noise(random)), 0.0, 255.0));
    }
  }
  return out;
}

}  // namespace xeyes
