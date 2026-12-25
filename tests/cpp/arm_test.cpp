/// A camera that opens and then cannot be started: nobody's images at a first start, and after a restart the other eye's.
#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "hand_rig.hpp"
#include "socket_pair.hpp"
#include "xgaze/track.hpp"

namespace xgaze {
namespace {

using namespace std::chrono_literals;

struct Seen {
  std::atomic<int> stops{0}, gone{0}, asked{0};
};

enum class Fails { never, opening, arming };

/// Has no images. Throws as a maker's library might, where it is told to.
class Stubborn final : public Camera {
 public:
  Stubborn(Seen& seen, Fails fails) : Camera(HandCamera().facts()), seen_(seen), fails_(fails) {}
  ~Stubborn() override { ++seen_.gone; }

 private:
  void do_open() override {
    if (fails_ == Fails::opening) throw std::runtime_error("no opening it");
  }
  void do_arm() override {
    std::this_thread::sleep_for(5ms);  // the threads that wait for it are there by now
    if (fails_ == Fails::arming) throw std::runtime_error("no arming it");
  }
  Next do_next(std::chrono::nanoseconds wait) noexcept override {
    ++seen_.asked;
    std::this_thread::sleep_for(std::min<std::chrono::nanoseconds>(wait, 1ms));
    return Waited{};
  }
  void do_stop() noexcept override { ++seen_.stops; }

  Seen& seen_;
  const Fails fails_;
};

std::unique_ptr<Camera> gray(Clock& clock) {
  const CameraFacts facts = HandCamera().facts();
  const std::size_t size = pixel_bytes(static_cast<std::uint16_t>(facts.width), static_cast<std::uint16_t>(facts.height), facts.pixel_format);
  return std::make_unique<SimCamera>(facts, std::vector(1, std::vector<std::uint8_t>(size, 90)), facts.rate_hz, Faults{}, clock);
}

std::unique_ptr<Tracker> tracker(SocketPair& cable, std::unique_ptr<Camera> left, std::unique_ptr<Camera> right, Tracker::Options options) {
  return std::make_unique<Tracker>(TrackedEye{std::move(left), {}, {}}, TrackedEye{std::move(right), {}, {}},
                                   std::make_unique<Sender>(cable.give(), live::Message{}), kRun, std::move(options));
}

TEST(Arming, a_first_start_needs_both_and_lets_both_go) {
  for (const bool left_fails : {true, false}) {
    SocketPair cable;
    Seen left, right;
    auto both = tracker(cable, std::make_unique<Stubborn>(left, left_fails ? Fails::arming : Fails::never),
                        std::make_unique<Stubborn>(right, left_fails ? Fails::never : Fails::arming), {});
    EXPECT_THROW(both->start(), CameraError);
    both.reset();
    EXPECT_EQ(left.stops, 1);
    EXPECT_EQ(right.stops, 1);
    EXPECT_EQ(left.gone + right.gone, 2);
    EXPECT_EQ(left.asked + right.asked, 0);
  }
}

TEST(Arming, with_neither_it_says_why_of_each) {
  for (const Fails left_fails : {Fails::opening, Fails::arming}) {
    SocketPair cable;
    Seen left, right;
    auto none = tracker(cable, std::make_unique<Stubborn>(left, left_fails), std::make_unique<Stubborn>(right, Fails::arming),
                        {.one_camera_will_do = true});
    std::string said;
    try {
      none->start();
    } catch (const CameraError& e) {
      said = e.what();
    }
    EXPECT_NE(said.find(left_fails == Fails::opening ? "no opening it" : "no arming it"), std::string::npos) << said;
    EXPECT_NE(said.rfind("no arming it"), std::string::npos) << said;
    EXPECT_NE(said.find("; "), std::string::npos) << said;
  }
}

TEST(Arming, after_a_restart_the_other_eye_goes_on) {
  for (const bool in_step : {true, false}) {
    for (const Eye lost : {Eye::left, Eye::right}) {
      SocketPair cable;
      Seen seen;
      SteppedClock stepped(1'000'000'000);
      Clock& clock = in_step ? static_cast<Clock&>(stepped) : real_clock();
      std::unique_ptr<Camera> left = std::make_unique<Stubborn>(seen, Fails::arming), right = gray(clock);
      if (lost == Eye::right) std::swap(left, right);
      auto one = tracker(cable, std::move(left), std::move(right), {.in_step = in_step, .clock = clock, .one_camera_will_do = true});
      one->start();
      int samples = 0;
      EXPECT_TRUE(comes([&] {
        while (cable.take()) ++samples;
        return samples > 50;
      }));
      EXPECT_TRUE(one->lost(lost));
      EXPECT_FALSE(one->lost(lost == Eye::left ? Eye::right : Eye::left));
      EXPECT_NE(one->over(lost).value_or("").find("no arming it"), std::string::npos);
      one->stop();
      EXPECT_TRUE(comes([&] { return one->wait(10ms); }));
      one.reset();
      EXPECT_EQ(seen.asked, 0);
      EXPECT_EQ(seen.stops, 1);
    }
  }
}

}  // namespace
}  // namespace xgaze
