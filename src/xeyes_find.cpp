// xeyes-find: pictures in, what was found in each out. For tests, for measuring speed, and to try
// settings on a file of pictures; a session does not use it.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <functional>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "xeyes/finder.hpp"
#include "xeyes/validity.hpp"

namespace {

constexpr const char* kUsage =
    "xeyes-find --width W --height H --um-per-px U [--settings FILE] [--rate-hz R] [--alone] [--time PASSES]\n"
    "           < pictures > rows.csv\n"
    "xeyes-find [--settings FILE] --print-settings\n"
    "\n"
    "Pictures are 8-bit, W x H bytes each, one after another. One row each comes out, after a row of names.\n"
    "--settings   lines of `name = number`, or `name = [numbers]`; what it leaves out keeps its default\n"
    "--rate-hz    also judge each picture, as pictures 0, 1, 2... of one eye at this rate\n"
    "--alone      each picture as the first ever seen: nothing carried over from the one before\n"
    "--time       instead, go through the pictures this many times and print the nanoseconds each took\n";

/// Every setting by name, as numbers.
using Fields = std::map<std::string, std::vector<std::function<double(const double*)>>>;

struct All {
  xeyes::Settings find;
  xeyes::Limits judge;
};

/// Reads a setting when given nothing, and writes it when given a number.
template <class T>
std::function<double(const double*)> field(T& at) {
  return [&at](const double* to) {
    if (to) {
      at = static_cast<T>(*to);
      if (static_cast<double>(at) != *to) throw std::invalid_argument("not a whole number");
    }
    return static_cast<double>(at);
  };
}

Fields fields(All& all) {
  auto& [s, l] = all;
  Fields out{
      {"shrink", {field(s.shrink)}},
      {"p4_search_mm", {field(s.p4_search_mm)}},
      {"p4_patch_mm", {field(s.p4_patch_mm)}},
      {"p1_reach_mm", {field(s.p1_reach_mm)}},
      {"p4_model", {}},
      {"fit_steps", {field(s.fit_steps)}},
      {"pupil_rays", {field(s.pupil_rays)}},
      {"p1_patch_mm", {field(s.p1_patch_mm)}},
      {"full_dn", {field(s.full_dn)}},
      {"p1_full_mm", {field(s.p1_full_mm[0]), field(s.p1_full_mm[1])}},
      {"spot_sigma_mm", {field(s.spot_sigma_mm)}},
      {"pupil_mm", {field(s.pupil_mm[0]), field(s.pupil_mm[1])}},
      {"edge_miss_mm", {field(s.edge_miss_mm)}},
      {"edge_part", {field(s.edge_part)}},
      {"p4_min_snr", {field(l.p4_min_snr)}},
      {"p4_widest_mm", {field(l.p4_widest_mm)}},
      {"p4_worst_misfit", {field(l.p4_worst_misfit)}},
      {"p4_edge_mm", {field(l.p4_edge_mm)}},
      {"p4_from_p1_mm", {field(l.p4_from_p1_mm)}},
      {"p1_widest_mm", {field(l.p1_widest_mm)}},
      {"p1_worst_misfit", {field(l.p1_worst_misfit)}},
      {"speed_mm_per_ms", {field(l.speed_mm_per_ms)}},
      {"lid_drop", {field(l.lid_drop)}},
      {"lid_drop_ms", {field(l.lid_drop_ms)}},
      {"covered", {field(l.covered)}},
      {"blink_ends_ms", {field(l.blink_ends_ms)}},
      {"blink_longest_ms", {field(l.blink_longest_ms)}},
  };
  for (double& one : s.p4_model) out["p4_model"].push_back(field(one));
  return out;
}

double number(const std::string& text) {
  std::size_t read = 0;
  const double value = std::stod(text, &read);
  if (text.find_first_not_of(" \t\r", read) != std::string::npos) throw std::invalid_argument("not a number: " + text);
  return value;
}

void load(const std::string& path, All& all) {
  std::ifstream in(path);
  if (!in) throw std::invalid_argument("cannot read " + path);
  const Fields known = fields(all);
  std::string line;
  for (int at = 1; std::getline(in, line); ++at) {
    line = line.substr(0, line.find('#'));
    if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
    try {
      const std::size_t equals = line.find('=');
      if (equals == std::string::npos) throw std::invalid_argument("no `=`");
      const std::size_t from = line.find_first_not_of(" \t");
      const std::string name = line.substr(from, line.find_last_not_of(" \t", equals - 1) + 1 - from);
      const auto found = known.find(name);
      if (found == known.end()) throw std::invalid_argument("no setting called " + name);
      std::string rest = line.substr(equals + 1);
      for (char& c : rest)
        if (c == '[' || c == ']') c = ' ';
      std::vector<double> values;
      for (std::size_t start = 0; start <= rest.size();) {
        const std::size_t comma = std::min(rest.find(',', start), rest.size());
        values.push_back(number(rest.substr(start, comma - start)));
        start = comma + 1;
      }
      if (values.size() != found->second.size()) throw std::invalid_argument("the wrong count of numbers");
      for (std::size_t k = 0; k < values.size(); ++k) found->second[k](&values[k]);
    } catch (const std::exception& e) {
      throw std::invalid_argument(path + " line " + std::to_string(at) + ": " + e.what());
    }
  }
}

void print_settings(All& all) {
  for (const auto& [name, parts] : fields(all)) {
    std::printf("%s = %s", name.c_str(), parts.size() > 1 ? "[" : "");
    for (std::size_t k = 0; k < parts.size(); ++k) std::printf("%s%.17g", k ? ", " : "", parts[k](nullptr));
    std::printf("%s\n", parts.size() > 1 ? "]" : "");
  }
}

void print_row(const xeyes::Found& f, const xeyes::live::EyeSample* e) {
  for (const double v : {f.pupil[0], f.pupil[1], f.axes_px[0], f.axes_px[1], f.angle_rad}) std::printf("%.17g,", v);
  std::printf("%d", f.rays_used);
  for (const double v : {f.p1[0], f.p1[1], f.p1_height, f.p1_sigma_px, f.p1_misfit, f.p4[0], f.p4[1], f.p4_height,
                         f.p4_sigma_px, f.p4_misfit, f.noise_dn, f.lid_upper_mm, f.lid_lower_mm})
    std::printf(",%.17g", v);
  if (e) {
    std::printf(",%d,%d", static_cast<int>(e->fine_mark), static_cast<int>(e->coarse_mark));
    for (const float v : {e->fine[0], e->fine[1], e->coarse[0], e->coarse[1], e->fine_confidence, e->coarse_confidence,
                          e->pupil_mm})
      std::printf(",%.9g", v);
  }
  std::putchar('\n');
}

constexpr const char* kNames =
    "pupil_x,pupil_y,long_px,short_px,angle_rad,rays_used,p1_x,p1_y,p1_height,p1_sigma_px,p1_misfit,p4_x,p4_y,"
    "p4_height,p4_sigma_px,p4_misfit,noise_dn,lid_upper_mm,lid_lower_mm";
constexpr const char* kJudged =
    ",fine_mark,coarse_mark,fine_x,fine_y,coarse_x,coarse_y,fine_confidence,coarse_confidence,pupil_mm";

int run(std::span<char*> args) {
  std::map<std::string, std::string> given;
  bool print = false, alone = false;
  for (std::size_t k = 1; k < args.size(); ++k) {
    const std::string name = args[k];
    if (name == "--print-settings") {
      print = true;
    } else if (name == "--alone") {
      alone = true;
    } else if ((name == "--width" || name == "--height" || name == "--um-per-px" || name == "--settings" ||
                name == "--rate-hz" || name == "--time") &&
               k + 1 < args.size()) {
      given[name] = args[++k];
    } else {
      std::fputs(kUsage, stderr);
      return 2;
    }
  }
  All all;
  if (given.contains("--settings")) load(given["--settings"], all);
  if (print) {
    print_settings(all);
    return 0;
  }
  if (!given.contains("--width") || !given.contains("--height") || !given.contains("--um-per-px")) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  const int width = std::stoi(given["--width"]), height = std::stoi(given["--height"]);
  const double um = number(given["--um-per-px"]);
  const bool timing = given.contains("--time"), judging = given.contains("--rate-hz") || timing;
  const auto new_finder = [&] { return xeyes::Finder(all.find, width, height, static_cast<float>(um)); };
  const auto new_judge = [&] {
    return xeyes::Judge(all.judge, given.contains("--rate-hz") ? number(given["--rate-hz"]) : 1000.0);
  };
  xeyes::Finder finder = new_finder();
  xeyes::Judge judge = new_judge();
  std::vector<std::uint8_t> image(static_cast<std::size_t>(width) * height);

  if (timing) {
    std::vector<std::vector<std::uint8_t>> pictures;
    while (std::fread(image.data(), 1, image.size(), stdin) == image.size()) pictures.push_back(image);
    std::vector<std::int64_t> took(pictures.size() * std::stoul(given["--time"]));
    for (std::size_t k = 0; k < took.size(); ++k) {
      const auto start = std::chrono::steady_clock::now();
      judge.judge(finder.find(pictures[k % pictures.size()]), um, k);
      took[k] = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
    }
    std::puts("ns");
    for (const std::int64_t ns : took) std::printf("%lld\n", static_cast<long long>(ns));
    return 0;
  }

  std::printf("%s%s\n", kNames, judging ? kJudged : "");
  std::size_t got = 0;
  for (std::uint64_t k = 0; (got = std::fread(image.data(), 1, image.size(), stdin)) == image.size(); ++k) {
    if (alone) finder = new_finder(), judge = new_judge();
    const xeyes::Found found = finder.find(image);
    if (judging) {
      const auto sample = judge.judge(found, um, k);
      print_row(found, &sample);
    } else {
      print_row(found, nullptr);
    }
  }
  if (got != 0) throw std::invalid_argument("the last picture is cut short");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(std::span(argv, static_cast<std::size_t>(argc)));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "xeyes-find: %s\n", e.what());
    return 1;
  }
}
