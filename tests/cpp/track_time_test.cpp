// What time the samples carry, and what they say of it, at every moment: through the tracker's threads, in step, on
// a simulated clock. The rig's clock is here whatever the test says it is.
#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <thread>
#include <vector>

#include "plain_eye.hpp"
#include "socket_pair.hpp"
#include "xgaze/track.hpp"

namespace xgaze {
namespace {

using namespace std::chrono_literals;

constexpr std::int64_t kMs = 1'000'000, kSecond = 1'000'000'000;
constexpr std::int64_t kPeriod = 5 * kMs, kExposure = 4 * kMs;
constexpr std::int64_t kStart = 1'000 * kSecond;

struct Got {
  std::uint64_t pulse;
  std::uint32_t run;
  std::int64_t sent_ns;
  live::Sample sample;
  std::int64_t period = kPeriod, exposure = kExposure;
  // Of the exposure, ours: a simulated image is here as its exposure ends, the first one as the camera is armed.
  std::int64_t start() const { return kStart + static_cast<std::int64_t>(pulse) * period - exposure; }
  bool trusted() const { return sample.flags & live::kClockTrusted; }
  bool arrival() const { return sample.flags & live::kArrivalTime; }
};

struct Asked {
  std::function<std::int64_t(std::int64_t ours)> rig;  // the rig's clock
  std::function<bool(std::int64_t ours)> answers = [](std::int64_t) { return true; };
  // A simulated camera's image is here the moment its exposure ends: no delay after the end.
  std::array<std::optional<ImageDelay>, 2> delays{ImageDelay{0, 0}, ImageDelay{0, 0}};
  double seconds = 3;
  std::uint64_t left_drops_every = 0;
  std::uint64_t rate = 200;            // images a second
  std::int64_t exposure = kExposure;
  double late_ms = 0;                  // every image comes so long after its exposure ends: the camera's delay
  std::uint64_t right_missed_first = 0;  // triggers the right camera missed before its first image
  double right_slower_ms = 0;            // and how much later than the left's each of its images comes
};

/// Every sample of a run of the tracker, at 200 images a second unless asked, the rig answering every 0.1 s.
std::pair<std::vector<Got>, Tracker::Counts> played(const Asked& asked) {
  SteppedClock clock(kStart);
  SocketPair cable;
  const auto images = static_cast<std::uint64_t>(asked.seconds * static_cast<double>(asked.rate));
  const std::int64_t period = kSecond / static_cast<std::int64_t>(asked.rate);
  const auto tracked = [&](std::size_t eye) {
    const CameraFacts facts{"test", kWide, kHigh, 9, kUm, static_cast<double>(asked.rate), static_cast<double>(asked.exposure) / kMs,
                            8, 4.7, 19557, 0.1, 0.2, 35, 25, asked.delays[eye]};
    const double late_ms = asked.late_ms + (eye == 1 ? asked.right_slower_ms : 0);
    const Faults faults{.drop_every = eye == 0 ? asked.left_drops_every : 0, .late_every = late_ms > 0 ? 1U : 0U,
                        .late_ms = late_ms, .die_at = images, .missed_first = eye == 1 ? asked.right_missed_first : 0};
    return TrackedEye{std::make_unique<SimCamera>(facts, std::vector<Picture>{Picture(kWide * kHigh, 20)}, static_cast<double>(asked.rate),
                                                  faults, clock),
                      {}, {}};
  };
  NewestMap map;
  ClockPair clocks;
  std::atomic<std::uint64_t> read{0};
  Tracker tracker(tracked(0), tracked(1), std::make_unique<Sender>(cable.give(), live::Message{}), 7,
                  {.in_step = true, .clock = clock, .rig_time = &map, .before_finding = [&](Eye eye, std::uint64_t pulse) {
                     while (pulse > read + 2) std::this_thread::sleep_for(10us);  // a socket here holds five
                     const std::int64_t now = kStart + static_cast<std::int64_t>(pulse) * period;
                     if (eye != Eye::left || pulse % (asked.rate / 10) != 0 || !asked.answers(now)) return;
                     clocks.offer(now - 200'000, asked.rig(now - 100'000), asked.rig(now - 90'000), now);
                     map.give(clocks.map());
                   }});
  tracker.start();
  std::vector<Got> got;
  while (got.size() < images) {
    const auto message = cable.take(10);
    if (!message) break;
    got.push_back({message->samples[0].pulse, message->run, message->sent_ns, message->samples[0], period, asked.exposure});
    read = got.back().pulse;
  }
  while (!tracker.wait(10s)) {
  }
  EXPECT_EQ(got.size(), images);
  return {got, tracker.counts()};
}

/// What holds in any run of samples, whatever the clocks did.
void expect_onward(const std::vector<Got>& got) {
  for (const Got& one : got) {  // no eye box, so nothing is said of the pulses, with the clock trusted or not
    EXPECT_EQ(one.sample.left.pulse_mark, live::PulseMark::not_stated) << one.pulse;
    EXPECT_EQ(one.sample.right.pulse_mark, live::PulseMark::not_stated) << one.pulse;
  }
  for (std::size_t k = 1; k < got.size(); ++k) {
    EXPECT_GE(got[k].sent_ns, got[k].sample.mid_ns) << k;
    EXPECT_FALSE(got[k].trusted() && got[k].arrival()) << k;
    EXPECT_EQ(got[k].arrival(), got[k].sample.error_ns == live::kErrorUnknown) << k;
    if (got[k].run != got[k - 1].run) continue;
    EXPECT_GT(got[k].sample.mid_ns, got[k - 1].sample.mid_ns) << k;
    EXPECT_GE(got[k].sent_ns, got[k - 1].sent_ns) << k;
  }
}

std::vector<std::uint32_t> runs(const std::vector<Got>& got) {
  std::vector<std::uint32_t> out;
  for (const Got& one : got) {
    if (out.empty() || out.back() != one.run) out.push_back(one.run);
  }
  return out;
}

TEST(TrackerTime, is_the_rigs_once_the_rig_has_answered) {
  const auto rig = [](std::int64_t ours) { return ours + 37 * kSecond; };
  const auto [got, counts] = played({.rig = rig, .answers = [](std::int64_t ours) { return ours >= kStart + 800 * kMs; }});
  expect_onward(got);
  std::int64_t first = 0;
  std::uint64_t untrusted = 0;
  for (const Got& one : got) {
    untrusted += !one.trusted();
    if (one.start() < kStart + 795 * kMs) {
      EXPECT_TRUE(one.arrival());
      EXPECT_FALSE(one.trusted());
      EXPECT_EQ(one.sample.mid_ns, one.start() + kExposure) << "this PC's, as it came";
      EXPECT_EQ(one.run, 7U);
    } else if (one.start() > kStart + 805 * kMs) {
      EXPECT_FALSE(one.arrival()) << one.pulse;
      const std::int64_t off = std::abs(one.sample.mid_ns - rig(one.start() + kExposure / 2));
      EXPECT_LE(off, one.sample.error_ns) << one.pulse;
      EXPECT_LT(one.sample.error_ns, one.start() > kStart + 2 * kSecond ? 300'000U : kMs) << "the rates are not known yet";
      EXPECT_GE(one.sample.error_ns, 95'000U) << "half the round trip";
      EXPECT_LE(std::abs(one.sent_ns - rig(one.start() + kExposure)), 2 * kMs + 300'000);
      EXPECT_NE(one.run, 7U);
      if (one.trusted() && first == 0) first = one.start();
      EXPECT_EQ(one.trusted(), first != 0) << "and then for good";
    }
  }
  EXPECT_NEAR(static_cast<double>(first - kStart), 1'700.0 * kMs, 10.0 * kMs) << "ten answers";
  EXPECT_EQ(runs(got).size(), 2U) << "another time is another run";
  EXPECT_EQ(counts.new_times, 1U);
  EXPECT_EQ(counts.new_runs, 0U) << "which counts pulses that start over";
  EXPECT_EQ(counts.untrusted, untrusted);
  EXPECT_EQ(counts.apart, 0U);
  EXPECT_EQ(counts.send.refused, 0U);
}

TEST(TrackerTime, a_silent_rig_is_not_trusted_and_samples_still_go) {
  const auto rig = [](std::int64_t ours) { return ours + 37 * kSecond; };
  const std::int64_t last = kStart + 2 * kSecond;
  const auto [got, counts] = played({.rig = rig, .answers = [&](std::int64_t ours) { return ours <= last; }, .seconds = 6});
  expect_onward(got);
  for (std::size_t k = 0; k < got.size(); ++k) {
    const Got& one = got[k];
    if (one.start() <= last) continue;
    const std::int64_t middle = one.start() + kExposure / 2;
    EXPECT_EQ(one.trusted(), middle <= last + 2 * kSecond) << one.pulse;
    EXPECT_FALSE(one.arrival());
    // A camera's own part of it is a little saw, so over half a second.
    if (one.start() > last + kSecond / 2) {
      EXPECT_GT(one.sample.error_ns, got[k - 100].sample.error_ns) << "the error grows";
    }
    EXPECT_LE(std::abs(one.sample.mid_ns - rig(middle)), one.sample.error_ns);
  }
  EXPECT_EQ(runs(got).size(), 1U);
}

/// Back 10 ms: the samples go on at half speed until the rig's clock has caught up, and say by how much they lead.
TEST(TrackerTime, a_rigs_clock_set_back_a_little_never_turns_the_samples_back) {
  const std::int64_t at = kStart + 3 * kSecond + 50 * kMs;
  const auto rig = [&](std::int64_t ours) { return ours + 37 * kSecond - (ours >= at ? 10 * kMs : 0); };
  const auto [got, counts] = played({.rig = rig, .seconds = 8});
  expect_onward(got);
  std::int64_t off = 0, back = 0, caught_up = 0;
  for (const Got& one : got) {
    if (one.start() < at) continue;
    const std::int64_t wrong = std::abs(one.sample.mid_ns - rig(one.start() + kExposure / 2));
    if (!off && !one.trusted()) off = one.start();
    if (off && !back && one.trusted()) back = one.start();
    if (off) {
      EXPECT_LE(wrong, one.sample.error_ns) << one.pulse;
      if (!caught_up && one.sample.error_ns < kMs) caught_up = one.start();
    }
  }
  EXPECT_LE(off - at, 60 * kMs);
  EXPECT_GT(back, off);
  EXPECT_LT(back - at, 5 * kSecond);
  EXPECT_NEAR(static_cast<double>(caught_up - off), 20.0 * kMs, 5.0 * kMs);
  EXPECT_EQ(runs(got).size(), 1U) << "no new run for so little";
}

TEST(TrackerTime, a_rig_started_again_is_a_new_run) {
  const std::int64_t at = kStart + 3 * kSecond + 50 * kMs;
  const auto rig = [&](std::int64_t ours) { return ours >= at ? ours - at + 20 * kSecond : ours + 37 * kSecond; };
  const auto [got, counts] = played({.rig = rig, .seconds = 8});
  expect_onward(got);
  EXPECT_EQ(runs(got).size(), 2U);
  EXPECT_EQ(counts.new_times, 1U);
  EXPECT_TRUE(got.back().trusted());
  EXPECT_LE(std::abs(got.back().sample.mid_ns - rig(got.back().start() + kExposure / 2)), got.back().sample.error_ns);
}

TEST(TrackerTime, with_a_camera_whose_way_here_is_not_stated_it_is_the_arrival) {
  const auto rig = [](std::int64_t ours) { return ours + 37 * kSecond; };
  const auto [got, counts] = played({.rig = rig, .delays = {}});
  expect_onward(got);
  for (const Got& one : got) {
    EXPECT_TRUE(one.arrival());
    EXPECT_FALSE(one.trusted());
    if (one.pulse > 5) {
      EXPECT_NEAR(static_cast<double>(one.sample.mid_ns), static_cast<double>(rig(one.start() + kExposure)), 200'000) << "on the rig's clock all the same";
    }
  }
  EXPECT_EQ(counts.untrusted, got.size());
}

TEST(TrackerTime, of_two_cameras_the_surer_one_is_believed) {
  const auto rig = [](std::int64_t ours) { return ours + 37 * kSecond; };
  const ImageDelay sure{0, 0}, vague{0, kMs + 500'000};
  for (const auto& delays : std::vector<std::array<std::optional<ImageDelay>, 2>>{{sure, vague}, {vague, sure}, {std::nullopt, sure}, {sure, std::nullopt}}) {
    const auto [got, counts] = played({.rig = rig, .delays = delays});
    expect_onward(got);
    EXPECT_TRUE(got.back().trusted());
    EXPECT_LT(got.back().sample.error_ns, 300'000U);
    EXPECT_EQ(counts.apart, 0U);
  }
}

/// The truth here is at the very start of what the camera's file allows: the guess is in the middle, half a ms off.
TEST(TrackerTime, what_the_cameras_file_leaves_open_is_in_the_error) {
  const auto rig = [](std::int64_t ours) { return ours + 37 * kSecond; };
  const ImageDelay vague{0, kMs};
  const auto [got, counts] = played({.rig = rig, .delays = {vague, vague}});
  expect_onward(got);
  EXPECT_TRUE(got.back().trusted());
  for (const Got& one : got) {
    if (one.arrival()) continue;
    const std::int64_t off = std::abs(one.sample.mid_ns - rig(one.start() + kExposure / 2));
    EXPECT_GT(off, 300'000) << one.pulse;
    EXPECT_LE(off, one.sample.error_ns) << one.pulse;
  }
}

/// The left camera knows when it exposed, the right one does not. Without a left image there is no middle, and above
/// all not the one of the pulse that had its place before.
TEST(TrackerTime, a_pulse_the_sure_camera_missed_has_its_arrival) {
  const auto rig = [](std::int64_t ours) { return ours + 37 * kSecond; };
  const auto [got, counts] = played({.rig = rig, .delays = {ImageDelay{0, 0}, std::nullopt}, .left_drops_every = 10});
  expect_onward(got);
  std::uint64_t arrivals = 0;
  for (const Got& one : got) {
    if (one.start() < kStart + 2 * kSecond) continue;
    EXPECT_EQ(one.arrival(), one.pulse % 10 == 9) << one.pulse;
    EXPECT_EQ(one.trusted(), !one.arrival()) << one.pulse;
    if (one.arrival()) {
      EXPECT_NEAR(static_cast<double>(one.sample.mid_ns), static_cast<double>(rig(one.start() + kExposure)), 2'000'000) << one.pulse;
    }
    arrivals += one.arrival();
  }
  EXPECT_EQ(arrivals, 20U);
}

/// At 1000/s with a camera that takes 1.2 ms to bring an image, the rig answering from the start: for the half second the cameras'
/// clocks are learned the samples carry their arrivals, and then their exposures' middles, 1.675 ms earlier each, in the same run.
/// The times still go forward, never by less than half a period, and none is refused; also where a pulse the left camera missed
/// has only an arrival (the right camera's delay not stated), and where the right camera's middle stands in for it.
TEST(TrackerTime, at_1000_a_second_middles_after_arrivals_never_repeat_a_time) {
  const auto rig = [](std::int64_t ours) { return ours + 37 * kSecond; };
  const ImageDelay delay{1'200'000, 1'200'000};
  for (const auto& delays : std::vector<std::array<std::optional<ImageDelay>, 2>>{{delay, delay}, {delay, std::nullopt}}) {
    const auto [got, counts] = played({.rig = rig, .delays = delays, .seconds = 2, .left_drops_every = 97, .rate = 1000,
                                       .exposure = 950'000, .late_ms = 1.2});
    expect_onward(got);
    std::uint64_t switches = 0, dropped = 0;
    for (std::size_t k = 1; k < got.size(); ++k) {
      dropped += got[k].pulse % 97 == 96;
      if (got[k].run != got[k - 1].run) continue;
      switches += got[k - 1].arrival() && !got[k].arrival();
      EXPECT_GE(got[k].sample.mid_ns - got[k - 1].sample.mid_ns, 500'000) << k << ": never bunched up, a speed would look infinite";
    }
    EXPECT_GE(switches, delays[1] ? 1U : 10U) << "arrivals gave way to middles within a run";
    EXPECT_GE(dropped, 15U);
    EXPECT_TRUE(got.back().trusted());
    EXPECT_LE(std::abs(got.back().sample.mid_ns - rig(got.back().start() + got.back().exposure / 2)), got.back().sample.error_ns);
    EXPECT_EQ(counts.send.refused, 0U);
  }
}

/// One exposure cannot be at two times: what is stated of one camera is wrong, and no one can say which.
TEST(TrackerTime, two_cameras_that_disagree_are_neither_believed) {
  const auto rig = [](std::int64_t ours) { return ours + 37 * kSecond; };
  const auto [got, counts] = played({.rig = rig, .delays = {ImageDelay{0, 0}, ImageDelay{kMs, kMs}}});
  expect_onward(got);
  std::uint64_t alone = 0;
  for (const Got& one : got) {
    EXPECT_FALSE(one.trusted());
    if (one.sample.flags & live::kInStep) {
      EXPECT_EQ(alone, 0U) << "not taken back while they are apart";
      continue;
    }
    ++alone;  // the two eyes together are not to be used, and each by itself is as good as before
    EXPECT_EQ(one.sample.left.coarse_mark, got.front().sample.left.coarse_mark);
    EXPECT_EQ(one.sample.right.coarse_mark, got.front().sample.right.coarse_mark);
  }
  EXPECT_GT(counts.apart, 300U);
  EXPECT_GE(alone, counts.apart);
}

/// XY-092, case G2 of the behavioral comparison: the right camera missed the first trigger, so its count starts a trigger later
/// than the left's and each row pairs two exposures a trigger apart. Neither camera's way here is stated, so their clocks cannot
/// tell; how soon each camera's first images came can. From then on the two eyes are not together, as when the clocks say so.
TEST(TrackerTime, a_first_trigger_one_camera_missed_puts_the_eyes_apart) {
  const auto rig = [](std::int64_t ours) { return ours + 37 * kSecond; };
  for (const std::uint64_t missed : {0, 1, 2}) {
    const auto [got, counts] = played({.rig = rig, .delays = {std::nullopt, std::nullopt}, .seconds = 1, .right_missed_first = missed});
    expect_onward(got);
    std::uint64_t alone = 0;
    for (const Got& one : got) {
      const bool in_step = one.sample.flags & live::kInStep;
      alone += !in_step;
      if (one.pulse >= 40) {
        EXPECT_EQ(in_step, missed == 0) << missed << " missed, at " << one.pulse;
      }
    }
    EXPECT_EQ(counts.apart > 0, missed > 0) << missed;
    EXPECT_GE(alone, missed > 0 ? got.size() - 40 : 0U) << missed;
  }
}

/// Two cameras whose ways here differ by less than a quarter of a period are one trigger's. By a whole period (5 ms here) their
/// arrivals cannot tell them from a count started a trigger late, and they are said to be apart.
TEST(TrackerTime, a_camera_slower_than_the_other_is_apart_only_by_a_whole_period) {
  const auto rig = [](std::int64_t ours) { return ours + 37 * kSecond; };
  for (const double slower : {1.0, 5.0}) {
    const auto [got, counts] = played({.rig = rig, .delays = {std::nullopt, std::nullopt}, .seconds = 1, .right_slower_ms = slower});
    EXPECT_EQ(counts.apart > 0, slower == 5.0) << slower;
  }
}

}  // namespace
}  // namespace xgaze
