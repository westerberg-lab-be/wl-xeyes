// The table of camera back ends from elsewhere (xcore/backends.hpp), here with made-up ones. What a build writes: tests/test_backends.py.
#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <new>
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

enum class Thrown { nothing, camera_error, text, memory, number };

void throws(Thrown what) {
  switch (what) {
    case Thrown::nothing: return;
    case Thrown::camera_error: throw xcore::CameraError("its own words");
    case Thrown::text: throw std::runtime_error("the device is gone");
    case Thrown::memory: throw std::bad_alloc();
    case Thrown::number: throw 5;
  }
}

/// What came out, if it was a `CameraError`; else that something else did.
template <class Do>
std::string came_out(Do&& it) {
  try {
    it();
  } catch (const xcore::CameraError& e) {
    return e.what();
  } catch (...) {
    return "NOT A CAMERA ERROR";
  }
  return "nothing";
}

Thrown when_made = Thrown::nothing;

}  // namespace

WL_CAMERA_BACK_END(throws_it, 1, asked) {
  throws(when_made);
  return std::make_unique<xcore::SimCamera>(asked.facts, std::vector(1, std::vector<std::uint8_t>(8)), asked.facts.rate_hz);
}

namespace {

class Throws final : public Camera {
 public:
  Throws() : Camera(small()) {}
  Thrown opening = Thrown::nothing, arming = Thrown::nothing;
  int stopped = 0;

 private:
  void do_open() override { throws(opening); }
  void do_arm() override { throws(arming); }
  xcore::Next do_next(std::chrono::nanoseconds) noexcept override { return xcore::Waited{}; }
  void do_stop() noexcept override { ++stopped; }
};

/// What is thrown, and the words a person then reads after the camera's name.
const std::vector<std::pair<Thrown, std::string>> kThrown{
    {Thrown::text, "the device is gone"}, {Thrown::memory, std::bad_alloc().what()}, {Thrown::number, "it threw something that is no error, and says nothing"}};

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
  EXPECT_EQ(refusal("absent", kTwo), "absent: not in this build. Always there: sim, file, push. Camera back ends built in: made_up, gives_none");
  EXPECT_EQ(refusal("absent", {}), "absent: not in this build. Always there: sim, file, push. Camera back ends built in: none");
  for (const char* const near : {"", "made", "made_up2", "MADE_UP", "sim", "file", "push"}) {
    EXPECT_EQ(refusal(near, kTwo), std::string(near) + ": not in this build. Always there: sim, file, push. Camera back ends built in: made_up, gives_none");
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

TEST(BackEnds, only_a_camera_error_leaves_the_making_of_a_camera) {
  constexpr BackEnd one{"throws_it", "abc", &wl_camera_throws_it};
  xcore::SteppedClock clock;
  const auto made = [&] { one.camera({small(), "17", "", clock}); };
  for (const auto& [what, words] : kThrown) {
    when_made = what;
    EXPECT_EQ(came_out(made), "throws_it:17: " + words);
  }
  when_made = Thrown::camera_error;
  EXPECT_EQ(came_out(made), "its own words");
  when_made = Thrown::nothing;
  EXPECT_EQ(came_out(made), "nothing");
}

TEST(BackEnds, only_a_camera_error_leaves_open_and_the_camera_is_closed) {
  Throws camera;
  for (const auto& [what, words] : kThrown) {
    camera.opening = what;
    EXPECT_EQ(came_out([&] { camera.open(); }), "made up: " + words);
    EXPECT_EQ(came_out([&] { camera.arm(); }), "made up: not open");
  }
  camera.opening = Thrown::camera_error;
  EXPECT_EQ(came_out([&] { camera.open(); }), "its own words");
  camera.stop();
  EXPECT_EQ(camera.stopped, 0) << "it was never open";
  camera.opening = Thrown::nothing;
  EXPECT_EQ(came_out([&] { camera.open(); }), "nothing");
}

TEST(BackEnds, only_a_camera_error_leaves_arm_and_the_camera_is_open_still) {
  Throws camera;
  camera.open();
  for (const auto& [what, words] : kThrown) {
    camera.arming = what;
    EXPECT_EQ(came_out([&] { camera.arm(); }), "made up: " + words);
    EXPECT_TRUE(std::holds_alternative<xcore::Ended>(camera.next(std::chrono::seconds(0))));
  }
  camera.arming = Thrown::camera_error;
  EXPECT_EQ(came_out([&] { camera.arm(); }), "its own words");
  camera.arming = Thrown::nothing;
  EXPECT_EQ(came_out([&] { camera.arm(); }), "nothing");
  camera.stop();
  EXPECT_EQ(camera.stopped, 1);
}

}  // namespace
