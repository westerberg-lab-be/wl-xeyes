// The path with its threads: images in, samples on a socket. What each piece does alone is tested beside it.
#include "xeyes/track.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "folder.hpp"
#include "plain_eye.hpp"
#include "roomy.hpp"
#include "rows.hpp"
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
  // The clock stands still, so no eye is late for the time this takes. Both finders are held at image 0, and again at the
  // newest until image 0's sample is out: one that had both found before the other had its first would make that one late.
  SteppedClock still(7'000 * kMs);
  Gate gate, first_is_out;
  std::atomic<int> held{0};
  Rig rig({.clock = still, .before_finding = [&](Eye, std::uint64_t pulse) {
             if (pulse == 0) ++held, gate.pass();
             else first_is_out.pass();
           }});
  const AtTheEnd opened{gate}, and_this{first_is_out};
  const Picture old = eye(), newest = eye(230, 150);
  rig.both(0, 1 * kMs, old);
  ASSERT_TRUE(comes([&] { return held >= 2; }));
  for (std::uint64_t pulse = 1; pulse <= 5; ++pulse) rig.both(pulse, static_cast<std::int64_t>(pulse + 1) * kMs, pulse == 5 ? newest : old);
  ASSERT_TRUE(comes([&] { return rig.images(Eye::left) >= 6 && rig.images(Eye::right) >= 6; }));
  gate.open();

  const auto first = rig.message();
  ASSERT_TRUE(first);
  ASSERT_EQ(first->samples[0].pulse, 0U);
  first_is_out.open();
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
  std::atomic<std::uint64_t> left_at{0};
  Rig rig({.clock = still, .before_finding = [&](Eye eye, std::uint64_t pulse) {
             if (eye == Eye::left) left_at = pulse;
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
    ASSERT_TRUE(comes([&] { return left_at == pulse; })) << "taken up, or the next would pass it over";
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

/// A recorder for two cameras of the test's own, its video stopped at once: each image is 136 kB.
struct Recorded {
  Folder folder;
  SteppedClock clock;
  Recorder recorder{folder.places(), setup(), Keep::full, roomy(), clock};
  static Setup setup() {
    Setup out;
    for (auto& eye : out.eyes) eye.camera = at_rate();
    return out;
  }
  /// Each row's run and pulse, and whether either eye's image came.
  struct Row {
    std::uint32_t run;
    std::uint64_t pulse;
    bool left, right;
    Sent sent;
  };
  std::vector<Row> rows() {
    recorder.close();
    while (!recorder.wait(1s)) {
    }
    EXPECT_TRUE(recorder.closed());
    const RowsOnDisk there(folder.session());
    std::vector<Row> out;
    for (std::size_t k = 0; k < there.size(); ++k) {
      out.push_back({there.at<std::uint32_t>(k, "run"), there.at(k, "pulse"), there.at(k, "left_came") == 1,
                     there.at(k, "right_came") == 1, there.at<Sent>(k, "sent")});
    }
    return out;
  }
};

TEST(Tracker, the_rows_start_over_with_the_run_and_no_image_goes_untold) {
  Recorded to;
  Rig rig({.in_step = true, .clock = to.clock, .recorder = &to.recorder});
  const Picture picture = eye();
  std::int64_t at = 0;
  for (const std::uint64_t pulse : {900, 901, 901, 3, 4, 2}) rig.both(pulse, at += kMs, picture);  // 901 twice
  rig.end();
  const auto rows = to.rows();
  ASSERT_EQ(rows.size(), 5U);
  const std::array<std::uint64_t, 5> pulses{900, 901, 3, 4, 2};
  for (std::size_t k = 0; k < 5; ++k) {
    EXPECT_EQ(rows[k].pulse, pulses[k]);
    EXPECT_TRUE(rows[k].left && rows[k].right) << pulses[k];
  }
  EXPECT_EQ(rows[0].run, kRun);
  EXPECT_EQ(rows[1].run, kRun);
  EXPECT_EQ(rows[2].run, rows[3].run);
  EXPECT_NE(rows[2].run, kRun);
  EXPECT_NE(rows[4].run, rows[3].run);
  const auto counts = to.recorder.counts();
  for (const auto& eye : counts.eyes) EXPECT_EQ(eye.images, 6U) << "the image that repeats a count is in the video";
  EXPECT_EQ(counts.not_noted + counts.rows_lost, 0U);
}

TEST(Tracker, a_row_says_what_became_of_its_sample) {
  Recorded to;
  Rig rig({.in_step = true, .clock = to.clock, .recorder = &to.recorder});
  const Picture picture = eye();
  const int room = 8192;  // a few messages; how much a system gives unasked differs
  ASSERT_EQ(setsockopt(rig.cable.give(), SOL_SOCKET, SO_SNDBUF, &room, sizeof room), 0);
  const auto nonsense = static_cast<live::Barcode>(9);  // which no message may carry, and no image of a video
  rig.left->give(1, kMs, picture, nonsense);
  rig.right->give(1, kMs, picture, nonsense);
  for (std::uint64_t pulse = 2; pulse < 60; ++pulse) rig.both(pulse, static_cast<std::int64_t>(pulse) * kMs, picture);
  rig.end();  // nobody read a single message: the socket filled up
  std::array<std::uint64_t, 4> count{};
  for (const auto& row : to.rows()) ++count.at(static_cast<std::size_t>(row.sent));
  const auto counts = rig.tracker->counts().send;
  EXPECT_EQ(count[static_cast<std::size_t>(Sent::none)], 0U);
  EXPECT_EQ(count[static_cast<std::size_t>(Sent::sent)], counts.sent);
  EXPECT_EQ(count[static_cast<std::size_t>(Sent::not_taken)], counts.full + counts.failed);
  EXPECT_EQ(count[static_cast<std::size_t>(Sent::refused)], counts.refused);
  EXPECT_EQ(counts.refused, 1U);
  EXPECT_GT(counts.sent, 0U);
  EXPECT_GT(counts.full, 0U);
  for (const auto& eye : to.recorder.counts().eyes) EXPECT_EQ(eye.lost, 1U);
}

TEST(Tracker, images_that_belong_to_no_run_are_counted_in_the_events) {
  Recorded to;
  Rig rig({.in_step = true, .clock = to.clock, .recorder = &to.recorder});
  const Picture picture = eye();
  to.recorder.stop_video("a test");
  // The left's count slips once, which starts a run; the right's does not fall, and is left out until it is believed.
  for (std::uint64_t pulse = 900; pulse < 1000; ++pulse) {
    rig.left->give(pulse == 902 ? 3 : pulse, static_cast<std::int64_t>(pulse) * kMs, picture);
    rig.right->give(pulse, static_cast<std::int64_t>(pulse) * kMs, picture);
  }
  rig.end();
  std::size_t left = 0, right = 0, sent = 0;
  for (const auto& row : to.rows()) left += row.left, right += row.right, sent += row.sent == Sent::sent;
  const std::string events = text(to.folder.session() / "events.jsonl");
  std::uint64_t left_out = 0;
  for (std::size_t at = 0; (at = events.find("\"no_row\",\"eye\":\"right\",\"count\":", at)) != std::string::npos;) {
    at = events.find("count", at) + 7;
    left_out += std::stoull(events.substr(at));
  }
  EXPECT_EQ(left, 100U);
  EXPECT_EQ(sent, rig.tracker->counts().send.sent) << "a sample waits for long here, and has its row all the same";
  EXPECT_GT(right, 30U);
  EXPECT_LT(right, 100U);
  EXPECT_GE(left_out, 100 - right);
  EXPECT_LE(left_out, 101 - right) << "the first believed again may have been told of before";
  // One had its row and was then found when its run was no longer believed: nothing more than that goes unsaid.
  EXPECT_LE(to.recorder.counts().not_noted, 1U);
}

/// Otherwise one wrong count from one camera would cost the other eye for the rest of the day.
TEST(Tracker, one_wrong_count_does_not_cost_the_other_eye_for_good) {
  SteppedClock clock;
  // Both images of 902's moment come at once. The left one, with the wrong count, is heard of first here: the other way round the
  // right eye's 902 would still belong to the old count, and all would be one pulse later.
  std::atomic<const Tracker*> running{nullptr};
  Rig rig({.in_step = true, .clock = clock, .before_finding = [&](Eye eye, std::uint64_t pulse) {
             if (eye == Eye::right && pulse == 902) comes([&] { return running && running.load()->counts().new_runs == 1; });
           }});
  running = rig.tracker.get();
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
