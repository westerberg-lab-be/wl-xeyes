// The table of camera back ends from elsewhere (xcore/backends.hpp), here with made-up ones. What a build writes: tests/test_backends.py.
#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "xcore/backends.hpp"

namespace {

using xcore::BackEnd;
using xcore::Camera;
using Asked = xcore::BackEndAsked<xcore::kBackEndInterface>;

xcore::CameraFacts small() {
  return {.name = "made up", .width = 4, .height = 2, .pixel_um = 1, .um_per_px = 1, .rate_hz = 100, .exposure_ms = 1, .bits = 8,
          .read_noise_e = 1, .well_e = 1, .dn_per_e = 1, .qe_850 = 1, .camera_below_deg = 1, .lamp_below_deg = 1};
}

std::vector<std::string> given;  // what the made-up back end was asked with

}  // namespace

WL_CAMERA_BACK_END(made_up, 1, asked) {
  given = {asked.facts.name, asked.serial, asked.settings};
  return std::make_unique<xcore::SimCamera>(asked.facts, std::vector(1, std::vector<std::uint8_t>(8)), asked.facts.rate_hz, xcore::Faults{}, asked.clock);
}

WL_CAMERA_BACK_END(gives_none, 1, asked) {
  given = {asked.serial};
  return nullptr;
}

namespace {

constexpr std::array<BackEnd, 2> kTwo{{{"made_up", "abc", &wl_camera_made_up}, {"gives_none", "not a checkout", &wl_camera_gives_none}}};

std::string refusal(std::string_view name, std::span<const BackEnd> among) {
  try {
    xcore::back_end_named(name, among);
  } catch (const xcore::CameraError&) {
    return "a camera that could not be opened";
  } catch (const std::invalid_argument& e) {
    return e.what();
  }
  return "none";
}

TEST(BackEnds, one_is_found_by_its_name) {
  EXPECT_EQ(&xcore::back_end_named("made_up", kTwo), &kTwo[0]);
  EXPECT_EQ(&xcore::back_end_named("gives_none", kTwo), &kTwo[1]);
}

TEST(BackEnds, a_name_that_is_not_there_is_refused_with_what_is) {
  EXPECT_EQ(refusal("absent", kTwo), "absent: not in this build. Camera back ends in it: made_up, gives_none");
  EXPECT_EQ(refusal("absent", {}), "absent: not in this build. Camera back ends in it: none");
  for (const char* const near : {"", "made", "made_up2", "MADE_UP", "sim", "file", "push"}) {
    EXPECT_EQ(refusal(near, kTwo), std::string(near) + ": not in this build. Camera back ends in it: made_up, gives_none");
  }
}

TEST(BackEnds, it_is_given_the_facts_the_serial_the_settings_and_the_clock) {
  xcore::SteppedClock clock(5);
  const std::unique_ptr<Camera> camera = kTwo[0].camera({small(), "17", "a/b.toml", clock});
  EXPECT_EQ(given, (std::vector<std::string>{"made up", "17", "a/b.toml"}));
  EXPECT_EQ(camera->facts(), small());
  camera->open();
  camera->arm();
  EXPECT_TRUE(std::holds_alternative<xcore::Image>(camera->next(std::chrono::seconds(1))));
  EXPECT_TRUE(std::holds_alternative<xcore::Image>(camera->next(std::chrono::seconds(1))));
  EXPECT_EQ(clock.now(), 10'000'005);  // the second image, 10 ms after the first: it waited on this clock
}

TEST(BackEnds, one_that_gives_no_camera_is_a_camera_error) {
  xcore::SteppedClock clock;
  try {
    kTwo[1].camera({small(), "17", "", clock});
    FAIL() << "no camera, and no word of it";
  } catch (const xcore::CameraError& e) {
    EXPECT_STREQ(e.what(), "gives_none:17: its back end gave no camera, and no reason");
  }
}

}  // namespace
