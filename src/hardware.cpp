#include "xeyes/hardware.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <vector>

#include <nlohmann/json.hpp>

#include "record_files.hpp"

namespace xeyes {
namespace {

namespace fs = std::filesystem;

/// The first line of a small file of the kernel's, as a number; nothing if it is not there.
std::optional<double> number_in(const fs::path& file) {
  std::ifstream in(file);
  double value = 0;
  if (!(in >> value)) return std::nullopt;
  return value;
}
std::string text_in(const fs::path& file) {
  std::ifstream in(file);
  std::string text;
  std::getline(in, text);
  return text;
}

nlohmann::json json_of(const Facts& facts) {
  nlohmann::json out = nlohmann::json::object();
  for (const auto& [name, fact] : facts) std::visit([&, &name = name](const auto& value) { out[name] = value; }, fact);
  return out;
}

}  // namespace

PcHeat pc_heat(const std::string& sys) {
  PcHeat out;
  std::error_code error;
  // The processor's: the thermal zones x86_pkg_temp on Intel and "cpu..." elsewhere; and the hwmon drivers k10temp (AMD) and coretemp
  // (Intel), which are no thermal zones, with each of their temp*_input. The warmest of them all. UNVERIFIED on a real AMD or Intel rig
  // PC: read from a made-up /sys only, and to be looked at on the chosen PC before version 1 (XY-062).
  const auto warmer = [&](const fs::path& file) {
    if (const auto milli = number_in(file)) out.cpu_c = std::max(out.cpu_c.value_or(-1e9), *milli / 1000);
  };
  std::vector<fs::path> zones;
  for (const auto& zone : fs::directory_iterator(fs::path(sys) / "class/thermal", error)) zones.push_back(zone.path());
  std::ranges::sort(zones);
  for (const fs::path& zone : zones) {
    const std::string type = text_in(zone / "type");
    if (type != "x86_pkg_temp" && type.find("cpu") == std::string::npos && type.find("k10temp") == std::string::npos) continue;
    warmer(zone / "temp");
  }
  std::vector<fs::path> sensors;
  for (const auto& one : fs::directory_iterator(fs::path(sys) / "class/hwmon", error)) sensors.push_back(one.path());
  std::ranges::sort(sensors);
  for (const fs::path& one : sensors) {
    if (const std::string name = text_in(one / "name"); name != "k10temp" && name != "coretemp") continue;
    std::vector<fs::path> inputs;
    for (const auto& file : fs::directory_iterator(one, error)) {
      const std::string called = file.path().filename().string();
      if (called.starts_with("temp") && called.ends_with("_input")) inputs.push_back(file.path());
    }
    std::ranges::sort(inputs);
    for (const fs::path& input : inputs) warmer(input);
  }
  for (const auto& core : fs::directory_iterator(fs::path(sys) / "devices/system/cpu/cpufreq", error)) {
    const auto khz = number_in(core.path() / "scaling_cur_freq");
    if (!khz) continue;
    out.mhz_least = std::min(out.mhz_least.value_or(1e12), *khz / 1000);
    out.mhz_most = std::max(out.mhz_most.value_or(0.0), *khz / 1000);
  }
  return out;
}

std::string optical_setup_text(const Setup& setup) {
  nlohmann::json all{{"setup", setup.setup}};  // not ordered: its keys are sorted, as the contract has them
  all["left"] = setup.eyes[0].optics ? json_of(*setup.eyes[0].optics) : nlohmann::json(nullptr);
  all["right"] = setup.eyes[1].optics ? json_of(*setup.eyes[1].optics) : nlohmann::json(nullptr);
  all["lamp"] = setup.lamp ? json_of(*setup.lamp) : nlohmann::json(nullptr);
  return all.dump();
}

std::uint32_t optical_setup(const Setup& setup) {
  if (!setup.eyes[0].optics || !setup.eyes[1].optics || !setup.lamp) return 0;
  const std::string text = optical_setup_text(setup);
  Crc32 crc;
  crc.add(std::as_bytes(std::span(text.data(), text.size())));
  return std::max<std::uint32_t>(crc.value(), 1);  // 0 says "not stated"
}

}  // namespace xeyes
