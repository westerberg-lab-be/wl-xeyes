// What the hardware says of itself reaches the files, and what it says nothing of is said to be unknown (the completeness
// review of 2026-12-13: G1, G3, G4, G5, G9).
#include "xgaze/hardware.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "feed.hpp"
#include "folder.hpp"
#include "roomy.hpp"
#include "rows.hpp"
#include "xgaze/eye_box.hpp"
#include "xgaze/record.hpp"
#include "xgaze/track.hpp"
#include "xgaze/version.hpp"

namespace xgaze {
namespace {

using namespace std::chrono_literals;
using Json = nlohmann::json;

constexpr int kSmall = 32;
constexpr std::int64_t kLab = 1'797'000'000'000'000'000;

/// A recorder at 1000/s, told what `hardware` says, and how the lab's clock stands.
struct Told {
  SteppedClock clock{1'000'000'000};
  Recorder recorder;
  Feed feed;
  Told(const Folder& folder, Hardware hardware, struct Setup setup = plain_setup(1000, kSmall, kSmall), RecordLimits limits = roomy())
      : recorder(folder.places(), setup, Keep::full, std::move(limits), clock, [](std::int64_t ns) { return LabTime{kLab + ns}; },
                 std::move(hardware)),
        feed(recorder, clock, 1000, kSmall, kSmall) {}
  void pulses(std::uint64_t from, std::uint64_t to) {
    for (std::uint64_t p = from; p < to; ++p) {
      while (recorder.behind()) std::this_thread::sleep_for(1ms);
      feed.pulse(p, 'g', 'g');
    }
  }
  void end() {
    recorder.close();
    while (!recorder.wait(1s)) {
    }
  }
};

Json live_json(const Folder& folder) { return Json::parse(text(folder.session() / "live.json")); }

std::vector<Json> events(const Folder& folder, const std::string& name) {
  std::vector<Json> out;
  std::istringstream lines(text(folder.session() / "events.jsonl"));
  for (std::string line; std::getline(lines, line);) {
    Json one = Json::parse(line);
    if (one["event"] == name) out.push_back(one);
  }
  return out;
}

Hardware quiet() {
  Hardware out;
  out.pc = [] { return PcHeat{}; };  // so that no line depends on the machine the test runs on
  return out;
}

TEST(Hardware, what_the_cameras_and_the_eye_box_say_is_in_the_files) {
  const Folder folder;
  SimEyeBox box(1234);
  Hardware hardware = quiet();
  hardware.cameras[0] = simulated_report(plain_setup(1000, kSmall, kSmall).eyes[0].camera);
  hardware.cameras[1] = CameraReport{.read = "from a test", .serial = "R1", .roi = std::array<std::int64_t, 4>{8, 4, 32, 32}};
  hardware.box = &box;
  Told told(folder, std::move(hardware));
  told.pulses(100, 150);
  told.end();
  const Json live = live_json(folder);
  const Json& left = live["eyes"]["left"]["camera_read"];
  EXPECT_EQ(left["read"], "from the simulation's model");
  EXPECT_EQ(left["model"], "simulated");
  EXPECT_EQ(left["roi"], (Json{{"x", 0}, {"y", 0}, {"width", kSmall}, {"height", kSmall}}));
  EXPECT_EQ(left["time_stamp"]["marks"], "the start of the exposure");
  const Json& right = live["eyes"]["right"]["camera_read"];
  EXPECT_EQ(right["serial"], "R1");
  EXPECT_TRUE(right["maker"].is_null()) << "not said is null, never a guess";
  EXPECT_EQ(right["roi"]["x"], 8);
  EXPECT_EQ(live["eye_box"]["model"], "simulated");
  EXPECT_EQ(live["eye_box"]["read"], "from the simulation's model");
  const RowsOnDisk rows(folder.session());
  ASSERT_EQ(rows.size(), 50U);
  for (std::size_t k = 0; k < rows.size(); ++k) {
    EXPECT_EQ(rows.at<std::uint32_t>(k, "box_pulse"), 100 + k);
    EXPECT_EQ(rows.at<std::int16_t>(k, "box_apart_100ns"), 12) << "1234 ns, to the nearest 0.1 us";
  }
  const std::vector<Json> counts = events(folder, "eye_box");
  ASSERT_GE(counts.size(), 1U);
  EXPECT_EQ(counts[0]["mismatches"], 0);
  EXPECT_TRUE(events(folder, "camera_temperature").empty()) << "not asked";
  EXPECT_TRUE(events(folder, "pc_temperature").empty()) << "the PC said nothing";
}

TEST(Hardware, without_an_eye_box_every_row_says_it_is_not_known) {
  const Folder folder;
  Told told(folder, quiet());
  told.pulses(0, 20);
  told.end();
  const Json live = live_json(folder);
  EXPECT_EQ(live["eye_box"]["read"], "none is built yet (XY-003)");
  EXPECT_TRUE(live["eye_box"]["model"].is_null());
  EXPECT_EQ(live["eyes"]["left"]["camera_read"]["read"], "not told");
  const RowsOnDisk rows(folder.session());
  for (std::size_t k = 0; k < rows.size(); ++k) {
    EXPECT_EQ(rows.at<std::uint32_t>(k, "box_pulse"), kBoxPulseUnknown);
    EXPECT_EQ(rows.at<std::int16_t>(k, "box_apart_100ns"), kApartUnknown);
  }
  EXPECT_TRUE(events(folder, "eye_box").empty());
}

TEST(Hardware, the_temperatures_are_written_at_first_and_then_as_often_as_set) {
  for (const double every_s : {60.0, 1.0}) {
    const Folder folder;
    Hardware hardware;
    std::atomic<int> asked{0};
    hardware.heat = [&](Eye eye) -> std::optional<CameraHeat> {
      if (eye == Eye::right) return std::nullopt;  // one that says nothing has no line
      return CameraHeat{.sensor_c = 30 + asked++, .board_c = std::nullopt, .powered_s = 5};
    };
    hardware.pc = [] { return PcHeat{.cpu_c = 55, .mhz_least = 800, .mhz_most = 3000}; };
    struct Setup setup = plain_setup(1000, kSmall, kSmall);
    setup.temperature_every_s = every_s;
    Told told(folder, std::move(hardware), setup);
    told.pulses(0, 3500);
    told.end();
    const std::vector<Json> cameras = events(folder, "camera_temperature"), pcs = events(folder, "pc_temperature");
    if (every_s == 60) {
      EXPECT_EQ(cameras.size(), 1U) << "3.5 s is less than a minute";
    } else {
      EXPECT_GE(cameras.size(), 3U);
      EXPECT_LE(cameras.size(), 4U);
    }
    EXPECT_EQ(pcs.size(), cameras.size());
    for (std::size_t k = 0; k < cameras.size(); ++k) {
      EXPECT_EQ(cameras[k]["eye"], "left");
      EXPECT_EQ(cameras[k]["sensor_c"], 30.0 + static_cast<double>(k));
      EXPECT_TRUE(cameras[k]["board_c"].is_null());
      EXPECT_EQ(cameras[k]["powered_s"], 5.0);
      EXPECT_EQ(pcs[k]["cpu_c"], 55.0);
      EXPECT_EQ(pcs[k]["cpu_mhz_least"], 800.0);
      EXPECT_EQ(pcs[k]["cpu_mhz_most"], 3000.0);
      if (k > 0) {
        EXPECT_GE(cameras[k]["lab_ns"].get<std::int64_t>() - cameras[k - 1]["lab_ns"].get<std::int64_t>(), 1'000'000'000);
      }
    }
  }
}

TEST(Hardware, the_slides_moved_before_are_the_first_lines) {
  const Folder folder;
  Hardware hardware = quiet();
  hardware.moved = {{"left_x", 150, "a tester", kLab + 5}, {"lamp_y", -20, "another", kLab + 9}};
  Told told(folder, std::move(hardware));
  told.pulses(0, 10);
  told.end();
  const std::vector<Json> moved = events(folder, "motors");
  ASSERT_EQ(moved.size(), 2U);
  EXPECT_EQ(moved[0]["slide"], "left_x");
  EXPECT_EQ(moved[0]["um"], 150);
  EXPECT_EQ(moved[0]["who"], "a tester");
  EXPECT_EQ(moved[0]["moved_lab_ns"], kLab + 5);
  EXPECT_EQ(moved[1]["um"], -20);
  EXPECT_TRUE(live_json(folder)["motors"]["positions"].is_null()) << "no slide says where it is";
}

TEST(Hardware, a_rows_lab_time_has_the_lab_clocks_error_while_it_is_synchronized) {
  for (const bool synchronized : {true, false}) {
    const Folder folder;
    RecordLimits limits = roomy();
    limits.lab_clock = [synchronized] {
      LabClockState out;
      out.is = synchronized ? LabClockState::Is::synchronized : LabClockState::Is::not_synchronized;
      out.most_ns = 900'000;
      return out;
    };
    Told told(folder, quiet(), plain_setup(1000, kSmall, kSmall), limits);
    told.pulses(0, 20);
    told.feed.flags = 0;  // then middles by the camera's clock, whose own error is the feed's 1234 ns
    told.pulses(20, 30);
    told.end();
    const RowsOnDisk rows(folder.session());
    ASSERT_EQ(rows.size(), 30U);
    for (std::size_t k = 0; k < rows.size(); ++k) {
      // An arrival is this PC's own moment, so the lab clock's error alone; a middle adds its own.
      const std::uint32_t error = k < 20 ? 900'000U : 901'234U;
      EXPECT_EQ(rows.at<std::uint32_t>(k, "lab_error_ns"), synchronized ? error : live::kErrorUnknown) << k;
    }
  }
}

struct Setup stated() {
  struct Setup out = plain_setup(1000, kSmall, kSmall);
  for (auto& eye : out.eyes) eye.optics = Facts{{"lens", std::string("a lens")}, {"focal_mm", 50.0}, {"mirrored", false}};
  out.lamp = Facts{{"led", std::string("an LED")}, {"nd_od", 0.5}};
  return out;
}

TEST(Hardware, the_pcs_warmth_is_its_warmest_processor_sensor_and_its_cores_speeds) {
  const Folder folder;
  const auto put = [&](const std::string& file, const std::string& text) {
    std::filesystem::create_directories((folder.at / file).parent_path());
    std::ofstream(folder.at / file) << text << "\n";
  };
  EXPECT_FALSE(pc_heat(folder.at.string()).cpu_c) << "nothing where the system says nothing";
  put("class/thermal/thermal_zone0/type", "acpitz"), put("class/thermal/thermal_zone0/temp", "90000");  // not the processor's
  put("class/thermal/thermal_zone1/type", "x86_pkg_temp"), put("class/thermal/thermal_zone1/temp", "51500");
  put("class/thermal/thermal_zone2/type", "cpu-thermal"), put("class/thermal/thermal_zone2/temp", "48000");
  put("class/thermal/thermal_zone3/type", "k10temp"), put("class/thermal/thermal_zone3/temp", "45000");  // read in name order
  put("devices/system/cpu/cpufreq/policy0/scaling_cur_freq", "800000");
  put("devices/system/cpu/cpufreq/policy1/scaling_cur_freq", "3400000");
  put("devices/system/cpu/cpufreq/policy2/scaling_cur_freq", "not a number");
  const PcHeat heat = pc_heat(folder.at.string());
  EXPECT_EQ(heat.cpu_c, 51.5);
  EXPECT_EQ(heat.mhz_least, 800.0);
  EXPECT_EQ(heat.mhz_most, 3400.0);
}

/// AMD's k10temp and Intel's coretemp are hwmon drivers, not thermal zones: an AMD PC may have no processor zone at all.
TEST(Hardware, the_pcs_warmth_is_read_from_its_processors_hwmon_driver_too) {
  for (const std::string driver : {"k10temp", "coretemp"}) {
    const Folder folder;
    const auto put = [&](const std::string& file, const std::string& text) {
      std::filesystem::create_directories((folder.at / file).parent_path());
      std::ofstream(folder.at / file) << text << "\n";
    };
    put("class/thermal/thermal_zone0/type", "acpitz"), put("class/thermal/thermal_zone0/temp", "90000");  // not the processor's
    put("class/hwmon/hwmon0/name", "nvme"), put("class/hwmon/hwmon0/temp1_input", "75000");             // nor this
    put("class/hwmon/hwmon1/name", driver), put("class/hwmon/hwmon1/temp1_input", "61250");
    put("class/hwmon/hwmon1/temp3_input", "58000"), put("class/hwmon/hwmon1/temp1_label", "Tctl");
    EXPECT_EQ(pc_heat(folder.at.string()).cpu_c, 61.25) << driver;
  }
}

TEST(OpticalSetup, is_not_stated_without_both_eyes_optics_and_the_lamp) {
  EXPECT_EQ(optical_setup(plain_setup(1000, kSmall, kSmall)), 0U);
  struct Setup no_lamp = stated();
  no_lamp.lamp.reset();
  EXPECT_EQ(optical_setup(no_lamp), 0U);
  struct Setup one_eye = stated();
  one_eye.eyes[1].optics.reset();
  EXPECT_EQ(optical_setup(one_eye), 0U);
  EXPECT_NE(optical_setup(stated()), 0U);
}

TEST(OpticalSetup, changes_with_anything_in_it_and_with_nothing_else) {
  const std::uint32_t was = optical_setup(stated());
  EXPECT_EQ(optical_setup(stated()), was);
  struct Setup other_rate = stated();
  other_rate.eyes[0].camera.rate_hz = 500;
  other_rate.number = 99;
  EXPECT_EQ(optical_setup(other_rate), was) << "the settings are not the optics";
  std::vector<struct Setup> changed(5, stated());
  changed[0].eyes[0].optics->at("focal_mm") = 35.0;
  changed[1].eyes[1].optics->at("mirrored") = true;
  changed[2].lamp->at("nd_od") = 1.0;
  changed[3].setup = 4;
  (*changed[4].lamp)["meter_w_m2"] = 88.0;
  for (std::size_t k = 0; k < changed.size(); ++k) EXPECT_NE(optical_setup(changed[k]), was) << k;
}

TEST(OpticalSetup, is_the_crc_of_its_text_which_anyone_can_write_again) {
  const std::string text = optical_setup_text(stated());
  EXPECT_EQ(text,
            R"({"lamp":{"led":"an LED","nd_od":0.5},"left":{"focal_mm":50.0,"lens":"a lens","mirrored":false},)"
            R"("right":{"focal_mm":50.0,"lens":"a lens","mirrored":false},"setup":3})");
  EXPECT_EQ(optical_setup(stated()), 0x433AF651U) << "Python's zlib.crc32 of that text";
}

TEST(EyeBox, the_simulated_one_rounds_the_time_apart_and_counts_each_pulse) {
  EXPECT_EQ(SimEyeBox(0).at(7).apart_100ns, 0);
  EXPECT_EQ(SimEyeBox(149).at(7).apart_100ns, 1);
  EXPECT_EQ(SimEyeBox(150).at(7).apart_100ns, 2) << "half way rounds away from 0";
  EXPECT_EQ(SimEyeBox(-149).at(7).apart_100ns, -1);
  EXPECT_EQ(SimEyeBox(-151).at(7).apart_100ns, -2);
  EXPECT_EQ(SimEyeBox(10'000'000).at(7).apart_100ns, 32767) << "beyond 3.2767 ms it stops there";
  EXPECT_EQ(SimEyeBox(-10'000'000).at(7).apart_100ns, -32767) << "never the one number that means not known";
  SimEyeBox box;
  EXPECT_EQ(box.at(std::uint64_t{kBoxPulseUnknown} + 3).pulse, 3U) << "it wraps before the number that means not known";
  box.at(4);
  const BoxCounts counts = *box.counts();
  EXPECT_EQ(counts.pulses, 2U);
  EXPECT_EQ(counts.exposures[0], 2U);
  EXPECT_EQ(counts.exposures[1], 2U);
  EXPECT_EQ(box.report().model, "simulated");
  EXPECT_FALSE(NoEyeBox().counts());
}

TEST(SimCamera, says_what_it_is_and_warms_up) {
  CameraFacts facts = plain_setup(1000, 40, 24).eyes[0].camera;
  const CameraReport report = simulated_report(facts);
  EXPECT_EQ(report.roi, (std::array<std::int64_t, 4>{0, 0, 40, 24}));
  EXPECT_EQ(report.firmware, std::string(version()));
  EXPECT_EQ(report.time_stamp_marks, "the start of the exposure");
  const CameraHeat cold = simulated_heat(0), warm = simulated_heat(600), hot = simulated_heat(1e6);
  EXPECT_EQ(cold.sensor_c, 30.0);
  EXPECT_GT(*warm.sensor_c, 35.0);
  EXPECT_LT(*warm.sensor_c, 40.0);
  EXPECT_NEAR(*hot.sensor_c, 40.0, 1e-9);
  EXPECT_EQ(warm.powered_s, 600.0);
  SteppedClock clock(5);
  SimCamera camera(facts, {std::vector<std::uint8_t>(40 * 24, 20)}, 1000, {}, clock);
  EXPECT_EQ(camera.report().roi, report.roi);
  clock.wait_until(5 + 60'000'000'000);
  EXPECT_EQ(camera.heat()->powered_s, 60.0);
}

TEST(Tracker, refuses_a_camera_said_to_hand_an_image_over_before_its_exposure_ends) {
  for (const ImageDelay delay : {ImageDelay{-1, 0}, ImageDelay{-950'000, -950'000}, ImageDelay{2, 1}}) {
    CameraFacts facts = plain_setup(1000, 8, 8).eyes[0].camera;
    facts.image_delay = delay;
    const auto eye = [&] {
      return TrackedEye{std::make_unique<SimCamera>(facts, std::vector<std::vector<std::uint8_t>>{std::vector<std::uint8_t>(64, 20)}, 1000), {}, {}};
    };
    EXPECT_THROW(Tracker(eye(), eye(), nullptr, 1, {}), std::invalid_argument) << delay.least_ns;
  }
}

// Shapes of text, without std::regex: g++ 13 with the sanitizers warns that libstdc++'s regex may use a value never set.
bool is_commit(std::string_view text) { return text.size() == 40 && text.find_first_not_of("0123456789abcdef") == std::string_view::npos; }
/// Three runs of digits with a dot between each two, as 4.3.5.
bool is_dotted(std::string_view text) {
  int parts = 0;
  for (std::size_t at = 0;; ++parts) {
    const std::size_t dot = text.find('.', at);
    const std::string_view part = text.substr(at, dot == std::string_view::npos ? std::string_view::npos : dot - at);
    if (part.empty() || part.find_first_not_of("0123456789") != std::string_view::npos) return false;
    if (dot == std::string_view::npos) return parts == 2;
    at = dot + 1;
  }
}

TEST(Version, the_program_says_its_build_and_every_library) {
  const Program program = xgaze::program();
  EXPECT_EQ(program.name, "wl-xeyes");
  EXPECT_EQ(program.version, version());
  if (program.commit) {
    EXPECT_TRUE(is_commit(*program.commit)) << *program.commit;
  }
  EXPECT_EQ(program.commit.has_value(), program.dirty.has_value()) << "both are git's, or neither";
  EXPECT_FALSE(program.compiler.empty());
  std::vector<std::string> names;
  for (const auto& [name, its] : program.libraries) {
    names.push_back(name);
    EXPECT_TRUE(is_dotted(its)) << name << " " << its;
  }
  EXPECT_EQ(names, (std::vector<std::string>{"zstd", "libzmq", "cppzmq", "nlohmann_json", "tomlplusplus"}));
}

}  // namespace
}  // namespace xgaze
