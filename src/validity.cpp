#include "xeyes/validity.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace xeyes {
namespace {

using live::Mark;

/// The eye's usual opening is the middle one of this long, blinks left out.
constexpr double kUsualMs = 1000.0;
constexpr double kGapMs = 10.0;  // a signal not good for this long has a gap (wl_xeyes/validity.py)
constexpr double kSplitNoise = 12.5;  // how long noise makes a round P4 (wl_xeyes/validity.py)

/// The part of the pupil's edge, 0 to 1, that the upper lid hides; 0 if that lid is not seen.
double hidden_part(const Found& f, double mm) {
  const double half = std::hypot(f.axes_px[0] * std::sin(f.angle_rad), f.axes_px[1] * std::cos(f.angle_rad)) / 2 * mm;
  return f.lid_upper_mm < half ? std::acos(std::max(f.lid_upper_mm / half, -1.0)) / std::numbers::pi : 0.0;
}

/// How far inside the pupil's edge, in px, near the edge; to first order.
double inside(const Found& f, const std::array<double, 2>& at) {
  const double c = std::cos(f.angle_rad), s = std::sin(f.angle_rad);
  const double wide = f.axes_px[0] / 2, narrow = f.axes_px[1] / 2;
  const double dx = at[0] - f.pupil[0], dy = at[1] - f.pupil[1];
  const double u = (c * dx + s * dy) / wide, v = (c * dy - s * dx) / narrow;
  const double out = std::hypot(u, v), slope = std::hypot(u / wide, v / narrow);
  return slope > 0 ? (1 - out) * out / slope : narrow;
}


}  // namespace

/// A spot's width without its streak: a streak of length L adds L^2/12 to the spread along it, so half that to the mean.
double width_at_rest(double sigma, double smear) noexcept { return std::sqrt(std::max(sigma * sigma - smear * smear / 24, 0.0)); }

void Judge::Ring::add(double v, std::uint64_t at) noexcept {
  if (count == value.size()) drop_first();
  const std::size_t to = (first + count++) % value.size();
  value[to] = v, pulse[to] = at;
}

void Judge::Ring::drop_first() noexcept {
  first = (first + 1) % value.size();
  --count;
}

Judge::Judge(const Limits& limits, double rate_hz) : limits_(limits), ms_(1000 / rate_hz) {
  if (!(rate_hz >= 1 && rate_hz <= 10'000)) throw std::invalid_argument("1 to 10000 pictures a second");
  for (const double limit : {limits.p4_min_snr, limits.p4_widest_mm, limits.p4_narrowest_mm, limits.p4_longest_mm, limits.p4_worst_misfit, limits.p4_edge_mm,
                             limits.p4_from_p1_mm, limits.p1_widest_mm, limits.p1_worst_misfit, limits.speed_mm_per_ms,
                             limits.lid_drop, limits.lid_drop_ms, limits.covered, limits.blink_ends_ms,
                             limits.blink_longest_ms})
    if (!(limit > 0 && std::isfinite(limit))) throw std::invalid_argument("every limit is above 0");
  if (limits.lid_drop >= 1 || limits.covered >= 1)
    throw std::invalid_argument("lid_drop and covered are parts, under 1");
  if (limits.p4_narrowest_mm >= limits.p4_widest_mm) throw std::invalid_argument("p4_narrowest_mm is under p4_widest_mm");
  if (limits.lid_drop_ms > kUsualMs) throw std::invalid_argument("lid_drop_ms is at most 1000");
  const auto room = [&](Ring& ring, double long_ms, std::size_t more) {
    ring.value.resize(std::max<std::size_t>(1, static_cast<std::size_t>(std::ceil(long_ms / ms_))) + more);
    ring.pulse.resize(ring.value.size());
  };
  room(openings_, kUsualMs, 0);
  room(uppers_, kUsualMs, 0);
  room(recent_, kUsualMs, 2);  // whatever `lid_drop_ms` becomes
  sorted_.resize(openings_.value.size());
}

void Judge::forget() noexcept {
  for (Ring* ring : {&openings_, &uppers_, &recent_}) ring->first = ring->count = 0;
  blinking_ = false;
  began_ = held_ = unclear_ = 0, fell_ = 0;
  fine_ = coarse_ = {}, p4_ = {}, good_ = false;
}

double Judge::middle(const Ring& ring) noexcept {
  if (ring.count == 0) return kNotFound;
  // Full or not, the numbers in use fill the ring from its start: it is only ever emptied whole.
  const auto count = static_cast<std::ptrdiff_t>(ring.count);
  std::copy_n(ring.value.begin(), count, sorted_.begin());
  const auto middle = sorted_.begin() + (count - 1) / 2;
  std::nth_element(sorted_.begin(), middle, sorted_.begin() + count);
  return *middle;
}

live::EyeSample Judge::judge(const Found& found, double um_per_px, std::uint64_t pulse) noexcept {
  if (started_ && pulse <= pulse_) forget();
  started_ = true, pulse_ = pulse;
  const live::EyeSample out = judged(found, um_per_px / 1000, pulse);
  if (std::isfinite(found.p4[0])) p4_ = {true, pulse, found.p4};
  good_ = out.fine_mark == Mark::good || out.coarse_mark == Mark::good;
  return out;
}

live::EyeSample Judge::judged(const Found& found, double mm, std::uint64_t pulse) noexcept {
  const bool has_pupil = std::isfinite(found.pupil[0]);
  const bool has_p1 = std::isfinite(found.p1[0]) && width_at_rest(found.p1_sigma_px, found.p1_smear_px) * mm <= limits_.p1_widest_mm &&
                      found.p1_misfit <= limits_.p1_worst_misfit;
  const double hidden = has_pupil ? hidden_part(found, mm) : 0.0;

  live::EyeSample out;
  out.pupil_mm = static_cast<float>(found.axes_px[0] * mm);
  out.lid_upper_mm = static_cast<float>(found.lid_upper_mm);
  out.lid_lower_mm = static_cast<float>(found.lid_lower_mm);
  const auto floats = [](double x, double y) { return std::array{static_cast<float>(x), static_cast<float>(y)}; };
  const bool holds = blink(found, has_pupil, hidden, pulse), has_p4 = p4_holds(found, has_pupil, mm);
  if (holds) {
    out.fine_mark = out.coarse_mark = Mark::blink;
    if (!clear_of_the_lid(found, mm)) unclear_ = pulse;
    const bool clear = ms_since(unclear_, pulse) >= limits_.blink_ends_ms;
    if (clear && has_p1 && has_p4) {
      // Welfare item 3. A lid that rests over part of the pupil: the fine signal is kept while P1 and P4 are clearly seen,
      // and the coarse one, whose pupil the lid hides, is marked lost (the PI, 2026-12-21; XY-020).
      const std::array fine{found.p1[0] - found.p4[0], found.p1[1] - found.p4[1]};
      if (believed(fine, fine_, mm, pulse) == Mark::good) {
        out.p1 = floats(found.p1[0], found.p1[1]);
        out.fine_mark = Mark::good, out.coarse_mark = Mark::pupil_lost;
        out.fine = floats(fine[0], fine[1]);
        out.fine_confidence = static_cast<float>(1 - limits_.p4_min_snr * found.noise_dn / found.p4_height);
      }
    }
    return out;
  }
  if (!has_p1) {
    out.fine_mark = out.coarse_mark = Mark::p1_lost;
    return out;
  }
  out.p1 = floats(found.p1[0], found.p1[1]);
  out.fine_mark = Mark::p4_lost, out.coarse_mark = Mark::pupil_lost;
  if (has_p4) {
    const std::array fine{found.p1[0] - found.p4[0], found.p1[1] - found.p4[1]};
    out.fine_mark = believed(fine, fine_, mm, pulse);
    if (out.fine_mark == Mark::good) {
      out.fine = floats(fine[0], fine[1]);
      out.fine_confidence = static_cast<float>(1 - limits_.p4_min_snr * found.noise_dn / found.p4_height);
    }
  }
  if (has_pupil) {
    const std::array coarse{found.pupil[0] - found.p1[0], found.pupil[1] - found.p1[1]};
    out.coarse_mark = believed(coarse, coarse_, mm, pulse);
    if (out.coarse_mark == Mark::good) {
      out.coarse = floats(coarse[0], coarse[1]);
      out.coarse_confidence = static_cast<float>(1 - hidden);
    }
  }
  return out;
}

bool Judge::blink(const Found& found, bool has_pupil, double hidden, std::uint64_t pulse) noexcept {
  const double opening = found.lid_upper_mm - found.lid_lower_mm;  // NaN unless both are seen
  const double usually = middle(openings_), usual_upper = middle(uppers_);
  while (recent_.count > 0 && ms_since(recent_.pulse[recent_.first], pulse) > limits_.lid_drop_ms) recent_.drop_first();
  double widest = kNotFound;
  for (std::size_t k = 0; k < recent_.count; ++k)
    widest = std::fmax(widest, recent_.value[(recent_.first + k) % recent_.value.size()]);
  if (std::isfinite(opening)) recent_.add(opening, pulse);

  bool holds = hidden >= limits_.covered;
  const bool dropped = widest - opening >= limits_.lid_drop * usually;  // false beside a NaN
  if (dropped) unclear_ = pulse;
  fell_ = std::isfinite(widest - opening) ? std::max(widest - opening, 0.0) : 0.0;
  if (!blinking_) {
    holds = holds || dropped;
    if (holds) blinking_ = true, began_ = unclear_ = pulse;  // a blink until it is seen to rest
  } else if (ms_since(began_, pulse) <= limits_.blink_longest_ms) {
    const double part = 1 - limits_.lid_drop;
    const bool open = std::isfinite(opening) && std::isfinite(usually) ? opening >= part * usually
                      : std::isfinite(usual_upper)                     ? found.lid_upper_mm >= part * usual_upper
                                                                       : has_pupil;
    holds = holds || !open;
  }
  if (holds) {
    held_ = pulse;
  } else if (blinking_ && ms_since(held_, pulse) >= limits_.blink_ends_ms) {
    blinking_ = false;
    if (ms_since(began_, pulse) > limits_.blink_longest_ms)
      openings_.first = openings_.count = uppers_.first = uppers_.count = 0;
  }
  if (!blinking_ && std::isfinite(opening)) openings_.add(opening, pulse);
  if (!blinking_ && std::isfinite(found.lid_upper_mm)) uppers_.add(found.lid_upper_mm, pulse);
  return blinking_;
}

/// Whether the upper lid is above the pupil's middle and `p4_edge_mm` or more above P4, and would be if it fell as far again
/// as in the last `lid_drop_ms`; false where the lid or P4 is not seen.
bool Judge::clear_of_the_lid(const Found& found, double mm) const noexcept {
  return found.lid_upper_mm > 0 && found.lid_upper_mm - (found.pupil[1] - found.p4[1]) * mm - fell_ >= limits_.p4_edge_mm;
}

/// Whether P4 is too long to be one spot, and did not move so far since the last picture that this is why (wl_xeyes/validity.py).
bool Judge::split(const Found& found, double mm) const noexcept {
  const double noise = kSplitNoise * found.p4_sigma_px * found.noise_dn / found.p4_height, long_px = limits_.p4_longest_mm / mm;
  if (!(found.p4_stretch_px * found.p4_stretch_px > long_px * long_px + noise) || !p4_.known) return false;
  return std::hypot(found.p4[0] - p4_.at[0], found.p4[1] - p4_.at[1]) < std::sqrt(3.0) * found.p4_stretch_px;
}

bool Judge::p4_holds(const Found& found, bool has_pupil, double mm) const noexcept {
  const double wide = width_at_rest(found.p4_sigma_px, found.p4_smear_px) * mm;
  return std::isfinite(found.p4[0]) && found.p4_height >= limits_.p4_min_snr * found.noise_dn &&
         limits_.p4_narrowest_mm <= wide && wide <= limits_.p4_widest_mm &&
         found.p4_misfit <= limits_.p4_worst_misfit && !split(found, mm) &&
         std::hypot(found.p1[0] - found.p4[0], found.p1[1] - found.p4[1]) * mm >= limits_.p4_from_p1_mm &&
         (!has_pupil || inside(found, found.p4) * mm >= limits_.p4_edge_mm);
}

/// Good if no farther from where it was last good than an eye can have moved since. After a gap that is almost anywhere, so there one value
/// alone is not believed: the next must agree with it, less than `kGapMs` later. So images that keep coming farther apart than that give no
/// signal (the PI, 2026-12-24). Nor does the very first of all bind the next (wl_xeyes/validity.py, `_believed`).
Mark Judge::believed(const std::array<double, 2>& now, Trail& trail, double mm, std::uint64_t pulse) const noexcept {
  const auto reached = [&](const Last& at) {
    return std::hypot(now[0] - at.at[0], now[1] - at.at[1]) * mm <= limits_.speed_mm_per_ms * ms_since(at.pulse, pulse);
  };
  const auto long_ago = [&](const Last& at) { return pulse - at.pulse > 1 && ms_since(at.pulse, pulse) >= kGapMs; };
  const Last here{true, pulse, now};
  if (!trail.at.known) {
    trail.at = here;
    return Mark::good;
  }
  if (!reached(trail.at)) {
    trail.waits = here;  // those refused may agree with each other, so that the first one in reach is good
    if (!trail.sure) trail.at = here;  // one of the first two is wrong, and nothing says which
    return Mark::not_believable;
  }
  if (long_ago(trail.at) && (!trail.waits.known || long_ago(trail.waits) || !reached(trail.waits))) {
    trail.waits = here;
    return Mark::not_believable;
  }
  trail = {here, {}, true};
  return Mark::good;
}

std::vector<std::uint8_t> pad(std::span<const Mark> marks, double rate_hz, double before_ms, double after_ms) {
  const auto samples = [&](double ms) { return static_cast<std::ptrdiff_t>(std::ceil(ms * rate_hz / 1000 - 1e-9)); };
  const std::ptrdiff_t before = samples(before_ms), after = samples(after_ms), size = std::ssize(marks);
  std::vector<std::uint8_t> out(marks.size(), 0);
  std::ptrdiff_t done = 0;  // marked up to here, so each is written once
  for (std::ptrdiff_t k = 0; k < size; ++k) {
    if (marks[static_cast<std::size_t>(k)] != Mark::blink) continue;
    const std::ptrdiff_t from = std::max(done, k - before), to = std::min(size, k + after + 1);
    if (from < to) std::fill(out.begin() + from, out.begin() + to, std::uint8_t{1});
    done = std::max(done, to);
  }
  return out;
}

}  // namespace xeyes
