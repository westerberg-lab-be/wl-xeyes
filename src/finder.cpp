// The steps, their order and their arithmetic are wl_xgaze/finder.py's, where each is explained. Nothing
// here asks for memory after `Work` is built, and every loop ends by a count known beforehand.
#include "xgaze/finder.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace xgaze {
namespace {

constexpr double kPi = std::numbers::pi;
constexpr int kSizes = 4;
constexpr double kInner = 0.30, kOuter = 0.75;
constexpr int kPlacesEvery = 3;
constexpr double kPupilNearMm = 1.0;
constexpr int kDarkPlaces = 6;
constexpr double kContrastNoises = 5.0;
constexpr double kEndsAt = 0.30, kEdgeStep = 0.25, kEdgeAt = 0.55;
constexpr std::array kBesideMm{0.06, 0.12};
constexpr double kBesideRayMm = 0.045;
constexpr std::array kBeyondMm{0.18, 0.33};
constexpr double kOddRayMm = 0.30;
constexpr std::array kLidHidesDeg{0.0, 30.0, 45.0, 60.0, 75.0};
constexpr double kFlattest = 0.45;
constexpr int kRefits = 3;
constexpr double kLidStripMm = 0.30, kLidStretchMm = 0.24, kLidFarMm = 7.0;
constexpr double kP1OffPatchMm = 0.05;
constexpr int kAtOnce = 16;  // rows of the strip, sorted at once
constexpr double kLidStep = 0.35, kLidOnPupilMm = 0.10;
constexpr std::array kIrisMm{0.12, 0.30, 0.15};
constexpr double kLidClearMm = 0.20, kBesideSpotMm = 0.45;
constexpr std::size_t kSpots = 8;
constexpr double kFollowMm = 0.25, kFollowNearer = 0.5;  // of two spots, the one that is where P1 was (wl_xgaze/finder.py)
// A P1 without a full patch (wl_xgaze/finder.py has why).
constexpr std::size_t kDimPixels = 3;
constexpr double kDimNarrowestMm = 0.015, kDimNearMm = 0.12, kDimKeeps = 0.5, kDimAlike = 2.0;
constexpr double kP4SeenNoises = 6.0, kP4TellsNoises = 8.0, kP4TellsMisfit = 3.0, kP4InsideMm = 0.09, kP4ClearOfP1Mm = 0.20, kP4BelowLidMm = 0.10;
constexpr double kLearnSpreadMm = 0.05;
constexpr int kMaxHalf = 40;  // a fitted patch's reach, px
// P1 fitted as a blurred square too, the better fit taken (XY-037; wl_xgaze/finder.py has why).
constexpr int kSquareSteps = 20;
constexpr double kSquareStart = 0.4, kSquareSharpest = 0.1, kSquareSmallest = 0.05;
constexpr double kSquareDamp = 1e-3, kSquareHarder = 10.0, kSquareEasier = 0.3;
constexpr double kSquareSettledPx = 1e-3, kSquareSettledPart = 1e-3;
// P1 and P4 as streaks, where the eye moved during the exposure (wl_xgaze/finder.py has why).
constexpr double kSmearTried = 1.8;
constexpr std::array kSmearAt{-0.906179845938664 / 2, -0.5384693101056831 / 2, 0.0, 0.5384693101056831 / 2, 0.906179845938664 / 2};
constexpr std::array kSmearPart{0.2369268850561891 / 2, 0.4786286704993665 / 2, 0.5688888888888889 / 2, 0.4786286704993665 / 2, 0.2369268850561891 / 2};
constexpr int kSmearSteps = 25, kStreaks = 2;
constexpr double kSmearP1Mm = 0.18, kSmearP4Mm = 0.36, kSmearP4OverP1 = 2.5, kSmearAside = 0.5, kSmearLeastMm = 0.02, kSmearSureMm = 0.05, kSmearFromMm = 1.0;
constexpr std::array kSmearP4Ratio{2.1, 3.5};

using Point = std::array<double, 2>;

int round_half_up(double v) { return static_cast<int>(std::floor(v + 0.5)); }

struct Levels {
  double inside, around, noise;
  double contrast() const { return around - inside; }
  double end() const { return inside + kEndsAt * contrast(); }
  double bright() const { return around + contrast(); }
};

struct Ellipse {
  double x, y, wide, narrow, angle;  // half widths

  /// A point in units of the ellipse: its edge is 1 from the middle.
  Point unit(double dx, double dy) const {
    const double c = std::cos(angle), s = std::sin(angle);
    return {(c * dx + s * dy) / wide, (c * dy - s * dx) / narrow};
  }
  double along(double from_x, double from_y, double dx, double dy) const {
    const auto [px, py] = unit(from_x - x, from_y - y);
    const auto [qx, qy] = unit(dx, dy);
    const double pq = px * qx + py * qy, qq = qx * qx + qy * qy, rest = px * px + py * py - 1;
    return rest < 0 ? (std::sqrt(std::max(pq * pq - qq * rest, 0.0)) - pq) / qq : kNotFound;
  }
  Point column(double at) const {
    const double c = std::cos(angle), s = std::sin(angle);
    const double ls = wide * s, sc = narrow * c, lc = wide * c, ss = narrow * s;
    const double a = ls * ls + sc * sc, b = lc * lc + ss * ss;
    const double lean = (wide * wide - narrow * narrow) * s * c / b;
    const double away = (at - x) * (at - x) / b;
    if (away >= 1) return {y, 0.0};
    return {y + lean * (at - x), std::sqrt((a - lean * lean * b) * (1 - away))};
  }
};

/// Solves `a x = b` for a symmetric `a`, in place; false if the columns behind it do not settle it.
template <int N>
bool solve(std::array<std::array<double, N>, N>& a, std::array<double, N>& b) {
  for (int i = 0; i < N; ++i) {
    for (int j = 0; j <= i; ++j) {
      double sum = a[i][j];
      for (int k = 0; k < j; ++k) sum -= a[i][k] * a[j][k];
      if (i == j) {
        if (!(sum > 0)) return false;
        a[i][i] = std::sqrt(sum);
      } else {
        a[i][j] = sum / a[j][j];
      }
    }
  }
  for (int i = 0; i < N; ++i) {
    for (int k = 0; k < i; ++k) b[i] -= a[i][k] * b[k];
    b[i] /= a[i][i];
  }
  for (int i = N - 1; i >= 0; --i) {
    for (int k = i + 1; k < N; ++k) b[i] -= a[k][i] * b[k];
    b[i] /= a[i][i];
  }
  return true;
}

using Matrix = std::array<std::array<double, 3>, 3>;

/// The real eigenvalues of `m`, by its cubic, as wl-xcon's clean-room spike found them; each then improved by Newton's method.
int eigenvalues(const Matrix& m, std::array<double, 3>& out) {
  const double trace = m[0][0] + m[1][1] + m[2][2];
  const double minors = m[0][0] * m[1][1] - m[0][1] * m[1][0] + m[0][0] * m[2][2] - m[0][2] * m[2][0] +
                        m[1][1] * m[2][2] - m[1][2] * m[2][1];
  const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                     m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                     m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
  // x^3 - trace x^2 + minors x - det, with x = t + trace / 3.
  const double third = trace / 3, p = minors - trace * third;
  const double q = third * (minors - 2 * third * third) - det;
  const double inner = q * q / 4 + p * p * p / 27;
  int count = 1;
  if (inner > 0) {
    const double big = std::cbrt(-q / 2 - std::copysign(std::sqrt(inner), q));
    out[0] = third + big - (big != 0 ? p / (3 * big) : 0.0);
  } else {
    const double size = 2 * std::sqrt(-p / 3);
    const double turn = size > 0 ? std::acos(std::clamp(3 * q / (p * size), -1.0, 1.0)) / 3 : 0.0;
    for (int k = 0; k < 3; ++k) out[k] = third + size * std::cos(turn - 2 * kPi * k / 3);
    count = 3;
  }
  for (int k = 0; k < count; ++k) {
    for (int step = 0; step < 3; ++step) {
      const double x = out[k], slope = (3 * x - 2 * trace) * x + minors;
      if (slope != 0) out[k] = x - (((x - trace) * x + minors) * x - det) / slope;
    }
  }
  return count;
}

/// The vector `m` only stretches, by `value`: across the two most different rows.
std::array<double, 3> eigenvector(Matrix m, double value) {
  for (int k = 0; k < 3; ++k) m[k][k] -= value;
  std::array<double, 3> best{};
  double longest = -1;
  for (int k = 0; k < 3; ++k) {
    const auto &a = m[k == 2 ? 1 : 0], &b = m[k == 0 ? 1 : 2];
    const std::array v{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    const double size = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    if (size > longest) longest = size, best = v;
  }
  const double size = std::sqrt(longest);
  if (size > 0)
    for (double& v : best) v /= size;
  return best;
}

/// Fitzgibbon, Pilu and Fisher 1999, in Halir and Flusser's 1998 form.
std::optional<Ellipse> fit_ellipse(std::span<const Point> points) {
  const auto n = static_cast<double>(points.size());
  if (points.size() < 6) return {};
  double mx = 0, my = 0, spread = 0;
  for (const auto& [x, y] : points) mx += x, my += y;
  mx /= n, my /= n;
  for (const auto& [x, y] : points) spread += (x - mx) * (x - mx) + (y - my) * (y - my);
  const double scale = std::sqrt(spread / (2 * n));
  if (!(scale > 0)) return {};
  Matrix s1{}, s2{}, s3{};
  for (const auto& [x, y] : points) {
    const double u = (x - mx) / scale, v = (y - my) / scale;
    const std::array d1{u * u, u * v, v * v}, d2{u, v, 1.0};
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) {
        s1[i][j] += d1[i] * d1[j];
        s2[i][j] += d1[i] * d2[j];
        s3[i][j] += d2[i] * d2[j];
      }
    }
  }
  const double det = s3[0][0] * (s3[1][1] * s3[2][2] - s3[1][2] * s3[2][1]) -
                     s3[0][1] * (s3[1][0] * s3[2][2] - s3[1][2] * s3[2][0]) +
                     s3[0][2] * (s3[1][0] * s3[2][1] - s3[1][1] * s3[2][0]);
  if (std::abs(det) < 1e-9) return {};
  Matrix t{};  // -s3^-1 s2'
  for (int k = 0; k < 3; ++k) {
    Matrix a = s3;
    std::array<double, 3> b = s2[k];
    if (!solve<3>(a, b)) return {};
    for (int i = 0; i < 3; ++i) t[i][k] = -b[i];
  }
  Matrix m = s1;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      for (int k = 0; k < 3; ++k) m[i][j] += s2[i][k] * t[k][j];
  const Matrix reduced{{{m[2][0] / 2, m[2][1] / 2, m[2][2] / 2},
                        {-m[1][0], -m[1][1], -m[1][2]},
                        {m[0][0] / 2, m[0][1] / 2, m[0][2] / 2}}};
  std::array<double, 3> values{}, v{};
  const int count = eigenvalues(reduced, values);
  bool good = false;
  for (int k = 0; k < count && !good; ++k) {
    v = eigenvector(reduced, values[k]);
    good = 4 * v[0] * v[2] - v[1] * v[1] > 0;
  }
  if (!good) return {};
  auto [a, b, c] = v;
  if (a + c < 0) a = -a, b = -b, c = -c;
  const double d = t[0][0] * a + t[0][1] * b + t[0][2] * c, e = t[1][0] * a + t[1][1] * b + t[1][2] * c,
               f = t[2][0] * a + t[2][1] * b + t[2][2] * c;
  const double den = 4 * a * c - b * b;
  const double x = (b * e - 2 * c * d) / den, y = (b * d - 2 * a * e) / den;
  const double level = -(a * x * x + b * x * y + c * y * y + d * x + e * y + f);
  const double root = std::hypot(a - c, b);
  if (!(level > 0) || !(a + c - root > 0)) return {};
  return Ellipse{x * scale + mx, y * scale + my, std::sqrt(2 * level / (a + c - root)) * scale,
                 std::sqrt(2 * level / (a + c + root)) * scale, 0.5 * std::atan2(-b, c - a)};
}

struct Spot {
  double x, y, height, sigma, misfit;  // sigma: of the round bell with the same spread, streak and all
  Point smear{0, 0};                   // the streak, from end to end, px
  double stretch = 0;                  // of a spot fitted at rest: how far from round, px
  double length() const { return std::hypot(smear[0], smear[1]); }
};

struct Side {
  std::array<double, 2 * kMaxHalf + 1> value, move, widen;
};

/// A bell of height 1 averaged over each of `count` pixels from `first`, and its slopes.
void bell(double center, double sigma, int first, int count, Side& out) {
  double bell_before = 0, area_before = 0, edge_before = 0;
  for (int k = 0; k <= count; ++k) {
    const double edge = (first + k - 0.5 - center) / sigma;
    const double b = std::exp(-(edge * edge) / 2);
    const double area = std::sqrt(kPi / 2) * std::erf(edge / std::numbers::sqrt2);
    if (k > 0) {
      out.value[k - 1] = sigma * (area - area_before);
      out.move[k - 1] = -(b - bell_before);
      out.widen[k - 1] = (area - area_before) - (edge * b - edge_before * bell_before);
    }
    bell_before = b, area_before = area, edge_before = edge;
  }
}

struct SquareSide {
  std::array<double, 2 * kMaxHalf + 1> value, move, widen, grow;
};

/// A square's side of length `2 half_side` blurred by a bell of SD `sigma`, averaged over each of `count` pixels from `first`, per
/// unit of its side; and how it changes as its center, its blur and its half side grow (wl_xgaze/finder.py, `_square`).
void square(double center, double half_side, double sigma, int first, int count, SquareSide& out) {
  const double side = 2 * half_side;
  double up_before = 0, up_below_before = 0, up_bell_before = 0, down_before = 0, down_below_before = 0, down_bell_before = 0;
  for (int k = 0; k <= count; ++k) {
    const double edge = first + k - 0.5 - center;
    const auto parts = [&](double t, double& integral, double& below, double& bell) {
      const double z = t / sigma;
      below = 0.5 + 0.5 * std::erf(z / std::numbers::sqrt2);
      bell = std::exp(-z * z / 2) / std::sqrt(2 * kPi);
      integral = sigma * (z * below + bell);
    };
    double up, up_below, up_bell, down, down_below, down_bell;
    parts(edge + half_side, up, up_below, up_bell);
    parts(edge - half_side, down, down_below, down_bell);
    if (k > 0) {
      const double value = ((up - up_before) - (down - down_before)) / side;
      out.value[k - 1] = value;
      out.move[k - 1] = -((up_below - up_below_before) - (down_below - down_below_before)) / side;
      out.widen[k - 1] = ((up_bell - up_bell_before) - (down_bell - down_bell_before)) / side;
      out.grow[k - 1] = ((up_below - up_below_before) + (down_below - down_below_before)) / side - value / half_side;
    }
    up_before = up, up_below_before = up_below, up_bell_before = up_bell;
    down_before = down, down_below_before = down_below, down_bell_before = down_bell;
  }
}

/// Where `v` first rises through `level`, nearest to `at`, between samples.
template <class V>
double crossing(V v, int size, int at, double level, int reach) {
  for (int away = 0; away <= reach; ++away) {
    for (const int k : {at - away, at + away}) {
      if (k < 1 || k >= size) continue;
      const double before = v(k - 1), here = v(k);
      if (before <= level && level < here) return k - 1 + (level - before) / (here - before);
    }
  }
  return kNotFound;
}

void check(const Settings& s, int width, int height, double um_per_px) {
  const auto no = [](const char* what) { throw std::invalid_argument(what); };
  if (s.shrink < 2 || s.shrink > 16 || s.fit_steps < 1 || s.fit_steps > 50 || s.pupil_rays < 16 ||
      s.pupil_rays > 256)
    no("shrink is 2 to 16, fit_steps 1 to 50, pupil_rays 16 to 256");
  if (s.full_dn < 1 || s.full_dn > 255) no("full_dn is 1 to 255");
  for (const double v : s.p4_model)
    if (!std::isfinite(v)) no("p4_model is six finite numbers");
  for (const double mm : {s.p4_search_mm, s.p4_patch_mm, s.p1_reach_mm, s.p1_patch_mm, s.spot_sigma_mm,
                          s.edge_miss_mm, s.edge_part, s.p1_full_mm[0], s.p1_full_mm[1], s.pupil_mm[0],
                          s.pupil_mm[1]})
    if (!(mm > 0 && mm <= 20)) no("every distance is above 0 and at most 20 mm");
  if (!(s.p1_full_mm[0] < s.p1_full_mm[1]) || !(s.pupil_mm[0] < s.pupil_mm[1])) no("the smallest size comes first");
  if (!(um_per_px >= 1 && um_per_px <= 1000)) no("um per pixel is 1 to 1000");
  if (width < 1 || height < 1 || width > 16384 || height > 16384) no("a picture is 1 to 16384 pixels a side");
}

}  // namespace

struct Finder::Work {
  Settings s;
  int wide, high;
  double um;
  Found last;
  const std::uint8_t* image = nullptr;

  int small_wide, small_high;
  std::vector<std::int32_t> sums;
  std::vector<std::uint8_t> small;
  std::vector<std::int64_t> corner;
  std::vector<std::int64_t> spread;
  std::array<std::array<int, 2>, kSizes> boxes{};
  int grid_high = 0, grid_wide = 0;  // places looked at, down and across
  std::vector<double> scores;        // each size's, at each place
  std::vector<char> allowed;

  int far_count;  // samples along a ray
  std::vector<double> dx, dy, away, raw, v, total;
  std::vector<int> bright;
  std::vector<char> on;
  std::vector<Point> points;

  std::vector<double> column, along;
  std::vector<std::uint8_t> strip;  // the columns that a lid is looked for in, one after another,
  std::size_t strip_line = 0;       // each in this many bytes

  std::vector<std::uint8_t> full;
  std::vector<std::int32_t> patch;
  std::array<Point, kSpots> spots{};
  std::array<bool, kSpots> spot_long{};  // longer than round
  std::array<int, kSpots> spot_top{};    // a dim one's brightest pixel
  std::size_t spot_count = 0;
  bool more_spots = false;  // than are kept, with full pixels
  int streaks = 0;  // fitted as one in this picture

  Work(const Settings& settings, int width, int height, float um_per_px)
      : s(settings), wide(width), high(height), um(um_per_px) {
    check(s, width, height, um);
    if (half(s.p1_patch_mm) > kMaxHalf || half(s.p4_patch_mm) > kMaxHalf)
      throw std::invalid_argument("a fitted patch is at most 81 pixels wide");
    small_wide = wide / s.shrink, small_high = high / s.shrink;
    const auto blocks = static_cast<std::size_t>(small_wide) * small_high;
    sums.resize(blocks), small.resize(blocks), spread.resize(blocks);
    corner.resize(static_cast<std::size_t>(small_wide + 1) * (small_high + 1));
    for (int y = kPlacesEvery / 2; y < small_high; y += kPlacesEvery) ++grid_high;
    for (int x = kPlacesEvery / 2; x < small_wide; x += kPlacesEvery) ++grid_wide;
    scores.resize(static_cast<std::size_t>(kSizes) * grid_high * grid_wide);
    allowed.resize(static_cast<std::size_t>(grid_high) * grid_wide);
    for (int k = 0; k < kSizes; ++k) {
      const double size = px(s.pupil_mm[0] * std::pow(s.pupil_mm[1] / s.pupil_mm[0], (k + 0.5) / kSizes)) / s.shrink;
      const int inner = std::max(1, round_half_up(kInner * size));
      boxes[k] = {inner, std::max(inner + 1, round_half_up(kOuter * size))};
    }
    const auto rays = static_cast<std::size_t>(s.pupil_rays);
    far_count = static_cast<int>(std::ceil(px(0.55 * s.pupil_mm[1]))) + 1;
    const auto longest = static_cast<std::size_t>(std::max({far_count, high, wide})) + 2;
    dx.resize(rays), dy.resize(rays), away.resize(rays), raw.resize(rays), on.resize(rays), points.resize(rays);
    for (int k = 0; k < s.pupil_rays; ++k) {
      dx[k] = std::cos(k * (2 * kPi / s.pupil_rays));
      dy[k] = std::sin(k * (2 * kPi / s.pupil_rays));
    }
    v.resize(longest), total.resize(longest), bright.resize(longest), column.resize(longest), along.resize(longest);
    strip_line = (static_cast<std::size_t>(high) + kAtOnce - 1) / kAtOnce * kAtOnce;
    strip.resize(static_cast<std::size_t>(std::min<double>(px(kLidStripMm) + 2, wide)) * strip_line);  // every second column
    const auto window = static_cast<std::size_t>(std::min<double>(2 * px(s.p1_reach_mm) + 1, wide)) + 2;
    const auto tall = static_cast<std::size_t>(std::min<double>(2 * px(s.p1_reach_mm) + 1, high)) + 2;
    full.resize(window * tall), patch.resize(window * tall);
  }

  double px(double mm) const { return mm * 1000 / um; }
  int whole(double mm, int least) const { return std::max(least, round_half_up(px(mm))); }
  int half(double patch_mm) const { return std::max(2, round_half_up((px(patch_mm) - 1) / 2)); }
  double at(int y, int x) const { return image[static_cast<std::size_t>(y) * wide + x]; }

  // ---------------------------------------------------------------------------- 1. the dark place

  void shrink() {
    const int n = s.shrink;
    for (int y = 0; y < small_high; ++y) {
      std::int32_t* out = sums.data() + static_cast<std::size_t>(y) * small_wide;
      std::fill_n(out, small_wide, 0);
      for (int row = 0; row < n; ++row) {
        const std::uint8_t* in = image + static_cast<std::size_t>(y * n + row) * wide;
        if (n == 4) {  // the usual one, written so a compiler makes it fast
          for (int x = 0; x < small_wide; ++x) out[x] += in[4 * x] + in[4 * x + 1] + in[4 * x + 2] + in[4 * x + 3];
        } else {
          for (int x = 0; x < small_wide; ++x)
            for (int k = 0; k < n; ++k) out[x] += in[n * x + k];
        }
      }
    }
    const auto means = [&](auto mean) {
      for (std::size_t k = 0; k < sums.size(); ++k) small[k] = static_cast<std::uint8_t>(mean(sums[k]));
    };
    if (n == 4) {
      means([](std::int32_t sum) { return (sum + 8) >> 4; });
    } else {
      means([&](std::int32_t sum) { return (sum + n * n / 2) / (n * n); });
    }
  }

  struct Counts {
    std::array<int, 256> of{};
    int all = 0;
    void add(std::uint8_t value) { ++of[value], ++all; }
    /// The value one `part`th of the way up from the smallest.
    int ranked(int part) const {
      int left = (all - 1) / part;
      for (int value = 0; value < 256; ++value) {
        left -= of[value];
        if (left < 0) return value;
      }
      return 255;
    }
  };

  /// Where the pupil may be: the best place within `kPupilNearMm` of the last pupil, if `near` says it is known, then the
  /// best `kDarkPlaces` of the whole picture, each clear of the boxes of those before it. Each is worked out when it is
  /// wanted, since the first is nearly always the pupil, and goes to `take_it` with whether it is the near one, which says
  /// whether to stop there.
  template <class TakeIt>
  void dark_places(bool near, Point last_at, TakeIt take_it) {
    const int w = small_wide, h = small_high;
    if (h < 8 || w < 8) return;
    shrink();
    Counts all;
    for (const std::uint8_t value : small) all.add(value);
    const int cap = all.ranked(2);
    const std::size_t across = static_cast<std::size_t>(w) + 1;
    std::fill_n(corner.begin(), across, 0);
    for (int y = 0; y < h; ++y) {
      std::int64_t row = 0;
      corner[(y + 1) * across] = 0;
      for (int x = 0; x < w; ++x) {
        row += std::min<int>(small[static_cast<std::size_t>(y) * w + x], cap);
        corner[(y + 1) * across + x + 1] = corner[y * across + x + 1] + row;
      }
    }
    double* score = scores.data();
    for (const auto& [small_box, big_box] : boxes) {
      for (int y = kPlacesEvery / 2; y < h; y += kPlacesEvery) {
        const int iy0 = std::max(y - small_box, 0), iy1 = std::min(y + small_box + 1, h);
        const int oy0 = std::max(y - big_box, 0), oy1 = std::min(y + big_box + 1, h);
        const std::int64_t *i0 = &corner[iy0 * across], *i1 = &corner[iy1 * across];
        const std::int64_t *o0 = &corner[oy0 * across], *o1 = &corner[oy1 * across];
        for (int x = kPlacesEvery / 2; x < w; x += kPlacesEvery) {
          const int ix0 = std::max(x - small_box, 0), ix1 = std::min(x + small_box + 1, w);
          const int ox0 = std::max(x - big_box, 0), ox1 = std::min(x + big_box + 1, w);
          const std::int64_t dark = i1[ix1] - i0[ix1] - i1[ix0] + i0[ix0];
          const std::int64_t both = o1[ox1] - o0[ox1] - o1[ox0] + o0[ox0];
          const int dark_n = (iy1 - iy0) * (ix1 - ix0), both_n = (oy1 - oy0) * (ox1 - ox0);
          *score++ = static_cast<double>(both - dark) / std::max(both_n - dark_n, 1) - static_cast<double>(dark) / dark_n;
        }
      }
    }
    const auto place_y = [](int row) { return kPlacesEvery / 2 + row * kPlacesEvery; };
    struct Picked {
      int row = -1, column = 0, size = 0;
    };
    // The best place allowed: by score, then by size, then in reading order.
    const auto best = [&](auto ok) {
      Picked picked;
      double most = 0;
      const std::size_t each = static_cast<std::size_t>(grid_high) * grid_wide;
      for (int k = 0; k < kSizes; ++k) {
        for (int row = 0; row < grid_high; ++row) {
          for (int column = 0; column < grid_wide; ++column) {
            const std::size_t at = static_cast<std::size_t>(row) * grid_wide + column;
            if (ok(row, column, at) && scores[k * each + at] > most) most = scores[k * each + at], picked = {row, column, k};
          }
        }
      }
      return picked;
    };
    const auto clear_of = [&](const Picked& picked) {
      const int outer = boxes[picked.size][1];
      for (int row = 0; row < grid_high; ++row) {
        for (int column = 0; column < grid_wide; ++column) {
          if (std::abs(place_y(row) - place_y(picked.row)) <= outer && std::abs(place_y(column) - place_y(picked.column)) <= outer)
            allowed[static_cast<std::size_t>(row) * grid_wide + column] = 0;
        }
      }
    };
    const auto stop_at = [&](const Picked& picked, bool is_near) {
      const auto found = place(place_y(picked.row), place_y(picked.column), boxes[picked.size][0], boxes[picked.size][1]);
      return found && take_it(found->first, found->second, is_near);
    };
    Picked nearby;  // its box keeps nothing out: after a jump the pupil may lie half in it
    std::fill(allowed.begin(), allowed.end(), 1);
    if (near) {
      const double reach = px(kPupilNearMm), n = s.shrink;
      nearby = best([&](int row, int column, std::size_t) {
        const double dx = (place_y(column) + 0.5) * n - 0.5 - last_at[0], dy = (place_y(row) + 0.5) * n - 0.5 - last_at[1];
        return dy * dy + dx * dx <= reach * reach;
      });
      if (nearby.row >= 0 && stop_at(nearby, true)) return;
    }
    for (int k = 0; k < kDarkPlaces; ++k) {
      const Picked picked = best([&](int, int, std::size_t at) { return allowed[at] != 0; });
      if (picked.row < 0) return;
      const bool looked = picked.row == nearby.row && picked.column == nearby.column && picked.size == nearby.size;
      if (!looked && stop_at(picked, false)) return;
      clear_of(picked);
    }
  }

  /// The levels around one place, and the middle of the dark in its box; nothing if it is not dark enough.
  std::optional<std::pair<Point, Levels>> place(int best_y, int best_x, int inner, int outer) {
    const int n = s.shrink, w = small_wide, h = small_high;
    const int iy0 = std::max(best_y - inner, 0), iy1 = std::min(best_y + inner + 1, h);
    const int ix0 = std::max(best_x - inner, 0), ix1 = std::min(best_x + inner + 1, w);
    const int oy0 = std::max(best_y - outer, 0), oy1 = std::min(best_y + outer + 1, h);
    const int ox0 = std::max(best_x - outer, 0), ox1 = std::min(best_x + outer + 1, w);
    Counts box, ring;
    for (int y = oy0; y < oy1; ++y) {
      for (int x = ox0; x < ox1; ++x) {
        const bool in = y >= iy0 && y < iy1 && x >= ix0 && x < ix1;
        (in ? box : ring).add(small[static_cast<std::size_t>(y) * w + x]);
      }
    }
    Levels levels{static_cast<double>(box.ranked(8)), static_cast<double>(ring.ranked(2)), 0.0};
    const double end = levels.end();

    std::size_t count = 0;
    for (int y = iy0; y < iy1; ++y) {
      for (int x = ix0; x < ix1; ++x) {
        const std::size_t block = static_cast<std::size_t>(y) * w + x;
        if (small[block] > end) continue;
        std::int64_t squares = 0;
        for (int row = 0; row < n; ++row) {
          const std::uint8_t* in = image + static_cast<std::size_t>(y * n + row) * wide + x * n;
          for (int k = 0; k < n; ++k) squares += in[k] * in[k];
        }
        spread[count++] = squares * (n * n) - static_cast<std::int64_t>(sums[block]) * sums[block];
      }
    }
    if (count == 0) return {};
    const auto middle = spread.begin() + static_cast<std::ptrdiff_t>((count - 1) / 2);
    std::nth_element(spread.begin(), middle, spread.begin() + static_cast<std::ptrdiff_t>(count));
    const int freedom = n * n - 1;
    const double usual = 1 - 2.0 / (9 * freedom);
    const double variance = static_cast<double>(*middle) / (n * n * freedom) / (usual * usual * usual);
    levels.noise = std::max(std::sqrt(variance), std::sqrt(1.0 / 12));
    if (!(levels.contrast() >= kContrastNoises * levels.noise)) return {};

    std::int64_t sum_x = 0, sum_y = 0, dark = 0;
    for (int y = oy0; y < oy1; ++y) {
      for (int x = ox0; x < ox1; ++x) {
        if (small[static_cast<std::size_t>(y) * w + x] > end) continue;
        sum_x += x, sum_y += y, ++dark;
      }
    }
    return std::pair{Point{(static_cast<double>(sum_x) / dark + 0.5) * n - 0.5,
                           (static_cast<double>(sum_y) / dark + 0.5) * n - 0.5},
                     levels};
  }

  // ---------------------------------------------------------------------------- 2. the pupil's edge

  struct Edge {
    int near, far, later, last;
  };
  Edge edge_px() const {
    const int near = whole(kBesideMm[0], 2);
    const int far = std::max(near + 1, round_half_up(px(kBesideMm[1])));
    return {near, far, whole(kBeyondMm[0], far + 1), whole(kBeyondMm[1], far + 1)};
  }

  /// Where the dark ends along `size` samples. `fill(k)` gives sample `k`; it is asked in order, once,
  /// and no further than needed.
  template <class Fill>
  double edge(Fill fill, int size, const Levels& levels) {
    const auto [near, far, later, last] = edge_px();
    if (size < far + last + 1) return kNotFound;
    const double end = levels.end(), too_bright = levels.bright(), least = kEdgeStep * levels.contrast();
    const double wide_by = far - near + 1;
    int have = 0;
    total[0] = 0, bright[0] = 0;
    const auto smooth = [&](int k) {
      return k == 0 || k == size - 1 ? v[k] : (v[k - 1] + 2 * v[k] + v[k + 1]) / 4;
    };
    for (int j = far; j < size - last; ++j) {
      for (; have <= j + last; ++have) {
        v[have] = fill(have);
        total[have + 1] = total[have] + v[have];
        bright[have + 1] = bright[have] + (v[have] >= too_bright);
      }
      if (!(smooth(j - 1) <= end && smooth(j) > end)) continue;
      const double before = (total[j - near + 1] - total[j - far]) / wide_by;
      const double after = (total[j + far] - total[j + near - 1]) / wide_by;
      if (before < end && after > end && total[j + last] - total[j + later] > (last - later) * end &&
          after - before >= least && bright[j + last] == bright[j - far])
        return crossing(smooth, size, j, before + kEdgeAt * (after - before), 3);
    }
    return kNotFound;
  }

  void edges(Point start, const Levels& levels, std::span<const double> lines) {
    const int rays = s.pupil_rays;
    for (int k = 0; k < rays; ++k) {
      // How many samples lie in the picture, on every line.
      int steps = far_count;
      for (const double line : lines) {
        const double x0 = start[0] - dy[k] * line, y0 = start[1] + dx[k] * line;
        const auto inside = [&](int along_px) {
          const double x = x0 + dx[k] * along_px, y = y0 + dy[k] * along_px;
          return x >= 0 && x <= wide - 1 && y >= 0 && y <= high - 1;
        };
        // The picture is convex, so halving finds the last sample inside it.
        if (!inside(0)) {
          steps = 0;
        } else if (!inside(steps - 1)) {
          int in = 0, out = steps - 1;
          while (out - in > 1) (inside((in + out) / 2) ? in : out) = (in + out) / 2;
          steps = out;
        }
        if (steps == 0) break;
      }
      const auto sample = [&](int along_px) {
        double sum = 0;
        for (const double line : lines) {
          const double x = start[0] - dy[k] * line + dx[k] * along_px, y = start[1] + dx[k] * line + dy[k] * along_px;
          const int x0 = std::min(static_cast<int>(x), wide - 2), y0 = std::min(static_cast<int>(y), high - 2);
          const double fx = x - x0, fy = y - y0;
          const std::uint8_t* p = image + static_cast<std::size_t>(y0) * wide + x0;
          sum += (p[0] * (1 - fx) + p[1] * fx) * (1 - fy) + (p[wide] * (1 - fx) + p[wide + 1] * fx) * fy;
        }
        return sum / static_cast<double>(lines.size());
      };
      raw[k] = edge(sample, steps, levels);
    }
    for (int k = 0; k < rays; ++k) {
      std::array<double, 5> around;
      int count = 0;
      for (int beside = -2; beside <= 2; ++beside) {
        const double ends = raw[(k + beside + rays) % rays];
        if (!std::isfinite(ends)) continue;
        int at = count++;  // sorted by hand: g++ 13 takes std::sort of so few for a read past the array
        for (; at > 0 && around[at - 1] > ends; --at) around[at] = around[at - 1];
        around[at] = ends;
      }
      away[k] = count && std::abs(raw[k] - around[(count - 1) / 2]) <= px(kOddRayMm) ? raw[k] : kNotFound;
    }
  }

  template <class Use>
  std::optional<Ellipse> through(Point start, Use use) {
    std::size_t count = 0;
    for (int k = 0; k < s.pupil_rays; ++k)
      if (use(k)) points[count++] = {start[0] + away[k] * dx[k], start[1] + away[k] * dy[k]};
    const auto fitted = fit_ellipse(std::span(points).first(count));
    if (!fitted || fitted->narrow < kFlattest * fitted->wide) return {};
    if (fitted->wide < px(s.pupil_mm[0]) / 2 || fitted->wide > px(s.pupil_mm[1]) / 2) return {};
    return fitted;
  }

  /// Marks the rays that end on `ellipse` in `on`, counts them, and says how well they agree in all.
  std::pair<int, double> agreement(const Ellipse& ellipse, Point start) {
    int count = 0;
    double agree = 0;
    const double most = px(s.edge_miss_mm);
    for (int k = 0; k < s.pupil_rays; ++k) {
      const double miss = (away[k] - ellipse.along(start[0], start[1], dx[k], dy[k])) / most;
      on[k] = std::abs(miss) <= 1;
      if (on[k]) ++count, agree += 1 - miss * miss;
    }
    return {count, agree};
  }

  std::optional<std::pair<Ellipse, int>> pupil(Point rough, const Levels& levels) {
    constexpr std::array one{0.0};
    edges(rough, levels, one);
    std::optional<Ellipse> best;
    double most = 0;
    const auto limit = [](double degrees) { return degrees > 0 ? std::cos(degrees * kPi / 180) : 2.0; };
    for (const double above_deg : kLidHidesDeg) {
      for (const double below_deg : kLidHidesDeg) {
        const double above = limit(above_deg), below = limit(below_deg);
        const auto fitted =
            through(rough, [&](int k) { return std::isfinite(away[k]) && -dy[k] < above && dy[k] < below; });
        if (!fitted) continue;
        const double agree = agreement(*fitted, rough).second;
        if (agree > most) best = fitted, most = agree;
      }
    }
    if (!best) return {};
    const Point center{best->x, best->y};
    const double beside = px(kBesideRayMm);
    const std::array three{-beside, 0.0, beside};
    edges(center, levels, three);
    const int rays = s.pupil_rays;
    for (int n = 0; n < kRefits; ++n) {
      agreement(*best, center);
      best = through(center, [&](int k) { return on[k] && on[(k + rays - 1) % rays] && on[(k + 1) % rays]; });
      if (!best) return {};
    }
    const int used = agreement(*best, center).first;
    if (!(used >= s.edge_part * rays)) return {};
    return std::pair{*best, used};
  }

  // ---------------------------------------------------------------------------- 3. the lids

  Point lids(const Ellipse& pupil, double x, const Levels& levels) {
    const double strip_px = px(kLidStripMm), tall = px(kLidFarMm);
    const int left = std::max(round_half_up(x - strip_px), 0), right = std::min(round_half_up(x + strip_px), wide - 1);
    const int top = std::max(round_half_up(pupil.y - tall), 0);
    const int bottom = std::min(round_half_up(pupil.y + tall), high - 1);
    if (right - left < 4 || bottom - top < 4) return {kNotFound, kNotFound};
    const int size = bottom - top + 1, across = (right - left) / 2 + 1;
    // The strip on its side: one line for each of its columns. The lines are then sorted against each other, only as far as the middle one,
    // `kAtOnce` rows at a time, which a compiler makes fast: this is asked twice for every spot that may be P1.
    const auto line = [&](int c) { return strip.data() + static_cast<std::size_t>(c) * strip_line; };
    for (int k = 0; k < size; ++k) {
      const std::uint8_t* row = image + static_cast<std::size_t>(top + k) * wide + left;
      for (int c = 0; c < across; ++c) line(c)[k] = row[2 * c];
    }
    for (int done = 0; done <= (across - 1) / 2; ++done) {
      for (int c = across - 1; c > done; --c) {
        std::uint8_t *low_line = line(c - 1), *high_line = line(c);
        for (int k = 0; k < size; k += kAtOnce) {
          std::array<std::uint8_t, kAtOnce> a, b, low, up;
          std::memcpy(a.data(), low_line + k, kAtOnce), std::memcpy(b.data(), high_line + k, kAtOnce);
          for (std::size_t i = 0; i < kAtOnce; ++i) low[i] = a[i] < b[i] ? a[i] : b[i], up[i] = a[i] < b[i] ? b[i] : a[i];
          std::memcpy(low_line + k, low.data(), kAtOnce), std::memcpy(high_line + k, up.data(), kAtOnce);
        }
      }
    }
    std::copy_n(line((across - 1) / 2), size, column.begin());
    const auto [middle, half] = pupil.column(x);
    int start = std::clamp(round_half_up(middle) - top, 0, size - 1);
    if (half > 0) {
      const int low = std::max(static_cast<int>(std::ceil(middle - half)) - top, 0);
      const int up_to = std::min(static_cast<int>(std::floor(middle + half)) - top, size - 1);
      int first = 0, count = 0, since = low;
      for (int k = low; k <= up_to; ++k) {
        if (column[k] > levels.end())
          since = k + 1;
        else if (k + 1 - since > count)
          first = since, count = k + 1 - since;
      }
      if (count == 0) return {kNotFound, kNotFound};
      start = first + count / 2;
    }
    const double beside = half > 0 ? iris_beside(pupil, x, top + start, levels) : levels.around;
    const double above = half > 0 ? top + start - (middle - half) : 0.0;
    const double below = half > 0 ? middle + half - (top + start) : 0.0;
    // Toward the pupil's side its edge runs ever steeper through the columns, and ends each less exactly.
    const double short_by = half > 0 ? px(kLidOnPupilMm) * pupil.column(pupil.x)[1] / half : 0.0;
    const double upper = lid([&](int k) { return column[start - k]; }, start + 1, above, short_by, beside, levels);
    const double lower = lid([&](int k) { return column[start + k]; }, size - start, below, short_by, beside, levels);
    return {(pupil.y - (top + start - upper)) * um / 1000, (pupil.y - (top + start + lower)) * um / 1000};
  }

  template <class V>
  double lid(V value, int size, double edge_at, double short_by, double beside, const Levels& levels) {
    int begin = 0;
    if (edge_at > 0) {
      const double ends = edge(value, size, levels);
      if (ends < edge_at - short_by) return ends;
      begin = std::min(static_cast<int>(std::ceil(edge_at)) + 2, size);
    }
    total[0] = 0;
    for (int k = 0; k < size; ++k) {
      along[k] = k < begin ? beside : value(k);
      total[k + 1] = total[k] + along[k];
    }
    const int stretch = whole(kLidStretchMm, 3);
    double step = -1, before = 0, after = 0;
    int found = 0;
    for (int d = std::max(begin, 2); d < size - 1; ++d) {
      const int low = std::max(d - stretch, 0), up_to = std::min(d + stretch, size);
      const double b = (total[d] - total[low]) / (d - low), a = (total[up_to] - total[d]) / (up_to - d);
      if (std::abs(a - b) > step) step = std::abs(a - b), before = b, after = a, found = d;
    }
    if (step < kLidStep * levels.contrast()) return kNotFound;
    const double up = after > before ? 1.0 : -1.0;
    const double ends =
        crossing([&](int k) { return up * along[k]; }, size, found, up * (before + after) / 2, stretch / 2);
    return std::isfinite(ends) ? ends : found - 0.5;
  }

  double iris_beside(const Ellipse& pupil, double x, int row, const Levels& levels) {
    const int near = round_half_up(px(kIrisMm[0])), far = round_half_up(px(kIrisMm[1]));
    const int up = round_half_up(px(kIrisMm[2]));
    const int left = round_half_up(x - pupil.along(x, row, -1, 0));
    const int right = round_half_up(x + pupil.along(x, row, 1, 0));
    Counts counts;
    for (int y = std::max(row - up, 0); y <= std::min(row + up, high - 1); ++y) {
      for (int k = near; k <= far; ++k) {
        for (const int at_x : {left - k, right + k})
          if (at_x >= 0 && at_x < wide) counts.add(image[static_cast<std::size_t>(y) * wide + at_x]);
      }
    }
    return counts.all ? counts.ranked(2) : levels.around;
  }

  bool on_a_lid(const Spot& spot, const Ellipse& pupil, const Levels& levels) {
    const double up = (pupil.y - spot.y) * um / 1000, side = px(kBesideSpotMm);
    const auto a = lids(pupil, spot.x - side, levels), b = lids(pupil, spot.x + side, levels);
    const auto joined = [](double p, double q) {
      return std::isfinite(p + q) ? (p + q) / 2 : std::isfinite(p) ? p : q;
    };
    return up > joined(a[0], b[0]) - kLidClearMm || up < joined(a[1], b[1]) + kLidClearMm;
  }

  // ---------------------------------------------------------------------------- 4. and 5. the reflections

  void full_spots(Point middle) { find_spots(middle, s.full_dn, false); }

  /// The small round patches, the brightest of them, that stand out from the eye's own light by more than its contrast: where a P1
  /// without full pixels may be.
  void dim_spots(Point middle, const Levels& levels) { find_spots(middle, levels.bright(), true); }

  void find_spots(Point middle, double from_dn, bool dim) {
    spot_count = 0, more_spots = false;
    const double reach = px(s.p1_reach_mm);
    const int x0 = static_cast<int>(std::max(std::ceil(middle[0] - reach), 0.0));
    const int x1 = static_cast<int>(std::min(std::floor(middle[0] + reach), wide - 1.0));
    const int y0 = static_cast<int>(std::max(std::ceil(middle[1] - reach), 0.0));
    const int y1 = static_cast<int>(std::min(std::floor(middle[1] + reach), high - 1.0));
    if (x0 > x1 || y0 > y1) return;
    // A border of nothing all around, so a patch never looks outside.
    const int w = x1 - x0 + 3, h = y1 - y0 + 3;
    std::fill_n(full.begin(), static_cast<std::size_t>(w) * h, std::uint8_t{0});
    for (int y = y0; y <= y1; ++y) {
      const std::uint8_t* in = image + static_cast<std::size_t>(y) * wide + x0;
      std::uint8_t* out = full.data() + static_cast<std::size_t>(y - y0 + 1) * w + 1;
      for (int x = 0; x <= x1 - x0; ++x) out[x] = in[x] >= from_dn;
    }
    const double smallest = dim ? 0 : px(s.p1_full_mm[0]), largest = px(s.p1_full_mm[1]);
    for (int y = 1; y < h - 1; ++y) {
      const std::uint8_t* row = full.data() + static_cast<std::size_t>(y) * w;
      for (const void* hit = std::memchr(row, 1, static_cast<std::size_t>(w)); hit;) {
        const int first = static_cast<int>(static_cast<const std::uint8_t*>(hit) - full.data());
        if (take_patch(first, w, Point{static_cast<double>(x0 - 1), static_cast<double>(y0 - 1)}, middle, reach,
                       smallest, largest, dim) &&
            more_spots)
          return;
        hit = std::memchr(full.data() + first, 1, static_cast<std::size_t>(y + 1) * w - first);
      }
    }
  }

  /// Removes the patch of full pixels that holds `first`, and keeps its middle if it can be P1.
  bool take_patch(int first, int w, Point corner_at, Point middle, double reach, double smallest, double largest, bool dim) {
    std::size_t count = 0;
    patch[count++] = first;
    full[first] = 0;
    int left = w, right = 0, up = first / w, down = up;
    std::int64_t sum_x = 0, sum_y = 0;
    for (std::size_t k = 0; k < count; ++k) {
      const int here = patch[k], x = here % w, y = here / w;
      left = std::min(left, x), right = std::max(right, x), up = std::min(up, y), down = std::max(down, y);
      sum_x += x, sum_y += y;
      for (const int beside : {-w - 1, -w, -w + 1, -1, 1, w - 1, w, w + 1}) {
        if (!full[here + beside]) continue;
        full[here + beside] = 0;
        patch[count++] = here + beside;
      }
    }
    const int one = down - up + 1, other = right - left + 1;
    const double n = static_cast<double>(count), across = std::sqrt(4 * n / kPi);
    const Point at_px{corner_at[0] + sum_x / n, corner_at[1] + sum_y / n};
    if (!(smallest <= across && across <= largest)) return false;
    const double round = 1.4 * std::min(one, other) + 1;
    if (dim ? count < kDimPixels || std::max(one, other) > round : std::max(one, other) > round + px(kSmearP1Mm)) return false;
    if (std::hypot(at_px[0] - middle[0], at_px[1] - middle[1]) > reach) return false;
    if (dim) {
      int top = 0;
      const int x0 = static_cast<int>(corner_at[0]), y0 = static_cast<int>(corner_at[1]);
      for (std::size_t k = 0; k < count; ++k) top = std::max<int>(top, at(y0 + patch[k] / w, x0 + patch[k] % w));
      std::size_t to = spot_count;
      if (spot_count == kSpots) {
        to = static_cast<std::size_t>(std::min_element(spot_top.begin(), spot_top.end()) - spot_top.begin());
        if (top <= spot_top[to]) return false;
      } else {
        ++spot_count;
      }
      spots[to] = at_px, spot_top[to] = top;
      return true;
    }
    if (spot_count == kSpots) return more_spots = true;
    spot_long[spot_count] = std::max(one, other) > round;  // P1 only as a streak
    spots[spot_count++] = at_px;
    return true;
  }

  /// Whether a P4 is one to tell P1 by, and no chance bump in the noise.
  bool tells(double height, double misfit, double sigma, double noise) const {
    return height >= kP4TellsNoises * noise && misfit <= kP4TellsMisfit && sigma >= px(kDimNarrowestMm);  // not with a NaN
  }
  bool p4_tells(const std::optional<Spot>& p4, double noise) const { return p4 && tells(p4->height, p4->misfit, p4->sigma, noise); }

  /// Whether a spot without P1's full pixels is P1 all the same, and not P4 with P1 hidden (wl_xgaze/finder.py, `_dim_is_p1`).
  bool dim_is_p1(const Spot& p1, const std::optional<Spot>& p4, const std::optional<Point>& place, double was, double p4_was,
                 const Levels& levels) const {
    const bool told = p4_tells(p4, levels.noise);
    // Neither holds beside a NaN. A lamp turned down dims P4 as well; one whose P1 is hidden is as bright as it was.
    if (p1.height < kDimKeeps * was && !(told && p4->height * was <= kDimAlike * p1.height * p4_was)) return false;
    if (told && p4->height < p1.height) return true;
    return place && std::hypot(p1.x - (*place)[0], p1.y - (*place)[1]) <= px(kDimNearMm);
  }

  /// `other`: the spots with full pixels, any of which may be P1: a P4 is looked for clear of each (wl_xgaze/finder.py).
  std::optional<Spot> p4(const Spot& p1, const std::optional<Ellipse>& pupil, const Levels& levels, double upper_mm, std::span<const Point> other) {
    double x, y;
    if (pupil) {
      const double u = (p1.x - pupil->x) * um / 1000, w = (p1.y - pupil->y) * um / 1000;
      const auto& [a, b, c, d, e, f] = s.p4_model;
      x = pupil->x + px(a + b * u + c * w), y = pupil->y + px(d + e * u + f * w);
    } else if (std::isfinite(last.p4[0]) && std::isfinite(last.p1[0])) {
      x = p1.x + last.p4[0] - last.p1[0], y = p1.y + last.p4[1] - last.p1[1];
    } else {
      return {};
    }
    const int half_px = half(s.p4_patch_mm);
    const double reach = px(s.p4_search_mm), clear = px(kP4ClearOfP1Mm), in = px(kP4InsideMm);
    // Compared as numbers with a fraction first: a place far outside does not fit a whole number.
    const double fx0 = std::max<double>(std::ceil(x - reach), half_px);
    const double fx1 = std::min<double>(std::floor(x + reach), wide - 1 - half_px);
    const double fy0 = std::max<double>(std::ceil(y - reach), half_px);
    const double fy1 = std::min<double>(std::floor(y + reach), high - 1 - half_px);
    if (!(fx0 <= fx1 && fy0 <= fy1)) return {};
    Ellipse inner{};
    if (pupil) {
      if (pupil->narrow <= in) return {};
      inner = *pupil;
      inner.wide -= in, inner.narrow -= in;
    }
    // Below the upper lid's edge, which may be brighter than P4 (XY-110).
    const double lid = pupil && std::isfinite(upper_mm) ? pupil->y - px(upper_mm - kP4BelowLidMm) : -1.0;
    int best = -1, best_x = 0, best_y = 0;
    for (int row = static_cast<int>(fy0); row <= fy1; ++row) {
      if (row <= lid) continue;
      for (int col = static_cast<int>(fx0); col <= fx1; ++col) {
        if ((col - x) * (col - x) + (row - y) * (row - y) > reach * reach) continue;
        if ((col - p1.x) * (col - p1.x) + (row - p1.y) * (row - p1.y) <= clear * clear) continue;
        if (std::any_of(other.begin(), other.end(), [&](const Point& at) {
              return (col - at[0]) * (col - at[0]) + (row - at[1]) * (row - at[1]) <= clear * clear;
            }))
          continue;
        if (pupil) {
          const auto [a, b] = inner.unit(col - inner.x, row - inner.y);
          if (!(a * a + b * b < 1)) continue;
        }
        int nine = 0;
        for (int dy9 = -1; dy9 <= 1; ++dy9) {
          const std::uint8_t* p = image + static_cast<std::size_t>(row + dy9) * wide + col;
          nine += p[-1] + p[0] + p[1];
        }
        if (nine > best) best = nine, best_x = col, best_y = row;
      }
    }
    if (best < 0) return {};
    const Point brightest{static_cast<double>(best_x), static_cast<double>(best_y)};
    const auto found = fit(brightest, half_px, levels.noise, false);
    const double length = p1.length();
    const bool sure = length >= px(kSmearSureMm);
    if (length > 0 && (sure || !found || found->misfit > kSmearTried)) {
      // P1 is a streak in this image, so P4 is one too, along the same line, and needs a wider patch.
      const Point along{kSmearP4OverP1 * p1.smear[0], kSmearP4OverP1 * p1.smear[1]};
      const auto again = fit_smeared<false>(found ? Point{found->x, found->y} : brightest, half(s.p1_patch_mm), levels.noise, along);
      if (again) {
        const double aside = std::abs(again->smear[0] * p1.smear[1] - again->smear[1] * p1.smear[0]), far = again->length();
        if (aside <= kSmearAside * length * far && kSmearP4Ratio[0] * length <= far && far <= kSmearP4Ratio[1] * length) return again;
      }
      if (sure) return {};  // not moving with P1: part of a streak, or not this eye's P4
    }
    // A fit begun beside a far brighter spot runs up its side.
    if (found && std::any_of(other.begin(), other.end(), [&](const Point& at) { return std::hypot(found->x - at[0], found->y - at[1]) <= clear; }))
      return {};
    return found;
  }

  std::optional<Spot> fit(Point start, int half_px, double noise, bool leave_full_out) {
    double x = start[0], y = start[1], sigma = px(s.spot_sigma_mm);
    const double narrow = 0.4 * sigma, broad = 2.5 * sigma;
    const int count = 2 * half_px + 1;
    const double full_at = leave_full_out ? s.full_dn : 256;
    Side a, b;
    std::array<double, 4> answer{};
    double left = 0, tallest = 0;
    int used = 0, patch_x = 0, patch_y = 0;
    for (int round = 0; round < 2; ++round) {
      const int cx = round_half_up(x), cy = round_half_up(y);
      patch_x = cx, patch_y = cy;
      if (!(half_px <= cx && cx < wide - half_px && half_px <= cy && cy < high - half_px)) return {};
      used = 0;
      for (int i = 0; i < count; ++i)
        for (int k = 0; k < count; ++k) used += at(cy - half_px + i, cx - half_px + k) < full_at;
      if (used < 12) return {};
      for (int step = 0;; ++step) {
        bell(x, sigma, cx - half_px, count, a);
        bell(y, sigma, cy - half_px, count, b);
        // Height and background, exactly; then place and width with them, one step.
        std::array<std::array<double, 4>, 4> m{};
        answer = {};
        for (int i = 0; i < count; ++i) {
          const std::uint8_t* row = image + static_cast<std::size_t>(cy - half_px + i) * wide + cx - half_px;
          for (int k = 0; k < count; ++k) {
            if (row[k] >= full_at) continue;
            const double right_px = k - half_px, down_px = i - half_px;
            const std::array<double, 4> f{b.value[i] * a.value[k], 1.0, right_px, down_px};
            for (int p = 0; p < 4; ++p) {
              for (int q = 0; q <= p; ++q) m[p][q] += f[p] * f[q];
              answer[p] += f[p] * row[k];
            }
          }
        }
        if (!solve<4>(m, answer)) return {};
        std::array<std::array<double, 7>, 7> full_m{};
        std::array<double, 7> change{};
        left = 0, tallest = 0;
        for (int i = 0; i < count; ++i) {
          const std::uint8_t* row = image + static_cast<std::size_t>(cy - half_px + i) * wide + cx - half_px;
          for (int k = 0; k < count; ++k) {
            const double shape = b.value[i] * a.value[k];
            tallest = std::max(tallest, shape);
            if (row[k] >= full_at) continue;
            const double right_px = k - half_px, down_px = i - half_px;
            const double rest = row[k] - (answer[0] * shape + answer[1] + answer[2] * right_px + answer[3] * down_px);
            left += rest * rest;
            const std::array<double, 7> f{answer[0] * (b.value[i] * a.move[k]), answer[0] * (b.move[i] * a.value[k]),
                                          answer[0] * (b.value[i] * a.widen[k] + b.widen[i] * a.value[k]),
                                          shape, 1.0, right_px, down_px};
            for (int p = 0; p < 7; ++p) {
              for (int q = 0; q <= p; ++q) full_m[p][q] += f[p] * f[q];
              change[p] += f[p] * rest;
            }
          }
        }
        if (step == s.fit_steps) break;
        if (!solve<7>(full_m, change)) return {};
        x += std::clamp(change[0], -1.0, 1.0);
        y += std::clamp(change[1], -1.0, 1.0);
        sigma = std::clamp(sigma + change[2], narrow, broad);
        if (!(std::abs(x - cx) <= half_px && std::abs(y - cy) <= half_px)) return {};
      }
      if (round_half_up(x) == cx && round_half_up(y) == cy) break;
    }
    const double height = answer[0] * tallest;
    if (!(height > 0)) return {};
    Spot out{x, y, height, sigma, std::sqrt(left / (used - 7)) / noise};
    if (!leave_full_out) out.stretch = stretch(out, answer, a, b, half_px, patch_x, patch_y);
    return out;
  }

  /// How far from round what a round bell was fitted to is, px: one more linear step from where the fit settled, with two more ways for
  /// the bell to change, wider across and narrower down, and leaning (wl_xgaze/finder.py, `_stretch`).
  double stretch(const Spot& spot, const std::array<double, 4>& h, const Side& a, const Side& b, int half_px, int cx, int cy) const {
    std::array<std::array<double, 9>, 9> m{};
    std::array<double, 9> change{};
    for (int i = 0; i <= 2 * half_px; ++i) {
      const std::uint8_t* row = image + static_cast<std::size_t>(cy - half_px + i) * wide + cx - half_px;
      for (int k = 0; k <= 2 * half_px; ++k) {
        const double shape = b.value[i] * a.value[k], right_px = k - half_px, down_px = i - half_px;
        const double over = b.value[i] * a.widen[k], under = b.widen[i] * a.value[k];
        const double rest = row[k] - (h[0] * shape + h[1] + h[2] * right_px + h[3] * down_px);
        const std::array<double, 9> f{h[0] * (over - under), h[0] * (b.move[i] * a.move[k]), h[0] * (b.value[i] * a.move[k]),
                                      h[0] * (b.move[i] * a.value[k]), h[0] * (over + under), shape, 1.0, right_px, down_px};
        for (int p = 0; p < 9; ++p) {
          for (int q = 0; q <= p; ++q) m[p][q] += f[p] * f[q];
          change[p] += f[p] * rest;
        }
      }
    }
    if (!solve<9>(m, change)) return 0;
    return std::sqrt(std::hypot(4 * spot.sigma * change[0], 2 * change[1]));
  }

  /// P1 near `start`: as a round bell, and as a blurred square from where the bell settled; the better fit of the two.
  /// Its height is always the bell's, where there is one: the lamp's warning compares it from image to image, and the square's
  /// is about 5% lower on the same round P1.
  /// Where neither fits well, a streak, if P1 moved at least half as far as it is long since the picture before, where it was at `before`.
  std::optional<Spot> fit_p1(Point start, double noise, Point before) {
    const int half_px = half(s.p1_patch_mm);
    const auto bell = fit(start, half_px, noise, true);
    auto best = bell;
    if (const auto square = fit_square(bell ? Point{bell->x, bell->y} : start, half_px, noise);
        square && !(bell && bell->misfit <= square->misfit)) {
      best = square;
      if (bell) best->height = bell->height;
    }
    if ((!best || best->misfit > kSmearTried) && std::hypot(start[0] - before[0], start[1] - before[1]) <= px(kSmearFromMm)) {
      if (++streaks > kStreaks) return {};  // `find` then gives no P1
      if (const auto streak = fit_smeared<true>(start, half_px, noise, {});
          streak && std::hypot(streak->x - before[0], streak->y - before[1]) >= streak->length() / 2 && (!best || streak->misfit < best->misfit)) {
        best = streak;
        if (bell) best->height = bell->height;
      }
    }
    return best;
  }

  /// P1 or P4 as a streak: what it is at rest, spread evenly along a straight line (wl_xgaze/finder.py, `fit_smeared`). P1 is at
  /// rest a blurred square, and its line starts from how its full pixels lie; P4 a round bell, its line starting from `along`.
  template <bool IsP1>
  std::optional<Spot> fit_smeared(Point start, int half_px, double noise, Point along) {
    constexpr int kMoves = IsP1 ? 6 : 5, kAll = kMoves + 4;  // place, blur, half side of P1, line; then shape and background
    const int cx = round_half_up(start[0]), cy = round_half_up(start[1]), count = 2 * half_px + 1;
    if (!(half_px <= cx && cx < wide - half_px && half_px <= cy && cy < high - half_px)) return {};
    const double full_at = IsP1 ? s.full_dn : 256;
    int used = 0, full_n = 0;
    double mx = 0, my = 0, xx = 0, yy = 0, xy = 0;
    for (int i = 0; i < count; ++i) {
      for (int k = 0; k < count; ++k) {
        if (at(cy - half_px + i, cx - half_px + k) < full_at) {
          ++used;
        } else {
          ++full_n, mx += k, my += i, xx += k * k, yy += i * i, xy += i * k;
        }
      }
    }
    if (used < 16 || (IsP1 && full_n < 3)) return {};
    const double spot = px(s.spot_sigma_mm), broad = 2.5 * spot, least = kSquareSmallest * spot, most = px(s.p1_full_mm[1]) / 2;
    const double longest = px(IsP1 ? kSmearP1Mm : kSmearP4Mm);
    double x = start[0], y = start[1], vx = along[0], vy = along[1], sharpest = 0.4 * spot, sigma = spot, half_side = 0;
    if constexpr (IsP1) {
      mx /= full_n, my /= full_n, xx = xx / full_n - mx * mx, yy = yy / full_n - my * my, xy = xy / full_n - mx * my;
      x = cx - half_px + mx, y = cy - half_px + my;
      const double size = std::hypot((xx - yy) / 2, xy), turn = 0.5 * std::atan2(2 * xy, xx - yy);
      const double long_side = std::sqrt(12 * std::max((xx + yy) / 2 + size, 0.0)), short_side = std::sqrt(12 * std::max((xx + yy) / 2 - size, 0.0));
      const double far = std::max(long_side - short_side, 1.0);
      vx = far * std::cos(turn), vy = far * std::sin(turn);
      sharpest = kSquareSharpest * spot, sigma = kSquareStart * spot, half_side = std::min(std::max(short_side / 2, least), most);
    }
    std::array<std::conditional_t<IsP1, SquareSide, Side>, kSmearAt.size()> a, b;
    struct Fitted {
      double cost = 0, tallest = 0;
      std::array<double, 4> answer{};
      std::array<std::array<double, kAll + 1>, kAll + 1> sums{};
    };
    const auto fitted = [&](double at_x, double at_y, double blur, double reach, double to_x, double to_y) -> std::optional<Fitted> {
      for (std::size_t n = 0; n < kSmearAt.size(); ++n) {
        if constexpr (IsP1) {
          square(at_x + kSmearAt[n] * to_x, reach, blur, cx - half_px, count, a[n]);
          square(at_y + kSmearAt[n] * to_y, reach, blur, cy - half_px, count, b[n]);
        } else {
          bell(at_x + kSmearAt[n] * to_x, blur, cx - half_px, count, a[n]);
          bell(at_y + kSmearAt[n] * to_y, blur, cy - half_px, count, b[n]);
        }
      }
      Fitted out;
      for (int i = 0; i < count; ++i) {
        const std::uint8_t* row = image + static_cast<std::size_t>(cy - half_px + i) * wide + cx - half_px;
        for (int k = 0; k < count; ++k) {
          double shape = 0, over = 0, under = 0, blurs = 0, grows = 0, over_t = 0, under_t = 0;
          for (std::size_t n = 0; n < kSmearAt.size(); ++n) {
            const double part = kSmearPart[n], bv = part * b[n].value[i], av = a[n].value[k];
            const double o = bv * a[n].move[k], u = part * b[n].move[i] * av;
            shape += bv * av, over += o, under += u, over_t += kSmearAt[n] * o, under_t += kSmearAt[n] * u;
            blurs += bv * a[n].widen[k] + part * b[n].widen[i] * av;
            if constexpr (IsP1) grows += bv * a[n].grow[k] + part * b[n].grow[i] * av;
          }
          out.tallest = std::max(out.tallest, shape);
          if (row[k] >= full_at) continue;
          std::array<double, kAll + 1> f;
          int c = 0;
          f[c++] = over, f[c++] = under, f[c++] = blurs;
          if constexpr (IsP1) f[c++] = grows;
          f[c++] = over_t, f[c++] = under_t, f[c++] = shape, f[c++] = 1.0;
          f[c++] = k - half_px, f[c++] = i - half_px, f[c++] = row[k];
          for (int p = 0; p <= kAll; ++p)
            for (int q = 0; q <= p; ++q) out.sums[p][q] += f[p] * f[q];
        }
      }
      for (int p = 0; p <= kAll; ++p)
        for (int q = p + 1; q <= kAll; ++q) out.sums[p][q] = out.sums[q][p];
      std::array<std::array<double, 4>, 4> m{};
      for (int p = 0; p < 4; ++p) {
        for (int q = 0; q <= p; ++q) m[p][q] = out.sums[kMoves + p][kMoves + q];
        out.answer[p] = out.sums[kMoves + p][kAll];
      }
      if (!solve<4>(m, out.answer)) return {};
      out.cost = out.sums[kAll][kAll];
      for (int p = 0; p < 4; ++p) out.cost -= out.answer[p] * out.sums[kMoves + p][kAll];
      return out;
    };
    std::optional<Fitted> now = fitted(x, y, sigma, half_side, vx, vy);
    if (!now) return {};
    double damp = kSquareDamp;
    for (int step = 0; step < kSmearSteps; ++step) {
      const std::array<double, 4>& h = now->answer;
      const auto scale = [&](int p) { return p < kMoves ? h[0] : 1.0; };
      std::array<std::array<double, kAll>, kAll> m{};
      std::array<double, kAll> change{};
      for (int p = 0; p < kAll; ++p) {
        for (int q = 0; q <= p; ++q) m[p][q] = scale(p) * scale(q) * now->sums[p][q];
        m[p][p] *= 1 + damp;
        if (p >= kMoves) continue;
        change[p] = now->sums[p][kAll];
        for (int q = 0; q < 4; ++q) change[p] -= h[q] * now->sums[p][kMoves + q];
        change[p] *= h[0];
      }
      if (!solve<kAll>(m, change)) return {};
      for (int p = 0; p < kMoves; ++p) change[p] = std::clamp(change[p], -1.0, 1.0);
      const double nx = x + change[0], ny = y + change[1], ns = std::clamp(sigma + change[2], sharpest, broad);
      const double nh = IsP1 ? std::clamp(half_side + change[3], least, most) : 0.0;
      double nvx = vx + change[kMoves - 2], nvy = vy + change[kMoves - 1];
      if (const double far = std::hypot(nvx, nvy); far > longest) nvx = nvx * longest / far, nvy = nvy * longest / far;
      std::optional<Fitted> then;
      if (std::abs(nx - cx) <= half_px && std::abs(ny - cy) <= half_px) then = fitted(nx, ny, ns, nh, nvx, nvy);
      const bool settled = then && std::max(std::abs(nx - x), std::abs(ny - y)) < kSquareSettledPx &&
                           then->cost > (1 - kSquareSettledPart) * now->cost;
      if (then && then->cost < now->cost) {
        x = nx, y = ny, sigma = ns, half_side = nh, vx = nvx, vy = nvy, now = then, damp *= kSquareEasier;
      } else {
        damp *= kSquareHarder;
      }
      if (settled) break;
    }
    const double far = std::hypot(vx, vy), height = now->answer[0] * now->tallest;
    if (!(height > 0) || !(px(kSmearLeastMm) <= far && far < 0.999 * longest)) return {};  // at the longest, it may be longer
    return Spot{x, y, height, std::sqrt(sigma * sigma + (2 * half_side) * (2 * half_side) / 12 + far * far / 24),
                std::sqrt(std::max(now->cost, 0.0) / (used - kAll)) / noise, {vx, vy}};
  }

  /// P1 as a blurred square on a tilted background, full pixels left out, by damped least squares on one patch
  /// (wl_xgaze/finder.py, `fit_square`). Nothing allocates: two sides and fixed arrays.
  std::optional<Spot> fit_square(Point start, int half_px, double noise) {
    const int cx = round_half_up(start[0]), cy = round_half_up(start[1]), count = 2 * half_px + 1;
    if (!(half_px <= cx && cx < wide - half_px && half_px <= cy && cy < high - half_px)) return {};
    int used = 0, full = 0;
    double full_x = 0, full_y = 0;
    for (int i = 0; i < count; ++i) {
      for (int k = 0; k < count; ++k) {
        if (at(cy - half_px + i, cx - half_px + k) < s.full_dn) {
          ++used;
        } else {
          ++full, full_x += k, full_y += i;
        }
      }
    }
    if (used < 12 || full == 0) return {};
    const double spot = px(s.spot_sigma_mm);
    const double narrow = kSquareSharpest * spot, broad = 2.5 * spot, least = kSquareSmallest * spot, most = px(s.p1_full_mm[1]) / 2;
    double x = cx - half_px + full_x / full, y = cy - half_px + full_y / full;
    double sigma = kSquareStart * spot, half_side = std::min(std::max(0.5 * std::sqrt(static_cast<double>(full)) - 0.5, least), most);
    SquareSide a, b;
    // One square's fit: the height and background that suit it best, what they leave, and the sums its next step is solved from.
    // Its columns are the square's own four slopes at a height of 1 (across, down, blur, half side), its shape, the background's
    // three, and the picture. One pass over the patch gives all of it.
    struct Fitted {
      double cost = 0;
      std::array<double, 4> answer{};
      std::array<std::array<double, 9>, 9> sums{};
    };
    const auto fitted = [&](double at_x, double at_y, double blur, double reach) -> std::optional<Fitted> {
      square(at_x, reach, blur, cx - half_px, count, a);
      square(at_y, reach, blur, cy - half_px, count, b);
      Fitted out;
      for (int i = 0; i < count; ++i) {
        const std::uint8_t* row = image + static_cast<std::size_t>(cy - half_px + i) * wide + cx - half_px;
        for (int k = 0; k < count; ++k) {
          if (row[k] >= s.full_dn) continue;
          const std::array<double, 9> f{b.value[i] * a.move[k], b.move[i] * a.value[k],
                                        b.value[i] * a.widen[k] + b.widen[i] * a.value[k],
                                        b.value[i] * a.grow[k] + b.grow[i] * a.value[k], b.value[i] * a.value[k], 1.0,
                                        static_cast<double>(k - half_px), static_cast<double>(i - half_px), static_cast<double>(row[k])};
          for (int p = 0; p < 9; ++p)
            for (int q = 0; q < 9; ++q) out.sums[p][q] += f[p] * f[q];
        }
      }
      std::array<std::array<double, 4>, 4> m{};
      for (int p = 0; p < 4; ++p) {
        for (int q = 0; q <= p; ++q) m[p][q] = out.sums[4 + p][4 + q];
        out.answer[p] = out.sums[4 + p][8];
      }
      if (!solve<4>(m, out.answer)) return {};
      out.cost = out.sums[8][8];
      for (int p = 0; p < 4; ++p) out.cost -= out.answer[p] * out.sums[4 + p][8];
      return out;
    };
    std::optional<Fitted> now = fitted(x, y, sigma, half_side);
    if (!now) return {};
    double damp = kSquareDamp;
    for (int step = 0; step < kSquareSteps; ++step) {
      const std::array<double, 4>& h = now->answer;
      const auto scale = [&](int p) { return p < 4 ? h[0] : 1.0; };
      std::array<std::array<double, 8>, 8> m{};
      std::array<double, 8> change{};
      for (int p = 0; p < 8; ++p) {
        for (int q = 0; q <= p; ++q) m[p][q] = scale(p) * scale(q) * now->sums[p][q];
        m[p][p] *= 1 + damp;
        if (p >= 4) continue;  // the height and background are the best already: nothing is left along them
        change[p] = now->sums[p][8];
        for (int q = 0; q < 4; ++q) change[p] -= h[q] * now->sums[p][4 + q];
        change[p] *= h[0];
      }
      if (!solve<8>(m, change)) return {};
      const double nx = x + std::clamp(change[0], -1.0, 1.0), ny = y + std::clamp(change[1], -1.0, 1.0);
      const double ns = std::clamp(sigma + change[2], narrow, broad), nh = std::clamp(half_side + change[3], least, most);
      std::optional<Fitted> then;
      if (std::abs(nx - cx) <= half_px && std::abs(ny - cy) <= half_px) then = fitted(nx, ny, ns, nh);
      const bool settled = then && std::max(std::abs(nx - x), std::abs(ny - y)) < kSquareSettledPx &&
                           then->cost > (1 - kSquareSettledPart) * now->cost;
      if (then && then->cost < now->cost) {
        x = nx, y = ny, sigma = ns, half_side = nh, now = then, damp *= kSquareEasier;
      } else {
        damp *= kSquareHarder;
      }
      if (settled) break;
    }
    square(x, half_side, sigma, cx - half_px, count, a);  // the sides at the place taken
    square(y, half_side, sigma, cy - half_px, count, b);
    const double height = now->answer[0] * *std::max_element(a.value.begin(), a.value.begin() + count) *
                          *std::max_element(b.value.begin(), b.value.begin() + count);
    if (!(height > 0)) return {};
    return Spot{x, y, height, std::sqrt(sigma * sigma + (2 * half_side) * (2 * half_side) / 12),
                std::sqrt(std::max(now->cost, 0.0) / (used - 8)) / noise};
  }

  // ---------------------------------------------------------------------------- all of it

  Found find(bool held, double noise_dn) {
    held = held && std::isfinite(last.p1[0] + last.pupil[0]);
    const double was = held ? last.p1_height : last.p1_was;
    const double p4_was = held && tells(last.p4_height, last.p4_misfit, last.p4_sigma_px, last.noise_dn) ? last.p4_height : last.p4_was;
    // Near where the pupil last was, if the picture before showed it and P1; then the darkest places of the whole picture.
    // The first that gives a pupil with a full patch within P1's reach is taken; else the first that gives a pupil; else the
    // first place, as a pupil not traced (wl_xgaze/finder.py, XY-091).
    int looked = 0;
    Point rough{};
    Levels levels{};
    std::optional<std::pair<Ellipse, int>> fitted;
    dark_places(std::isfinite(last.pupil[0] + last.p1[0]), {last.pupil[0], last.pupil[1]}, [&](Point at, const Levels& around, bool is_near) {
      if (looked++ == 0) rough = at, levels = around;
      const auto here = pupil(at, around);
      if (!here) return false;
      full_spots({here->first.x, here->first.y});
      // The near look began at the rim of a pupil that jumped so far, and may have traced it badly.
      const bool jumped = is_near && std::hypot(here->first.x - last.pupil[0], here->first.y - last.pupil[1]) > px(kPupilNearMm);
      // Where the last P1 was dim, this one need not have full pixels either.
      const bool taken = !jumped && (spot_count > 0 || (is_near && last.p1_dim));
      if (taken || !fitted) rough = at, levels = around, fitted = here;
      return taken;
    });
    if (looked == 0) {
      Found none;
      none.p1_was = was, none.p4_was = p4_was;
      return none;
    }
    if (noise_dn > 0) levels.noise = noise_dn;  // the pupil and its edge were found by this picture's own
    Found out;
    out.noise_dn = levels.noise, out.p1_was = was, out.p4_was = p4_was;
    std::optional<Ellipse> edge_of;
    Point middle = rough;
    if (fitted) {
      const Ellipse& e = *(edge_of = fitted->first);
      middle = {e.x, e.y};
      const auto [upper, lower] = lids(e, e.x, levels);
      out.pupil = middle, out.axes_px = {2 * e.wide, 2 * e.narrow}, out.angle_rad = e.angle;
      out.rays_used = fitted->second, out.lid_upper_mm = upper, out.lid_lower_mm = lower;
    }
    // Where P1 should be, if it was believed in the image before: as far from the pupil's center as it was then.
    std::optional<Point> place;
    if (held && edge_of) place = Point{middle[0] + last.p1[0] - last.pupil[0], middle[1] + last.p1[1] - last.pupil[1]};
    const Point before{last.p1[0], last.p1[1]};  // NaN where the picture before has none: then nothing is a streak
    full_spots(middle);
    if (more_spots) {  // P1 may be one of those not kept
      out.p1_two = true;
      return out;
    }
    struct Pair {
      Spot p1;
      std::optional<Spot> p4;
      bool unsure = false;  // it may be P1, and where P1 would then be is not known: if this one is chosen, there is none
    };
    std::array<Pair, kSpots> pairs;
    std::size_t count = 0;
    int with_p4 = 0;
    streaks = 0;
    const auto has_p4 = [&](const Pair& pair) { return pair.p4 && pair.p4->height >= kP4SeenNoises * levels.noise; };
    for (std::size_t k = 0; k < spot_count; ++k) {
      const auto p1 = fit_p1(spots[k], levels.noise, before);
      if (streaks > kStreaks) {  // so many that may be P1 on its way are not told apart, and each takes long
        out.p1_two = true;
        return out;
      }
      // A patch that is no one spot may be P1 and another in one: left out, it would leave a third spot as the only one.
      const bool shapeless = !p1 || (spot_long[k] && p1->length() == 0);
      const Spot spot = shapeless ? Spot{spots[k][0], spots[k][1], kNotFound, kNotFound, kNotFound} : *p1;
      const bool unsure = shapeless || std::hypot(p1->x - spots[k][0], p1->y - spots[k][1]) > px(kP1OffPatchMm);
      if (edge_of && on_a_lid(spot, *edge_of, levels)) continue;
      pairs[count] = {spot, p4(spot, edge_of, levels, out.lid_upper_mm, std::span(spots).first(spot_count)), unsure};
      with_p4 += has_p4(pairs[count++]);
    }
    bool too_dim = false;
    const bool dim = spot_count == 0;  // and only then: a full patch that is not P1 may be the lid's, over P1
    if (dim) {
      dim_spots(middle, levels);
      for (std::size_t k = 0; k < spot_count; ++k) {
        const auto p1 = fit(spots[k], half(s.p1_patch_mm), levels.noise, true);
        if (!p1 || p1->sigma < px(kDimNarrowestMm) || (edge_of && on_a_lid(*p1, *edge_of, levels))) continue;
        const auto its_p4 = p4(*p1, edge_of, levels, out.lid_upper_mm, {});
        if (!dim_is_p1(*p1, its_p4, place, was, p4_was, levels)) {
          too_dim = too_dim || (p4_tells(its_p4, levels.noise) && its_p4->height < p1->height);  // then only its brightness was against it
          continue;
        }
        pairs[count] = {*p1, its_p4};
        with_p4 += has_p4(pairs[count++]);
      }
    }
    const Pair* chosen = nullptr;
    // The one with a good P4; if none has, the one that is clearly where P1 was in the image before; else none, with no guess between them
    // (wl_xgaze/finder.py, `_choose`).
    const Pair* seen = with_p4 == 1 ? &*std::find_if(pairs.begin(), pairs.begin() + static_cast<std::ptrdiff_t>(count), has_p4) : nullptr;
    if (seen && p4_tells(seen->p4, levels.noise)) {
      chosen = seen;
    } else if (count == 1) {
      chosen = pairs.data();
    } else if (count > 1 && with_p4 < 2 && place) {
      double nearest = std::numeric_limits<double>::infinity(), next = nearest;
      for (std::size_t k = 0; k < count; ++k) {
        const double off = std::hypot(pairs[k].p1.x - (*place)[0], pairs[k].p1.y - (*place)[1]);
        if (off < nearest) next = nearest, nearest = off, chosen = &pairs[k];
        else next = std::min(next, off);
      }
      if (!(nearest <= px(kFollowMm) && nearest <= kFollowNearer * next)) chosen = nullptr;
    }
    if (chosen && chosen->unsure) chosen = nullptr;
    out.p1_two = !chosen && count > 1;
    out.p1_too_dim = !chosen && too_dim;
    if (!chosen) return out;
    const Spot& p1 = chosen->p1;
    out.p1 = {p1.x, p1.y}, out.p1_height = p1.height, out.p1_sigma_px = p1.sigma, out.p1_misfit = p1.misfit;
    out.p1_smear_px = p1.length(), out.p1_dim = dim;
    if (const auto& found = chosen->p4) {
      out.p4 = {found->x, found->y};
      out.p4_height = found->height, out.p4_sigma_px = found->sigma, out.p4_misfit = found->misfit;
      out.p4_smear_px = found->length(), out.p4_stretch_px = found->stretch;
    }
    return out;
  }
};

Finder::Finder(const Settings& settings, int width, int height, float um_per_px)
    : work_(std::make_unique<Work>(settings, width, height, um_per_px)) {}
Finder::~Finder() = default;
Finder::Finder(Finder&&) noexcept = default;
Finder& Finder::operator=(Finder&&) noexcept = default;

Found Finder::find(std::span<const std::uint8_t> image, bool held, double noise_dn) noexcept {
  Work& work = *work_;
  if (image.size() != static_cast<std::size_t>(work.wide) * work.high) return work.last = Found{};
  work.image = image.data();
  work.last = work.find(held, noise_dn);
  work.image = nullptr;
  return work.last;
}

void Finder::follow(const Finder& other) noexcept { work_->last = other.work_->last; }

std::optional<std::array<double, 6>> learn_p4_model(std::span<const Found> found, double um_per_px) {
  std::array<std::array<double, 3>, 3> m{};
  std::array<std::array<double, 3>, 2> b{};
  double n = 0;
  for (const Found& f : found) {
    if (!std::isfinite(f.pupil[0]) || !std::isfinite(f.p1[0]) || !std::isfinite(f.p4[0])) continue;
    ++n;
    const std::array k{1.0, (f.p1[0] - f.pupil[0]) * um_per_px / 1000, (f.p1[1] - f.pupil[1]) * um_per_px / 1000};
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) m[i][j] += k[i] * k[j];
      for (int way = 0; way < 2; ++way) b[way][i] += k[i] * (f.p4[way] - f.pupil[way]) * um_per_px / 1000;
    }
  }
  if (n < 10) return {};
  // The smallest spread of P1 from the pupil, in any direction.
  const double xx = (m[1][1] - m[0][1] * m[0][1] / n) / (n - 1), yy = (m[2][2] - m[0][2] * m[0][2] / n) / (n - 1);
  const double xy = (m[1][2] - m[0][1] * m[0][2] / n) / (n - 1);
  if ((xx + yy) / 2 - std::hypot((xx - yy) / 2, xy) < kLearnSpreadMm * kLearnSpreadMm) return {};
  std::array<double, 6> out{};
  for (int way = 0; way < 2; ++way) {
    auto a = m;
    if (!solve<3>(a, b[way])) return {};
    std::copy(b[way].begin(), b[way].end(), out.begin() + 3 * way);
  }
  return out;
}

}  // namespace xgaze
