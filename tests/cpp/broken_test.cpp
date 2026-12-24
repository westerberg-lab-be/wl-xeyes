// Images that came incomplete, through the tracker's threads: nothing is found on one, it is counted apart, and nothing waits for it.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "folder.hpp"
#include "hand_rig.hpp"
#include "plain_eye.hpp"
#include "roomy.hpp"
#include "rows.hpp"
#include "xgaze/track.hpp"

namespace xgaze {
namespace {

using live::Mark;
using live::Sample;

/// Whose image of which pulse was given to a finder, and to whoever looks at the pictures.
struct Seen {
  std::mutex mutex;
  std::set<std::pair<Eye, std::uint64_t>> found, looked;
  std::uint64_t finds = 0;
  Tracker::Options with(Tracker::Options options) {
    options.before_finding = [this](Eye eye, std::uint64_t pulse) {
      const std::lock_guard hold(mutex);
      found.emplace(eye, pulse), ++finds;
    };
    options.look = [this](const ImageHeader& header, std::span<const std::uint8_t>, const Found&, const live::EyeSample&) {
      const std::lock_guard hold(mutex);
      looked.emplace(header.eye, header.pulse);
    };
    return options;
  }
};

Setup two_eyes() {
  Setup out;
  for (auto& eye : out.eyes) eye.camera = at_rate();
  return out;
}

TEST(Broken, a_camera_goes_on_after_one) {
  HandCamera camera;
  camera.open();
  camera.arm();
  camera.give_broken(kMs, 7);
  camera.give(8, 2 * kMs, eye());
  const Next first = camera.next(1s);
  const auto* broken = std::get_if<Broken>(&first);
  ASSERT_TRUE(broken);
  EXPECT_EQ(broken->why, "a test");
  EXPECT_FALSE(knows_time(broken->header.camera_ns));
  const Next second = camera.next(1s);
  const auto* image = std::get_if<Image>(&second);
  ASSERT_TRUE(image) << "not remembered, as the end is";
  EXPECT_EQ(image->header.pulse, 8U);
}

/// The left eye's image of pulse 4 is incomplete. Its count says anything: far ahead, or 0, which would start the count over.
TEST(Broken, one_eyes_costs_that_eye_that_pulse_alone) {
  for (const std::uint64_t nonsense : {std::uint64_t{0}, std::uint64_t{4}, std::uint64_t{5}, std::uint64_t{70'000}}) {
    const Folder folder;
    SteppedClock clock;
    Recorder recorder(folder.places(), two_eyes(), Keep::full, roomy(), clock);
    Seen seen;
    Rig rig(seen.with({.in_step = true, .clock = clock, .recorder = &recorder}));
    const Picture picture = eye();
    for (std::uint64_t pulse = 1; pulse <= 8; ++pulse) {
      const std::int64_t at = static_cast<std::int64_t>(pulse) * kMs;
      if (pulse == 4) rig.left->give_broken(at, nonsense);
      else rig.left->give(pulse, at, picture);
      rig.right->give(pulse, at, picture);
      if (pulse == 1) continue;
      const auto message = rig.message();
      ASSERT_TRUE(message) << pulse;
      const Sample& sample = message->samples[0];
      EXPECT_EQ(sample.pulse, pulse - 1);
      EXPECT_EQ(sample.gap, 0);
      EXPECT_EQ(sample.mid_ns, at - kMs);
      EXPECT_EQ(message->run, kRun);
      EXPECT_EQ(sample.left.fine_mark, pulse == 5 ? Mark::no_image : Mark::good) << pulse - 1;
      EXPECT_EQ(sample.left.coarse_mark, pulse == 5 ? Mark::no_image : Mark::good) << pulse - 1;
      EXPECT_EQ(sample.right.fine_mark, Mark::good) << pulse - 1;
      EXPECT_EQ((sample.flags & live::kInStep) != 0, pulse != 5);
    }
    rig.end();
    const auto counts = rig.tracker->counts();
    EXPECT_EQ(counts.eyes[0].incomplete, 1U);
    EXPECT_EQ(counts.eyes[1].incomplete, 0U);
    EXPECT_EQ(counts.eyes[0].images, 7U) << "the whole ones";
    EXPECT_EQ(counts.eyes[1].images, 8U);
    for (const auto& eye : counts.eyes) EXPECT_EQ(eye.late + eye.repeated, 0U);
    EXPECT_EQ(counts.new_runs, 0U);
    EXPECT_EQ(counts.without_sample, 0U);
    EXPECT_EQ(seen.finds, 15U);
    EXPECT_FALSE(seen.found.contains({Eye::left, 4}));
    EXPECT_EQ(seen.looked, seen.found);
    recorder.close();
    ASSERT_TRUE(recorder.wait(30s));
    EXPECT_EQ(recorder.counts().eyes[0].images, 7U) << "nor is it in the video";
    const RowsOnDisk rows(folder.session());
    ASSERT_EQ(rows.size(), 8U);
    for (std::size_t k = 0; k < 8; ++k) {
      EXPECT_EQ(rows.at(k, "pulse"), k + 1);
      EXPECT_EQ(rows.at(k, "left_came"), k + 1 != 4) << k + 1;
      EXPECT_EQ(rows.at(k, "right_came"), 1U);
    }
    EXPECT_EQ(text(folder.session() / "events.jsonl").find("camera_clock_set"), std::string::npos);
    EXPECT_EQ(text(folder.session() / "events.jsonl").find("trigger_unsure"), std::string::npos);
  }
}

TEST(Broken, both_eyes_leave_a_pulse_without_a_sample) {
  SteppedClock clock;
  Seen seen;
  Rig rig(seen.with({.in_step = true, .clock = clock}));
  const Picture picture = eye();
  for (std::uint64_t pulse = 1; pulse <= 5; ++pulse) {
    if (pulse == 3) rig.left->give_broken(3 * kMs), rig.right->give_broken(3 * kMs);
    else rig.both(pulse, static_cast<std::int64_t>(pulse) * kMs, picture);
  }
  rig.end();
  for (const auto& [pulse, gap] : {std::pair{1, 0}, {2, 0}, {4, 1}, {5, 0}}) {
    const auto message = rig.message();
    ASSERT_TRUE(message);
    EXPECT_EQ(message->samples[0].pulse, static_cast<std::uint64_t>(pulse));
    EXPECT_EQ(message->samples[0].gap, gap);
    EXPECT_EQ(message->samples[0].left.fine_mark, Mark::good);
    EXPECT_EQ(message->samples[0].right.fine_mark, Mark::good);
  }
  EXPECT_FALSE(rig.cable.take());
  const auto counts = rig.tracker->counts();
  for (const auto& eye : counts.eyes) EXPECT_EQ(std::pair(eye.images, eye.incomplete), std::pair(std::uint64_t{4}, std::uint64_t{1}));
  EXPECT_EQ(counts.without_sample, 1U);
  EXPECT_EQ(seen.finds, 8U);
}

/// The first of all, and the first after the count started over: the next whole image starts its count in its place.
TEST(Broken, the_first_of_a_count_leaves_the_rest_in_place) {
  SteppedClock clock;
  Rig rig({.in_step = true, .clock = clock});
  const Picture picture = eye();
  std::int64_t at = 0;
  const auto left_broken = [&](std::uint64_t pulse) { rig.left->give_broken(at += kMs), rig.right->give(pulse, at, picture); };
  left_broken(900), rig.both(901, at += kMs, picture), rig.both(902, at += kMs, picture);
  left_broken(1), rig.both(2, at += kMs, picture), rig.both(3, at += kMs, picture);
  rig.end();
  std::vector<std::uint32_t> runs;
  for (const std::uint64_t pulse : {900, 901, 902, 1, 2, 3}) {
    const auto message = rig.message();
    ASSERT_TRUE(message) << pulse;
    runs.push_back(message->run);
    const Sample& sample = message->samples[0];
    EXPECT_EQ(sample.pulse, pulse);
    EXPECT_EQ(sample.gap, 0);
    EXPECT_EQ(sample.left.fine_mark, pulse == 900 || pulse == 1 ? Mark::no_image : Mark::good) << pulse;
    EXPECT_EQ(sample.right.fine_mark, Mark::good) << pulse;
  }
  EXPECT_EQ(runs, (std::vector{kRun, kRun, kRun, runs[3], runs[3], runs[3]}));
  EXPECT_NE(runs[3], kRun);
  EXPECT_EQ(rig.tracker->counts().new_runs, 1U);
  EXPECT_EQ(rig.tracker->counts().eyes[0].late, 0U);
}

/// A camera that gives nothing but incomplete images never says that it waited, and holds up no change and no recording's end.
TEST(Broken, nothing_but_broken_images_holds_no_change_up) {
  const Folder folder;
  Recorder recorder(folder.places(), two_eyes(), Keep::full, roomy(), real_clock());
  Rig rig({.recorder = &recorder});
  const Picture picture = eye();
  const auto settled = [&] { return comes([&] { return rig.tracker->settled(); }); };
  rig.both(1, real_clock().now(), picture);
  ASSERT_TRUE(rig.message());
  rig.left->only_broken(true);
  ASSERT_TRUE(rig.tracker->change({{}, {}, 8}));
  EXPECT_TRUE(settled()) << "the settings";
  rig.right->give(2, real_clock().now(), picture);
  const auto message = rig.message();
  ASSERT_TRUE(message);
  EXPECT_EQ(message->settings, 8U);
  EXPECT_EQ(message->samples[0].left.fine_mark, Mark::no_image);
  EXPECT_EQ(message->samples[0].right.fine_mark, Mark::good);
  ASSERT_TRUE(rig.tracker->record(nullptr));
  EXPECT_TRUE(settled()) << "the recording's end";
  recorder.close();
  EXPECT_TRUE(recorder.wait(30s));
  // Both eyes so.
  rig.right->only_broken(true);
  ASSERT_TRUE(rig.tracker->change({{}, {}, 9}));
  EXPECT_TRUE(settled()) << "neither eye has a whole image";
  EXPECT_GT(rig.tracker->counts().eyes[0].incomplete, 0U);
  rig.left->only_broken(false), rig.right->only_broken(false);
  rig.both(3, real_clock().now(), picture);
  const auto after = rig.message();
  ASSERT_TRUE(after);
  EXPECT_EQ(after->settings, 9U);
  EXPECT_EQ(after->samples[0].pulse, 3U);
  // Its image came whole. On this clock a slow machine may find on it too late for the pair, which is another matter.
  EXPECT_NE(after->samples[0].left.fine_mark, Mark::no_image) << "whole again";
  EXPECT_TRUE(comes([&] { return rig.images(Eye::left) == 2; }));
  rig.end();
  EXPECT_TRUE(recorder.closed());
  EXPECT_EQ(RowsOnDisk(folder.session()).size(), 2U);
}

/// As long as `Waited` takes, and no sooner: a tenth of a second of nothing but incomplete images. Until then the next image may be whole,
/// and belong before the change.
TEST(Broken, a_change_waits_a_tenth_of_a_second_for_a_whole_image) {
  SteppedClock clock(kMs);
  Rig rig({.clock = clock});
  rig.left->never_waits(true);  // so nothing here may leave before `rig.end`, not even a failure
  rig.both(1, kMs, eye());
  EXPECT_TRUE(rig.message());
  EXPECT_TRUE(rig.tracker->change({{}, {}, 8}));
  std::uint64_t given = 0;
  const auto broken_at = [&](std::int64_t ms) {
    clock.wait_until(ms * kMs);
    rig.left->give_broken(ms * kMs);
    ++given;
    return comes([&] { return rig.tracker->counts().eyes[0].incomplete == given; });
  };
  EXPECT_TRUE(broken_at(150));  // the first of its run, however long ago the last whole one was
  EXPECT_TRUE(broken_at(249));
  std::this_thread::sleep_for(300ms);
  EXPECT_FALSE(rig.tracker->settled()) << "99 ms of them";
  EXPECT_TRUE(broken_at(250));
  EXPECT_TRUE(comes([&] { return rig.tracker->settled(); }));
  rig.end();
}

/// The left's thread was held up for 150 ms while its images waited in the camera's queue, and the first of them is incomplete. The right
/// has passed the change. The left's whole images from before it are still found on: one incomplete image is no silence.
TEST(Broken, one_after_a_long_gap_gives_up_no_whole_image_behind_it) {
  SteppedClock clock(kMs);
  Seen seen;
  Rig rig(seen.with({.clock = clock}));
  const Picture picture = eye();
  rig.left->never_waits(true);  // so nothing here may leave before `rig.end`, not even a failure
  rig.both(1, kMs, picture);
  EXPECT_TRUE(comes([&] { return rig.images(Eye::left) == 1; }));
  for (std::uint64_t pulse = 2; pulse <= 6; ++pulse) rig.right->give(pulse, static_cast<std::int64_t>(pulse) * kMs, picture);
  EXPECT_TRUE(comes([&] { return rig.images(Eye::right) == 6; }));
  EXPECT_TRUE(rig.tracker->change({{}, {}, 8}));
  clock.wait_until(151 * kMs);
  rig.left->give_broken(2 * kMs);
  EXPECT_TRUE(comes([&] { return rig.tracker->counts().eyes[0].incomplete == 1; }));
  std::this_thread::sleep_for(50ms);  // time to go over, for a tracker that would
  for (std::uint64_t pulse = 3; pulse <= 6; ++pulse) {
    rig.left->give(pulse, static_cast<std::int64_t>(pulse) * kMs, picture);
    EXPECT_TRUE(comes([&] {
      const std::lock_guard hold(seen.mutex);
      return seen.found.contains({Eye::left, pulse}) || rig.images(Eye::left) == pulse - 1;
    }));
    std::this_thread::sleep_for(20ms);  // the finder takes the newest: one at a time
  }
  rig.end();
  for (std::uint64_t pulse = 3; pulse <= 6; ++pulse) EXPECT_TRUE(seen.found.contains({Eye::left, pulse})) << pulse;
}

/// An image without a time of its camera's takes its back end's count, one broken or not, and its sample is timed by its arrival.
TEST(Broken, a_camera_that_gives_no_time_is_placed_by_its_count) {
  const Folder folder;
  SteppedClock clock;
  Recorder recorder(folder.places(), two_eyes(), Keep::full, roomy(), clock);
  Rig rig({.in_step = true, .clock = clock, .recorder = &recorder});
  const Picture picture = eye();
  for (std::uint64_t pulse = 1; pulse <= 6; ++pulse) {
    const std::int64_t at = static_cast<std::int64_t>(pulse) * kMs;
    if (pulse == 3) rig.left->give_broken(at);
    else rig.left->give(pulse, at, picture, live::Barcode::unknown, kCameraTimeUnknown);
    rig.right->give(pulse, at, picture);
  }
  rig.end();
  for (std::uint64_t pulse = 1; pulse <= 6; ++pulse) {
    const auto message = rig.message();
    ASSERT_TRUE(message);
    const Sample& sample = message->samples[0];
    EXPECT_EQ(sample.pulse, pulse);
    EXPECT_EQ(sample.mid_ns, static_cast<std::int64_t>(pulse) * kMs);
    EXPECT_TRUE(sample.flags & live::kArrivalTime);
    EXPECT_EQ(sample.left.fine_mark, pulse == 3 ? Mark::no_image : Mark::good);
  }
  recorder.close();
  ASSERT_TRUE(recorder.wait(30s));
  const RowsOnDisk rows(folder.session());
  ASSERT_EQ(rows.size(), 6U);
  for (std::size_t k = 0; k < 6; ++k) {
    EXPECT_EQ(rows.at<std::int64_t>(k, "left_camera_ns"), k == 2 ? 0 : kCameraTimeUnknown) << k;
    EXPECT_EQ(rows.at(k, "left_came"), k != 2);
  }
  EXPECT_NE(text(folder.session() / "events.jsonl").find("gave no time of its own"), std::string::npos);
}

/// What a run in step sent, as text, one for each sample: the same images give the same samples, at the same times.
struct Played {
  struct One {
    std::uint64_t pulse;
    std::int64_t mid_ns, sent_ns;
    Mark left, right;
    bool operator==(const One&) const = default;
  };
  std::vector<One> samples;
  Tracker::Counts counts;
};

constexpr std::int64_t kStart = 1'000 * kMs;

Played played(const std::array<Faults, 2>& faults, std::uint64_t slow_at = 0) {
  SteppedClock clock(kStart);
  SocketPair cable;
  std::atomic<std::uint64_t> read{0};
  std::atomic<const Tracker*> running{nullptr};
  const auto camera = [&](std::size_t k) {
    return TrackedEye{std::make_unique<SimCamera>(at_rate(), std::vector<Picture>{eye()}, 1000, faults[k], clock), {}, {}};
  };
  Tracker tracker(camera(0), camera(1), std::make_unique<Sender>(cable.give(), live::Message{}), kRun,
                  {.in_step = true, .clock = clock, .before_finding = [&](Eye, std::uint64_t pulse) {
                     const Tracker* const sends = running;
                     while (sends && sends->counts().send.sent > read + 3) std::this_thread::sleep_for(10us);  // a socket here holds few
                     if (slow_at != 0 && pulse % slow_at == 0) std::this_thread::sleep_for(2ms);
                   }});
  running = &tracker;
  tracker.start();
  Played out;
  const auto take = [&] {
    while (const auto message = cable.take()) {
      const Sample& s = message->samples[0];
      out.samples.push_back({s.pulse, s.mid_ns, message->sent_ns, s.left.fine_mark, s.right.fine_mark});
      ++read;
    }
  };
  for (int k = 0; k < 60'000 && !tracker.wait(1ms); ++k) take();
  EXPECT_TRUE(tracker.wait(0ms)) << "it hangs";
  take();
  out.counts = tracker.counts();
  return out;
}

/// Every pulse that some eye has a whole image of has its sample, with that eye's image and the time it came, and it is sent within
/// so many periods, however slow a finder is.
void in_step_with(const std::array<Faults, 2>& faults, std::uint64_t images, std::int64_t periods) {
  const Played one = played(faults), slow = played(faults, 7);
  EXPECT_EQ(one.samples, slow.samples) << "the same images, the same samples";
  std::size_t next = 0;
  std::array<std::uint64_t, 2> broken{};
  for (std::uint64_t pulse = 0; pulse < images; ++pulse) {
    std::array<bool, 2> whole{};
    for (std::size_t k = 0; k < 2; ++k) {
      whole[k] = !faults[k].drops(pulse) && !faults[k].breaks(pulse);
      broken[k] += !faults[k].drops(pulse) && faults[k].breaks(pulse);
    }
    if (!whole[0] && !whole[1]) continue;
    ASSERT_LT(next, one.samples.size()) << pulse;
    const Played::One& sample = one.samples[next++];
    ASSERT_EQ(sample.pulse, pulse);
    ASSERT_EQ(sample.mid_ns, kStart + static_cast<std::int64_t>(pulse) * kMs);
    ASSERT_GE(sample.sent_ns, sample.mid_ns);
    ASSERT_LE(sample.sent_ns, sample.mid_ns + periods * kMs) << pulse;
    ASSERT_EQ(sample.left == Mark::no_image, !whole[0]) << pulse;
    ASSERT_EQ(sample.right == Mark::no_image, !whole[1]) << pulse;
  }
  EXPECT_EQ(next, one.samples.size());
  for (std::size_t k = 0; k < 2; ++k) {
    EXPECT_EQ(one.counts.eyes[k].incomplete, broken[k]);
    EXPECT_EQ(one.counts.eyes[k].late, 0U);
  }
}

TEST(Broken, in_step_some_of_one_eye) { in_step_with({Faults{.die_at = 300, .broken_every = 3}, Faults{.die_at = 300}}, 300, 1); }
TEST(Broken, in_step_some_of_both_eyes) {
  in_step_with({Faults{.die_at = 300, .broken_every = 3, .rng_seed = 1}, Faults{.die_at = 300, .broken_every = 4, .rng_seed = 2}}, 300, 2);
}
TEST(Broken, in_step_with_drops_too) {
  in_step_with({Faults{.drop_every = 5, .die_at = 300, .broken_every = 4, .rng_seed = 1}, Faults{.drop_every = 6, .die_at = 300, .broken_every = 3, .rng_seed = 2}},
               300, 4);
}
/// An eye with nothing but broken images runs no further ahead than the other eye's samples allow.
TEST(Broken, in_step_all_of_one_eye) {
  in_step_with({Faults{.die_at = 300, .broken_every = 1}, Faults{.die_at = 300}}, 300, 1);
  in_step_with({Faults{.die_at = 300}, Faults{.die_at = 300, .broken_every = 1}}, 300, 1);
}
/// Its images come within a pair's wait of the other's, too soon to end that: it goes on by itself, or each would wait for the other.
TEST(Broken, in_step_all_of_one_eye_and_a_little_late) {
  in_step_with({Faults{.late_every = 1, .late_ms = 0.4, .die_at = 300, .broken_every = 1}, Faults{.die_at = 300}}, 300, 2);
}
TEST(Broken, in_step_all_of_both_eyes) {
  in_step_with({Faults{.die_at = 300, .broken_every = 1}, Faults{.die_at = 300, .broken_every = 1}}, 300, 1);
}
/// The other eye's camera stands still, or is gone sooner: nobody waits for it.
TEST(Broken, in_step_beside_a_camera_that_stands_still_or_ends) {
  for (const bool dies : {true, false}) {
    Faults other;
    (dies ? other.die_at : other.freeze_at) = 5;
    if (!dies) other.die_at = std::nullopt;
    const Folder unused;
    SteppedClock clock(kStart);
    UdpEnd listener;
    const auto camera = [&](const Faults& faults) {
      return TrackedEye{std::make_unique<SimCamera>(at_rate(), std::vector<Picture>{eye()}, 1000, faults, clock), {}, {}};
    };
    Tracker tracker(camera({.die_at = 200, .broken_every = 1}), camera(other),
                    std::make_unique<Sender>("127.0.0.1:" + std::to_string(listener.port()), live::Message{}), kRun,
                    {.in_step = true, .clock = clock});
    tracker.start();
    EXPECT_TRUE(comes([&] { return tracker.over(Eye::left).has_value(); })) << dies;
    EXPECT_EQ(tracker.counts().eyes[0].incomplete, 200U);
    EXPECT_EQ(tracker.counts().eyes[1].images, 5U);
  }
}

/// A change made while one simulated camera gives only broken images is taken up in its time, a tenth of a second of the simulation's.
TEST(Broken, in_step_a_change_is_taken_up_too) {
  SteppedClock clock(kStart);
  UdpEnd listener;
  const auto camera = [&](const Faults& faults) {
    return TrackedEye{std::make_unique<SimCamera>(at_rate(), std::vector<Picture>{eye()}, 1000, faults, clock), {}, {}};
  };
  Tracker tracker(camera({.broken_every = 1}), camera({}), std::make_unique<Sender>("127.0.0.1:" + std::to_string(listener.port()), live::Message{}),
                  kRun, {.in_step = true, .clock = clock});
  tracker.start();
  ASSERT_TRUE(comes([&] { return tracker.counts().eyes[1].images > 10; }));
  ASSERT_TRUE(tracker.change({{}, {}, 8}));
  EXPECT_TRUE(comes([&] { return tracker.settled(); }));
}

}  // namespace
}  // namespace xgaze
