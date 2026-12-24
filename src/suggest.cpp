#include "xgaze/suggest.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>

#include "setting_names.hpp"

namespace xgaze {
namespace {

constexpr std::size_t kEnough = 20;      // images with an eye, to say anything
constexpr double kWideSearchMm = 0.80;   // how far from its place P4 is looked for while learning
constexpr double kSureSnr = 8.0;         // a P4 to learn from
constexpr double kLeastSearchMm = 0.25;  // gazes the images did not show still have to be found
constexpr double kLeastSnr = 6.0;        // the finder itself believes no dimmer one
constexpr double kWorthIt = 0.5;         // percent: less is chance

struct Both {
  Settings find;
  Limits judge;
};

struct Looked {
  std::vector<Found> found;  // every image's
  std::size_t open = 0, good = 0;
  double percent() const { return open == 0 ? kNotFound : 100.0 * static_cast<double>(good) / static_cast<double>(open); }
};

Looked look(std::span<const std::vector<std::uint8_t>> images, const CameraFacts& camera, double per_second, const Both& with) {
  Finder finder(with.find, static_cast<int>(camera.width), static_cast<int>(camera.height), static_cast<float>(camera.um_per_px));
  Judge judge(with.judge, per_second);
  Looked out;
  for (std::size_t k = 0; k < images.size(); ++k) {
    out.found.push_back(finder.find(images[k], judge.p1_held(k)));
    const Found& f = out.found.back();
    const live::EyeSample said = judge.judge(f, camera.um_per_px, k);
    // Not open, or a lid at rest over part of the pupil (validity.hpp): no settings would bring coarse back.
    if (said.fine_mark == live::Mark::blink || said.coarse_mark == live::Mark::pupil_lost || !std::isfinite(f.pupil[0])) continue;
    ++out.open;
    out.good += said.fine_mark == live::Mark::good && said.coarse_mark == live::Mark::good;
  }
  return out;
}

/// The value that this part of them do not pass; NaN of none.
double quantile(std::vector<double> values, double part) {
  std::erase_if(values, [](double v) { return !std::isfinite(v); });
  if (values.empty()) return kNotFound;
  const auto at = values.begin() + static_cast<std::ptrdiff_t>(std::floor(part * static_cast<double>(values.size() - 1) + 0.5));
  std::nth_element(values.begin(), at, values.end());
  return *at;
}

template <class F>
std::vector<double> each(std::span<const Found> found, F of) {
  std::vector<double> out;
  for (const Found& f : found) out.push_back(of(f));
  return out;
}

double snr(const Found& f) { return f.p4_height / f.noise_dn; }
double pupil_mm(const Found& f, double um) { return f.axes_px[0] * um / 1000; }

EyeNumbers numbers(const Looked& looked, double um) {
  const std::vector<Found>& found = looked.found;
  EyeNumbers out;
  out.images = found.size(), out.open = looked.open, out.good_percent = looked.percent();
  out.noise_dn = quantile(each(found, [](const Found& f) { return f.noise_dn; }), 0.5);
  out.p1_dn = quantile(each(found, [](const Found& f) { return f.p1_height; }), 0.5);
  out.p4_dn = quantile(each(found, [](const Found& f) { return f.p4_height; }), 0.5);
  out.p4_snr = quantile(each(found, snr), 0.5);
  out.p4_dimmest_snr = quantile(each(found, snr), 0.05);
  out.p4_width_um = quantile(each(found, [&](const Found& f) { return f.p4_sigma_px * um; }), 0.5);
  const auto pupils = each(found, [&](const Found& f) { return pupil_mm(f, um); });
  out.pupil_mm = quantile(pupils, 0.5), out.pupil_least_mm = quantile(pupils, 0.02), out.pupil_most_mm = quantile(pupils, 0.98);
  return out;
}

/// How far, mm, P4 lies from where this model puts it.
std::array<double, 2> beside(const Found& f, const std::array<double, 6>& m, double um) {
  const double u = (f.p1[0] - f.pupil[0]) * um / 1000, v = (f.p1[1] - f.pupil[1]) * um / 1000;
  return {(f.p4[0] - f.pupil[0]) * um / 1000 - (m[0] + m[1] * u + m[2] * v), (f.p4[1] - f.pupil[1]) * um / 1000 - (m[3] + m[4] * u + m[5] * v)};
}
double off(const Found& f, const std::array<double, 6>& m, double um) {
  const auto [x, y] = beside(f, m, um);
  return std::hypot(x, y);
}

struct Place {
  std::array<double, 6> model;
  bool moved_only = false;  // the eye looked to too few places to learn how P4 goes along
  double far_mm = 0;        // what 99 of 100 stay within
  std::size_t from = 0;     // images
};

/// Where this animal's P4 lies. Twice, the second time without what lay far off the first: another reflection.
std::optional<Place> place_of(std::vector<Found> found, const std::array<double, 6>& now, double um) {
  std::erase_if(found, [](const Found& f) { return !(std::isfinite(f.pupil[0]) && std::isfinite(f.p1[0]) && snr(f) >= kSureSnr); });
  if (found.size() < kEnough) return std::nullopt;
  std::optional<Place> out;
  for (int turn = 0; turn < 2; ++turn) {
    Place place;
    if (const auto learned = learn_p4_model(found, um)) {
      place.model = *learned;
    } else {
      place.model = now, place.moved_only = true;
      place.model[0] += quantile(each(found, [&](const Found& f) { return beside(f, now, um)[0]; }), 0.5);
      place.model[3] += quantile(each(found, [&](const Found& f) { return beside(f, now, um)[1]; }), 0.5);
    }
    const double usual = quantile(each(found, [&](const Found& f) { return off(f, place.model, um); }), 0.5);
    std::erase_if(found, [&](const Found& f) { return off(f, place.model, um) > std::max(0.06, 4 * usual); });
    if (found.size() < kEnough) return std::nullopt;
    place.far_mm = quantile(each(found, [&](const Found& f) { return off(f, place.model, um); }), 0.99);
    place.from = found.size();
    out = place;
  }
  for (double& one : out->model) one = std::round(one * 1000) / 1000;
  return out;
}

std::string words(const char* format, auto... values) {
  std::array<char, 240> text;
  std::snprintf(text.data(), text.size(), format, values...);
  return text.data();
}

double up(double value, double step) { return std::ceil(value / step - 1e-9) * step; }
double down(double value, double step) { return std::floor(value / step + 1e-9) * step; }
double tidy(double value) { return std::round(value * 1e6) / 1e6; }

}  // namespace

Suggestion suggest(std::span<const std::vector<std::uint8_t>> images, const CameraFacts& camera, double per_second,
                   const Settings& find, const Limits& judge) {
  const double um = camera.um_per_px;
  const Both was{find, judge};
  Suggestion out;
  const Looked before = look(images, camera, per_second, was);
  out.now = numbers(before, um);
  if (images.size() < kEnough) {
    out.why = words("only %zu images came: too few to say anything", images.size());
    return out;
  }

  // With pupils of every size and P4 looked for widely. Where the settings in use show no pupil, with the starting ones.
  Both is = was;
  Both wide = was;
  wide.find.pupil_mm = {std::min(1.0, find.pupil_mm[0]), std::max(10.0, find.pupil_mm[1])};
  wide.find.p4_search_mm = std::max(kWideSearchMm, find.p4_search_mm);
  Looked seen = look(images, camera, per_second, wide);
  if (seen.open < kEnough) {
    Both start;
    start.find.pupil_mm = wide.find.pupil_mm, start.find.p4_search_mm = wide.find.p4_search_mm;
    if (Looked other = look(images, camera, per_second, start); other.open > seen.open) seen = std::move(other), is = wide = start;
    is.find.pupil_mm = was.find.pupil_mm, is.find.p4_search_mm = was.find.p4_search_mm;
  }
  if (seen.open < kEnough) {
    out.why = words("a pupil was seen in only %zu of %zu images. Is the eye in view and open, and the lamp on?", seen.open, images.size());
    return out;
  }
  const EyeNumbers n = numbers(seen, um);

  std::vector<std::pair<std::string, std::string>> why;  // by setting
  // Room for the pupil to grow and shrink by a third beyond what was seen.
  const double least = std::max(0.5, down(n.pupil_least_mm * 0.7, 0.1)), most = std::min(12.0, up(n.pupil_most_mm * 1.35, 0.1));
  if (least < is.find.pupil_mm[0] || most > is.find.pupil_mm[1]) {
    is.find.pupil_mm = {tidy(std::min(least, is.find.pupil_mm[0])), tidy(std::max(most, is.find.pupil_mm[1]))};
    why.emplace_back("pupil_mm", words("the pupil was %.1f to %.1f mm wide, and needs room to grow and shrink", n.pupil_least_mm, n.pupil_most_mm));
  }
  // Looked for again from where it was found: the first look may have met another reflection first.
  auto place = place_of(seen.found, is.find.p4_model, um);
  if (place) {
    wide.find.p4_model = place->model;
    if (Looked again = look(images, camera, per_second, wide); again.open >= kEnough) {
      if (auto better = place_of(again.found, place->model, um)) place = better, seen = std::move(again);
    }
  }
  if (place) {
    // Both as they are in use and as learned: how far off is P4 from where it is looked for?
    const double far_now = quantile(each(seen.found, [&](const Found& f) { return off(f, is.find.p4_model, um); }), 0.5);
    if (far_now > 0.03) {
      is.find.p4_model = place->model;
      why.emplace_back("p4_model", place->moved_only
          ? words("the fine reflection (P4) lay %.2f mm from where it is looked for, in %zu images. The eye looked to too few places to "
                  "learn how it moves along, so only its place is corrected", far_now, place->from)
          : words("the fine reflection (P4) lay %.2f mm from where it is looked for. Learned from %zu images of this eye", far_now, place->from));
    }
    const double search = tidy(std::clamp(up(2 * place->far_mm + 0.05, 0.01), kLeastSearchMm, kWideSearchMm));
    const double far = quantile(each(seen.found, [&](const Found& f) { return off(f, is.find.p4_model, um); }), 0.99);
    if (search > is.find.p4_search_mm || is.find.p4_search_mm > 2 * search) {
      is.find.p4_search_mm = search;
      why.emplace_back("p4_search_mm", words("in 99 of 100 images it was within %.2f mm of its place", far));
    }
    const double dimmest = quantile(each(seen.found, snr), 0.05), widest = quantile(each(seen.found, [&](const Found& f) { return f.p4_sigma_px * um / 1000; }), 0.95);
    const double misfit = quantile(each(seen.found, [](const Found& f) { return f.p4_misfit; }), 0.95);
    if (dimmest < 2 * is.judge.p4_min_snr) {
      const double limit = std::max(kLeastSnr, down(dimmest / 2, 0.5));
      if (limit < is.judge.p4_min_snr) {
        is.judge.p4_min_snr = limit;
        why.emplace_back("p4_min_snr", words("it is dim here: 19 of 20 images have it at %.0f times the noise or more. More light would be better than a lower limit", dimmest));
      }
    }
    if (1.4 * widest > is.judge.p4_widest_mm) {
      is.judge.p4_widest_mm = tidy(std::min(0.12, up(1.4 * widest, 0.002)));
      why.emplace_back("p4_widest_mm", words("it was up to %.3f mm wide. Sharper focus would be better than a wider limit", widest));
    }
    if (1.3 * misfit > is.judge.p4_worst_misfit) {
      is.judge.p4_worst_misfit = tidy(std::min(6.0, up(1.3 * misfit, 0.1)));
      why.emplace_back("p4_worst_misfit", words("it fitted a round spot only to %.1f times the noise", misfit));
    }
  }
  const Looked after = look(images, camera, per_second, is);
  out.good_percent = after.percent();
  // Counted against every image either one saw open: settings that lose the pupil lose images, and must not look better for it.
  const double all = static_cast<double>(std::max({before.open, after.open, seen.open}));
  const double had = 100 * static_cast<double>(before.good) / all, has = 100 * static_cast<double>(after.good) / all;
  if (why.empty() || has < had + kWorthIt) {
    out.why = words(had >= 90 ? "the settings in use measure the eye in %.0f%% of open images, and nothing better was found"
                              : "no better settings were found, and the eye is measured in only %.0f%% of open images", had);
    out.good_percent = before.percent();
    return out;
  }
  if (!place) out.why = "the fine reflection (P4) was seen in too few images to learn its place. ";
  out.why += words("the eye is measured in %.0f%% of open images with these, and in %.0f%% with the settings in use", has, had);
  Both from = was;
  const auto names_was = setting_names(from.find, from.judge), names_is = setting_names(is.find, is.judge);
  for (const auto& [name, numbers_is] : names_is) {
    SuggestedSetting one{name, {}, {}, "one of the starting settings, with which this eye was found"};
    for (const Number& number : names_was.at(name)) one.was.push_back(number(nullptr));
    for (const Number& number : numbers_is) one.is.push_back(number(nullptr));
    for (const auto& [of, reason] : why) {
      if (of == name) one.why = reason;
    }
    if (one.is != one.was) out.settings.push_back(std::move(one));
  }
  return out;
}

}  // namespace xgaze
