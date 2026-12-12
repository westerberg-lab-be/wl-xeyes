// The path with its threads: images in, samples on a socket. What each piece does alone is tested beside it.
#include "xeyes/track.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "plain_eye.hpp"
#include "socket_pair.hpp"

namespace xeyes {
namespace {

using namespace std::chrono_literals;
using live::Mark;
using live::Sample;

constexpr std::int64_t kMs = 1'000'000;
constexpr std::uint32_t kRun = 11;

CameraFacts at_rate(double rate_hz = 1000) { return {"test", kWide, kHigh, 9, kUm, rate_hz, 0.95, 8, 4.7, 19557, 0.1, 0.2, 35, 25}; }

/// A camera whose images are given by hand, at any time, from the test.
class HandCamera final : public Camera {
 public:
  explicit HandCamera(double rate_hz = 1000) : Camera(at_rate(rate_hz)) {}

  void give(std::uint64_t pulse, std::int64_t arrived_ns, const Picture& picture,
            live::Barcode barcode = live::Barcode::unknown) {
    ImageHeader header;
    header.pulse = header.frame = pulse;
    header.arrived_ns = arrived_ns;
    header.barcode = barcode;
    header.eye = Eye::left;  // whatever a camera says: whose image it is, is for the tracker to know
    header.width = kWide;
    header.height = kHigh;
    put(Given{header, picture, ""});
  }
  void end(std::string_view why) { put(Given{{}, {}, why}); }

 private:
  struct Given {
    ImageHeader header;
    Picture picture;
    std::string_view why;
  };
  void put(Given given) {
    const std::lock_guard hold(mutex_);
    waiting_.push_back(std::move(given));
    there_.notify_one();
  }
  void do_open() override {}
  void do_arm() override {}
  void do_stop() noexcept override {}
  Next do_next(std::chrono::nanoseconds wait) noexcept override {
    std::unique_lock hold(mutex_);
    if (!there_.wait_for(hold, wait, [&] { return !waiting_.empty(); })) return Waited{};
    now_ = std::move(waiting_.front());
    waiting_.pop_front();
    if (now_.why == "lost") return Lost{now_.why};
    if (!now_.why.empty()) return Ended{now_.why};
    return Image{now_.picture, now_.header};
  }

  std::mutex mutex_;
  std::condition_variable there_;
  std::deque<Given> waiting_;
  Given now_;
};

/// A tracker on two cameras of the test's own, its samples read back.
struct Rig {
  SocketPair cable;
  HandCamera* left = nullptr;
  HandCamera* right = nullptr;
  std::unique_ptr<Tracker> tracker;

  explicit Rig(Tracker::Options options) {
    auto l = std::make_unique<HandCamera>(), r = std::make_unique<HandCamera>();
    left = l.get(), right = r.get();
    tracker = std::make_unique<Tracker>(TrackedEye{std::move(l), {}, {}}, TrackedEye{std::move(r), {}, {}},
                                        std::make_unique<Sender>(cable.give(), live::Message{}), kRun, std::move(options));
    tracker->start();
  }
  void both(std::uint64_t pulse, std::int64_t arrived_ns, const Picture& picture) {
    left->give(pulse, arrived_ns, picture);
    right->give(pulse, arrived_ns, picture);
  }
  void end() {
    left->end("end of file");
    right->end("end of file");
    for (int tenth = 0; tenth < 300 && !tracker->wait(100ms); ++tenth) {
    }
    ASSERT_TRUE(tracker->wait(0ms)) << "it never ended";
  }
  std::uint64_t images(Eye eye) const { return tracker->counts().eyes[eye == Eye::right ? 1 : 0].images; }
  std::optional<live::Message> message() { return cable.take(10); }
};

/// Waits for something another thread does; not for ever.
bool comes(const std::function<bool()>& there) {
  for (int ms = 0; ms < 10'000; ++ms) {
    if (there()) return true;
    std::this_thread::sleep_for(1ms);
  }
  return false;
}

/// Opens once, for good.
class Gate {
 public:
  void open() { open_.store(true), open_.notify_all(); }
  void pass() const { open_.wait(false); }

 private:
  std::atomic<bool> open_{false};
};

/// Opens a gate when the test ends, made after the tracker: a test that failed would else hold its finder for ever.
struct AtTheEnd {
  Gate& gate;
  ~AtTheEnd() { gate.open(); }
};

TEST(Tracker, the_newest_image_first) {
  // The clock stands still, so no eye is late for the time this takes. Both finders are held at image 0.
  SteppedClock still(7'000 * kMs);
  Gate gate;
  std::atomic<int> held{0};
  Rig rig({.clock = still, .before_finding = [&](Eye, std::uint64_t pulse) {
             if (pulse == 0) ++held, gate.pass();
           }});
  const AtTheEnd opened{gate};
  const Picture old = eye(), newest = eye(230, 150);
  rig.both(0, 1 * kMs, old);
  ASSERT_TRUE(comes([&] { return held >= 2; }));
  for (std::uint64_t pulse = 1; pulse <= 5; ++pulse) rig.both(pulse, static_cast<std::int64_t>(pulse + 1) * kMs, pulse == 5 ? newest : old);
  ASSERT_TRUE(comes([&] { return rig.images(Eye::left) >= 6 && rig.images(Eye::right) >= 6; }));
  gate.open();

  ASSERT_EQ(rig.message()->samples[0].pulse, 0U);
  const auto next = rig.message();
  ASSERT_TRUE(next);
  const Sample& sample = next->samples[0];
  EXPECT_EQ(sample.pulse, 5U);
  EXPECT_EQ(sample.gap, 4);
  EXPECT_EQ(sample.mid_ns, 6 * kMs);
  ASSERT_EQ(sample.left.fine_mark, Mark::good);
  EXPECT_NEAR(sample.left.p1[0], 224.6, 0.1) << "the newest image's own pixels";
  EXPECT_NEAR(sample.right.p1[1], 177.5, 0.1);
  rig.end();
  const auto counts = rig.tracker->counts();
  EXPECT_EQ(counts.eyes[0].late, 4U);
  EXPECT_EQ(counts.eyes[1].late, 4U);
  EXPECT_EQ(counts.send.sent, 2U);
}

TEST(Tracker, one_eye_passed_over_is_late_and_the_other_goes_on) {
  SteppedClock still(7'000 * kMs);
  Gate gate;
  std::atomic<int> held{0};
  Rig rig({.clock = still, .before_finding = [&](Eye eye, std::uint64_t pulse) {
             if (eye == Eye::right && pulse == 0) ++held, gate.pass();
           }});
  const AtTheEnd opened{gate};
  const Picture picture = eye();
  rig.right->give(0, kMs, picture);
  ASSERT_TRUE(comes([&] { return held >= 1; }));
  for (std::uint64_t pulse = 1; pulse <= 3; ++pulse) rig.right->give(pulse, kMs, picture);
  ASSERT_TRUE(comes([&] { return rig.images(Eye::right) >= 4; }));
  for (std::uint64_t pulse = 1; pulse <= 3; ++pulse) {
    rig.left->give(pulse, kMs, picture);
    ASSERT_TRUE(comes([&] { return rig.images(Eye::left) >= pulse; }));
    if (pulse == 1) continue;
    const auto message = rig.message();  // each is let go as the left eye's next comes
    ASSERT_TRUE(message);
    EXPECT_EQ(message->samples[0].pulse, pulse - 1);
    EXPECT_EQ(message->samples[0].left.fine_mark, Mark::good);
    EXPECT_EQ(message->samples[0].right.fine_mark, Mark::late);
    EXPECT_EQ(message->samples[0].flags, live::kArrivalTime);
  }
  gate.open();
  const auto both = rig.message();
  ASSERT_TRUE(both);
  EXPECT_EQ(both->samples[0].pulse, 3U);
  EXPECT_EQ(both->samples[0].right.fine_mark, Mark::good);
  EXPECT_EQ(both->samples[0].flags, live::kArrivalTime | live::kInStep);
  EXPECT_EQ(both->samples[0].error_ns, live::kErrorUnknown);
  rig.end();
  EXPECT_EQ(rig.tracker->counts().eyes[1].late, 3U) << "two passed over, and image 0 measured too late";
  EXPECT_EQ(rig.tracker->counts().eyes[0].late, 0U);
}

/// In step, an image waits for the sample before it, so none is passed over however slow a finder is.
TEST(Tracker, in_step_nothing_is_passed_over) {
  SteppedClock clock;
  Rig rig({.in_step = true, .clock = clock, .before_finding = [](Eye eye, std::uint64_t) {
             if (eye == Eye::right) std::this_thread::sleep_for(3ms);
           }});
  const Picture picture = eye();
  for (std::uint64_t pulse = 1; pulse <= 20; ++pulse) {
    if (pulse != 7) rig.left->give(pulse, static_cast<std::int64_t>(pulse) * kMs, picture, live::Barcode::high);
    // Image 12 of the right eye takes half a millisecond longer to come, which is too long.
    if (pulse != 15) rig.right->give(pulse, static_cast<std::int64_t>(pulse) * kMs + (pulse == 12 ? kMs / 2 : 0), picture);
  }
  for (std::uint64_t pulse = 1; pulse <= 20; ++pulse) {
    const auto message = rig.message();
    ASSERT_TRUE(message) << pulse;
    const Sample& sample = message->samples[0];
    EXPECT_EQ(sample.pulse, pulse);
    EXPECT_EQ(sample.gap, 0);
    EXPECT_EQ(sample.mid_ns, static_cast<std::int64_t>(pulse) * kMs);
    EXPECT_GE(message->sent_ns, sample.mid_ns);
    EXPECT_EQ(sample.left.fine_mark, pulse == 7 ? Mark::no_image : Mark::good) << pulse;
    EXPECT_EQ(sample.right.fine_mark, pulse == 12 ? Mark::late : pulse == 15 ? Mark::no_image : Mark::good) << pulse;
    EXPECT_EQ(sample.barcode, pulse == 7 ? live::Barcode::unknown : live::Barcode::high);
  }
  rig.end();
  const auto counts = rig.tracker->counts();
  EXPECT_EQ(counts.eyes[0].late, 0U);
  EXPECT_EQ(counts.eyes[1].late, 1U);
}

TEST(Tracker, a_pulse_count_that_starts_over_is_a_new_run) {
  SteppedClock clock;
  Rig rig({.in_step = true, .clock = clock});
  const Picture picture = eye();
  std::int64_t at = 0;
  std::vector<std::pair<std::uint32_t, std::uint64_t>> got;
  for (const std::uint64_t pulse : {900, 901, 3, 4, 2}) rig.both(pulse, at += kMs, picture);
  for (int k = 0; k < 5; ++k) {
    const auto message = rig.message();
    ASSERT_TRUE(message);
    got.emplace_back(message->run, message->samples[0].pulse);
    EXPECT_EQ(message->samples[0].right.fine_mark, Mark::good);
    EXPECT_EQ(message->samples[0].gap, 0);
  }
  EXPECT_EQ(got[0], std::pair(kRun, std::uint64_t{900}));
  EXPECT_EQ(got[1], std::pair(kRun, std::uint64_t{901}));
  EXPECT_EQ(got[2].second, 3U);
  EXPECT_EQ(got[3].second, 4U);
  EXPECT_EQ(got[4].second, 2U);
  EXPECT_NE(got[2].first, kRun);
  EXPECT_EQ(got[2].first, got[3].first);
  EXPECT_NE(got[4].first, got[3].first);
  EXPECT_NE(got[4].first, kRun);
  rig.end();
  EXPECT_EQ(rig.tracker->counts().new_runs, 2U);
  EXPECT_EQ(rig.tracker->counts().send.refused, 0U);
}

/// Otherwise one wrong count from one camera would cost the other eye for the rest of the day.
TEST(Tracker, one_wrong_count_does_not_cost_the_other_eye_for_good) {
  SteppedClock clock;
  Rig rig({.in_step = true, .clock = clock});
  const Picture picture = eye();
  for (std::uint64_t pulse = 900; pulse < 1000; ++pulse) {
    rig.left->give(pulse == 902 ? 3 : pulse, static_cast<std::int64_t>(pulse) * kMs, picture);
    rig.right->give(pulse, static_cast<std::int64_t>(pulse) * kMs, picture);
  }
  int both = 0, last_alone = 0;
  for (int k = 0; k < 100; ++k) {
    const auto message = rig.message();
    ASSERT_TRUE(message) << k;
    const Sample& sample = message->samples[0];
    EXPECT_EQ(sample.left.fine_mark, Mark::good);
    if (sample.right.fine_mark == Mark::good) {
      ++both;
    } else {
      last_alone = static_cast<int>(sample.pulse);
    }
  }
  rig.end();
  EXPECT_EQ(last_alone, 902 + 63);
  EXPECT_EQ(both, 100 - 64);
  EXPECT_EQ(rig.tracker->counts().new_runs, 1U);
  EXPECT_EQ(rig.tracker->counts().eyes[1].late, 64U);
}

/// A counter that stands still would otherwise be a new run a thousand times a second.
TEST(Tracker, the_same_pulse_twice_is_one_image_and_counted) {
  SteppedClock clock;
  Rig rig({.in_step = true, .clock = clock});
  const Picture picture = eye();
  rig.both(5, kMs, picture);
  rig.both(5, 2 * kMs, picture);
  rig.both(6, 3 * kMs, picture);
  rig.end();
  EXPECT_EQ(rig.message()->samples[0].mid_ns, kMs);
  EXPECT_EQ(rig.message()->samples[0].pulse, 6U);
  EXPECT_FALSE(rig.cable.take());
  EXPECT_EQ(rig.tracker->counts().eyes[0].repeated, 1U);
  EXPECT_EQ(rig.tracker->counts().new_runs, 0U);
}

TEST(Tracker, one_camera_lost_leaves_the_other_eye) {
  SteppedClock clock;
  Rig rig({.in_step = true, .clock = clock});
  const Picture picture = eye();
  rig.both(1, kMs, picture);
  rig.right->end("lost");
  for (std::uint64_t pulse = 2; pulse <= 4; ++pulse) rig.left->give(pulse, static_cast<std::int64_t>(pulse) * kMs, picture);
  for (std::uint64_t pulse = 1; pulse <= 4; ++pulse) {
    const auto message = rig.message();
    ASSERT_TRUE(message);
    EXPECT_EQ(message->samples[0].pulse, pulse);
    EXPECT_EQ(message->samples[0].left.fine_mark, Mark::good);
    EXPECT_EQ(message->samples[0].right.fine_mark, pulse == 1 ? Mark::good : Mark::no_image);
  }
  EXPECT_EQ(rig.tracker->over(Eye::right), "lost");
  EXPECT_TRUE(rig.tracker->lost(Eye::right));
  EXPECT_FALSE(rig.tracker->over(Eye::left));
  EXPECT_FALSE(rig.tracker->wait(0ms));
  rig.end();
  EXPECT_FALSE(rig.tracker->lost(Eye::left));
  EXPECT_EQ(rig.tracker->over(Eye::left), "end of file");
}

/// Stopped while one eye waits for the other, or before any image, it ends.
TEST(Tracker, stops_when_asked_whatever_it_waits_for) {
  const Picture picture = eye();
  for (const bool in_step : {true, false}) {
    for (int images = 0; images < 3; ++images) {
      SteppedClock clock;
      Rig rig({.in_step = in_step, .clock = clock});
      for (int k = 1; k <= images; ++k) rig.left->give(static_cast<std::uint64_t>(k), k * kMs, picture);
      std::this_thread::sleep_for(5ms);
      rig.tracker->stop();
      for (int tenth = 0; tenth < 300 && !rig.tracker->wait(100ms); ++tenth) {
      }
      ASSERT_TRUE(rig.tracker->wait(0ms));
      EXPECT_EQ(rig.tracker->over(Eye::right), "stopped");
    }
  }
}

TEST(Tracker, refuses_two_rates) {
  const auto made = [](double left, double right) {
    SocketPair cable;
    return Tracker({std::make_unique<HandCamera>(left), {}, {}}, {std::make_unique<HandCamera>(right), {}, {}},
                   std::make_unique<Sender>(cable.give(), live::Message{}), kRun, {});
  };
  EXPECT_THROW(made(1000, 500), std::invalid_argument);
  EXPECT_NO_THROW(made(500, 500));
}

}  // namespace
}  // namespace xeyes
