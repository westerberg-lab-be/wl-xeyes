// xgaze-find: pictures in, what was found in each out. For tests, for measuring speed, and to try
// settings on a file of pictures; a session does not use it.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iostream>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "setting_names.hpp"
#include "xgaze/suggest.hpp"
#include "xgaze/finder.hpp"
#include "xgaze/validity.hpp"

namespace {

constexpr const char* kUsage =
    "xgaze-find --width W --height H --um-per-px U [--settings FILE] [--rate-hz R] [--alone] [--time PASSES]\n"
    "           < pictures > rows.csv\n"
    "xgaze-find --um-per-px U --rate-hz R --judge [--settings FILE] < findings > rows.csv\n"
    "xgaze-find [--settings FILE] --print-settings\n"
    "xgaze-find --width W --height H --um-per-px U --rate-hz R --suggest [--settings FILE] < pictures > settings\n"
    "\n"
    "Pictures are 8-bit, W x H bytes each, one after another. One row each comes out, after a row of names.\n"
    "--settings   lines of `name = number`, or `name = [numbers]`; what it leaves out keeps its default\n"
    "--rate-hz    also judge each picture, as pictures 0, 1, 2... of one eye at this rate\n"
    "--alone      each picture as the first ever seen: nothing carried over from the one before\n"
    "--judge      instead, only judge: each line in is a pulse and then what was found, the numbers of a row in its order\n"
    "--time       instead, go through the pictures this many times and print the nanoseconds each took\n"
    "--suggest    instead, all the settings as they are suggested from these pictures, with the reasons as comments\n";

struct All {
  xgaze::Settings find;
  xgaze::Limits judge;
};

double number(const std::string& text) {
  std::size_t read = 0;
  const double value = std::stod(text, &read);
  if (text.find_first_not_of(" \t\r", read) != std::string::npos) throw std::invalid_argument("not a number: " + text);
  return value;
}

void load(const std::string& path, All& all) {
  std::ifstream in(path);
  if (!in) throw std::invalid_argument("cannot read " + path);
  const auto known = xgaze::setting_names(all.find, all.judge);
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
  for (const auto& [name, parts] : xgaze::setting_names(all.find, all.judge)) {
    std::printf("%s = %s", name.c_str(), parts.size() > 1 ? "[" : "");
    for (std::size_t k = 0; k < parts.size(); ++k) std::printf("%s%.17g", k ? ", " : "", parts[k](nullptr));
    std::printf("%s\n", parts.size() > 1 ? "]" : "");
  }
}

void print_row(const xgaze::Found& f, const xgaze::live::EyeSample* e) {
  for (const double v : {f.pupil[0], f.pupil[1], f.axes_px[0], f.axes_px[1], f.angle_rad}) std::printf("%.17g,", v);
  std::printf("%d", f.rays_used);
  for (const double v : {f.p1[0], f.p1[1], f.p1_height, f.p1_sigma_px, f.p1_misfit, f.p4[0], f.p4[1], f.p4_height,
                         f.p4_sigma_px, f.p4_misfit, f.noise_dn, f.lid_upper_mm, f.lid_lower_mm, f.p1_smear_px, f.p4_smear_px, f.p4_stretch_px})
    std::printf(",%.17g", v);
  std::printf(",%d,%d,%d", f.p1_dim, f.p1_two, f.p1_too_dim);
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
    "p4_height,p4_sigma_px,p4_misfit,noise_dn,lid_upper_mm,lid_lower_mm,p1_smear_px,p4_smear_px,p4_stretch_px,p1_dim,p1_two,p1_too_dim";
constexpr const char* kJudged =
    ",fine_mark,coarse_mark,fine_x,fine_y,coarse_x,coarse_y,fine_confidence,coarse_confidence,pupil_mm";

/// Findings that no picture need have given, for the judge alone.
int judge_lines(xgaze::Judge judge, double um) {
  std::printf("%s%s\n", kNames, kJudged);
  std::string line;
  while (std::getline(std::cin, line)) {
    std::vector<double> v;
    for (std::size_t start = 0; start <= line.size();) {
      const std::size_t comma = std::min(line.find(',', start), line.size());
      v.push_back(number(line.substr(start, comma - start)));
      start = comma + 1;
    }
    if (v.size() != 25) throw std::invalid_argument("a line needs 25 numbers: " + line);
    xgaze::Found f;
    f.pupil = {v[1], v[2]}, f.axes_px = {v[3], v[4]}, f.angle_rad = v[5], f.rays_used = static_cast<int>(v[6]);
    f.p1 = {v[7], v[8]}, f.p1_height = v[9], f.p1_sigma_px = v[10], f.p1_misfit = v[11];
    f.p4 = {v[12], v[13]}, f.p4_height = v[14], f.p4_sigma_px = v[15], f.p4_misfit = v[16];
    f.noise_dn = v[17], f.lid_upper_mm = v[18], f.lid_lower_mm = v[19];
    f.p1_smear_px = v[20], f.p4_smear_px = v[21], f.p4_stretch_px = v[22], f.p1_dim = v[23] != 0, f.p1_two = v[24] != 0;
    const auto sample = judge.judge(f, um, static_cast<std::uint64_t>(v[0]));
    print_row(f, &sample);
  }
  return 0;
}

int run(std::span<char*> args) {
  std::map<std::string, std::string> given;
  bool print = false, alone = false, suggest = false, only_judge = false;
  for (std::size_t k = 1; k < args.size(); ++k) {
    const std::string name = args[k];
    if (name == "--print-settings") {
      print = true;
    } else if (name == "--alone") {
      alone = true;
    } else if (name == "--judge") {
      only_judge = true;
    } else if (name == "--suggest") {
      suggest = true;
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
  if (only_judge && given.contains("--um-per-px") && given.contains("--rate-hz"))
    return judge_lines(xgaze::Judge(all.judge, number(given["--rate-hz"])), number(given["--um-per-px"]));
  if (!given.contains("--width") || !given.contains("--height") || !given.contains("--um-per-px")) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  const int width = std::stoi(given["--width"]), height = std::stoi(given["--height"]);
  const double um = number(given["--um-per-px"]);
  const bool timing = given.contains("--time"), judging = given.contains("--rate-hz") || timing;
  const auto new_finder = [&] { return xgaze::Finder(all.find, width, height, static_cast<float>(um)); };
  const auto new_judge = [&] {
    return xgaze::Judge(all.judge, given.contains("--rate-hz") ? number(given["--rate-hz"]) : 1000.0);
  };
  xgaze::Finder finder = new_finder();
  xgaze::Judge judge = new_judge();
  std::vector<std::uint8_t> image(static_cast<std::size_t>(width) * height);

  if (suggest) {
    if (!given.contains("--rate-hz")) throw std::invalid_argument("--suggest needs --rate-hz");
    std::vector<std::vector<std::uint8_t>> pictures;
    while (std::fread(image.data(), 1, image.size(), stdin) == image.size()) pictures.push_back(image);
    xgaze::CameraFacts camera{};
    camera.width = width, camera.height = height, camera.um_per_px = um;
    const xgaze::Suggestion said = xgaze::suggest(pictures, camera, number(given["--rate-hz"]), all.find, all.judge);
    std::printf("# %s\n", said.why.c_str());
    const auto known = xgaze::setting_names(all.find, all.judge);
    for (const auto& one : said.settings) {
      std::printf("# %s: %s\n", one.name.c_str(), one.why.c_str());
      for (std::size_t k = 0; k < one.is.size(); ++k) known.at(one.name)[k](&one.is[k]);
    }
    print_settings(all);
    return 0;
  }

  if (timing) {
    std::vector<std::vector<std::uint8_t>> pictures;
    while (std::fread(image.data(), 1, image.size(), stdin) == image.size()) pictures.push_back(image);
    std::vector<std::int64_t> took(pictures.size() * std::stoul(given["--time"]));
    for (std::size_t k = 0; k < took.size(); ++k) {
      const auto start = std::chrono::steady_clock::now();
      judge.judge(finder.find(pictures[k % pictures.size()], judge.p1_held(k)), um, k);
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
    const xgaze::Found found = finder.find(image, judge.p1_held(k));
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
    std::fprintf(stderr, "xgaze-find: %s\n", e.what());
    return 1;
  }
}
