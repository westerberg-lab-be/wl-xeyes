// CLAUDE.md's hot path: from image to sent sample, and to the recorder's memory, nothing asks for more.
#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

#include "allocations.hpp"
#include "folder.hpp"
#include "plain_eye.hpp"
#include "roomy.hpp"
#include "socket_pair.hpp"
#include "xgaze/track.hpp"

namespace xgaze {
namespace {

using namespace std::chrono_literals;

/// Both eyes' images from the simulated camera, through every thread to a socket. In step, so all 10,000 of
/// each are found; some hold no eye, some an eye elsewhere, one in 50 never comes and one in 70 comes late. `stepped`: from
/// image 700 the left camera's clock is 0.6 of a period early, which its clock cannot place (`trigger_unsure`), and the right's
/// 3 periods, back (`camera_clock_set`). `broken_every`: one image in so many comes incomplete.
void through_every_thread(std::uint64_t images, Recorder* recorder, SteppedClock& clock, bool stepped = false, std::uint64_t broken_every = 0) {
  const CameraFacts facts{"test", kWide, kHigh, 9, kUm, 1000, 0.95, 8, 4.7, 19557, 0.1, 0.2, 35, 25};
  const std::vector<Picture> pictures{eye(), eye(), eye(203, 168), eye(), Picture(kWide * kHigh, 20), eye(), eye(260, 120)};
  std::array<std::uint64_t, 2> broken{};
  const auto camera = [&](std::uint64_t seed) {
    Faults faults{.drop_every = 50, .late_every = 70, .late_ms = 0.7, .die_at = images, .broken_every = broken_every, .rng_seed = seed};
    for (std::uint64_t k = 0; k < images; ++k) broken[seed - 1] += faults.breaks(k) && !faults.drops(k);
    if (stepped) faults.clock_step_at = 700, faults.clock_step_ns = seed == 1 ? -600'000 : -3'000'000;
    return std::make_unique<SimCamera>(facts, pictures, 1000, faults, clock);
  };
  UdpEnd listener;
  std::atomic<std::size_t> at_first{0};
  Tracker tracker({camera(1), {}, {}}, {camera(2), {}, {}},
                  std::make_unique<Sender>("127.0.0.1:" + std::to_string(listener.port()), live::Message{}), 1,
                  {.in_step = true, .clock = clock, .before_finding = [&](Eye, std::uint64_t) {
                     std::size_t none = 0;
                     at_first.compare_exchange_strong(none, allocations());
                   }, .recorder = recorder});
  tracker.start();
  while (!tracker.wait(10s)) {
  }
  const std::size_t at_last = allocations();
  EXPECT_EQ(at_last, at_first.load());

  const auto counts = tracker.counts();
  for (std::size_t k = 0; k < 2; ++k) {
    EXPECT_EQ(counts.eyes[k].images, images - images / 50 - broken[k]);
    EXPECT_EQ(counts.eyes[k].incomplete, broken[k]);
    EXPECT_EQ(broken[k] > 0, broken_every > 0);
  }
  EXPECT_GT(counts.eyes[0].late, 0U);
  EXPECT_EQ(counts.send.refused, 0U);
  if (broken_every == 0) {
    EXPECT_GT(counts.send.sent, images - images / 50);  // all but the pulses neither eye had
  }
}

TEST(NoAlloc, TenThousandImagesFromTheFirstOn) {
  SteppedClock clock(1'000'000'000);
  through_every_thread(10'000, nullptr, clock);
}

/// An image that came incomplete asks for no more than a whole one.
TEST(NoAlloc, NorForAnIncompleteImage) {
  SteppedClock clock(1'000'000'000);
  through_every_thread(2'000, nullptr, clock, false, 7);
}

Setup small_setup() {
  Setup setup;
  for (auto& eye : setup.eyes) eye.camera = {"test", kWide, kHigh, 9, kUm, 1000, 0.95, 8, 4.7, 19557, 0.1, 0.2, 35, 25};
  return setup;
}

/// The recorder's own threads, which write files, may ask. Its video is stopped at once: an image is 136 kB.
TEST(NoAlloc, NorWhileRecording) {
  const Folder folder;
  SteppedClock clock(1'000'000'000);
  RecordLimits limits = roomy();
  limits.at_thread_start = [] { leave_this_thread_out(); };
  Recorder recorder(folder.places(), small_setup(), Keep::full, limits, clock);
  recorder.stop_video("a test");
  through_every_thread(2'000, &recorder, clock, true);
  recorder.close();
  while (!recorder.wait(1s)) {
  }
  EXPECT_TRUE(recorder.closed());
  EXPECT_EQ(recorder.counts().rows, 2'000U);
  // The receiving threads told of the camera clocks through the recorder, and that asked for nothing either.
  const std::string events = text(folder.session() / "events.jsonl");
  EXPECT_NE(events.find("\"event\":\"trigger_unsure\""), std::string::npos);
  EXPECT_NE(events.find("\"event\":\"camera_clock_set\""), std::string::npos);
}

/// The same with the rig asked the time and every sample put on its clock: the asking thread is one of the path's.
void with_the_rigs_clock(Recorder* recorder, SteppedClock& clock) {
  constexpr std::uint64_t kImages = 2'000;
  const CameraFacts facts{"test", kWide, kHigh, 9, kUm, 1000, 0.95, 8, 4.7, 19557, 0.1, 0.2, 35, 25, ImageDelay{0, 0}};
  const std::vector<Picture> pictures{eye(), eye(203, 168)};
  UdpEnd listener;

  UdpEnd rig;
  std::atomic<bool> over{false};
  std::thread answering([&] {  // a rig whose clock stands still, to the tracker's time in step
    std::array<std::byte, 64> bytes;
    sockaddr_in from{};
    while (!over) {
      socklen_t size = sizeof from;
      const ssize_t got = recvfrom(rig.fd(), bytes.data(), bytes.size(), MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&from), &size);
      auto question = got < 0 ? std::nullopt : unpack_time(std::span(bytes).first(static_cast<std::size_t>(got)));
      if (!question) {
        std::this_thread::sleep_for(1ms);
        continue;
      }
      question->received = question->answered = question->sent;
      const auto answer = pack(*question);
      sendto(rig.fd(), answer.data(), answer.size(), 0, reinterpret_cast<const sockaddr*>(&from), size);
    }
  });
  std::function<void(const TimeExchange&)> each;
  if (recorder) each = [recorder](const TimeExchange& exchange) { recorder->exchange(exchange); };
  RigClock asking("127.0.0.1:" + std::to_string(rig.port()), each);
  asking.start();
  while (asking.counts().answered == 0) std::this_thread::yield();

  std::atomic<std::size_t> at_first{0};
  const auto camera = [&] { return std::make_unique<SimCamera>(facts, pictures, 1000, Faults{.die_at = kImages}, clock); };
  Tracker tracker({camera(), {}, {}}, {camera(), {}, {}},
                  std::make_unique<Sender>("127.0.0.1:" + std::to_string(listener.port()), live::Message{}), 1,
                  {.in_step = true, .clock = clock, .rig_time = &asking.map(), .before_finding = [&](Eye, std::uint64_t) {
                     std::size_t none = 0;
                     at_first.compare_exchange_strong(none, allocations());
                   }, .recorder = recorder});
  tracker.start();
  const std::uint64_t asked = asking.counts().asked;
  while (!tracker.wait(10s) || asking.counts().asked < asked + 2) {
  }
  const std::size_t at_last = allocations();
  EXPECT_EQ(at_last, at_first.load());
  EXPECT_EQ(tracker.counts().send.refused, 0U);
  EXPECT_EQ(listener.take()->samples[0].flags & live::kArrivalTime, live::kArrivalTime) << "half a second of images first";
  over = true;
  answering.join();
}

TEST(NoAlloc, WithTheRigsClock) {
  SteppedClock clock(1'000'000'000);
  with_the_rigs_clock(nullptr, clock);
}

/// Both at once, as a session runs: for the thread sanitizer too.
TEST(NoAlloc, WithTheRigsClockWhileRecording) {
  const Folder folder;
  SteppedClock clock(1'000'000'000);
  RecordLimits limits = roomy();
  limits.at_thread_start = [] { leave_this_thread_out(); };
  Recorder recorder(folder.places(), small_setup(), Keep::full, limits, clock);
  recorder.stop_video("a test");
  with_the_rigs_clock(&recorder, clock);
  recorder.close();
  while (!recorder.wait(1s)) {
  }
  EXPECT_TRUE(recorder.closed());
  const auto counts = recorder.counts();
  EXPECT_EQ(counts.rows, 2'000U);
  EXPECT_GE(counts.exchanges, 2U);
  EXPECT_EQ(counts.rows_lost + counts.exchanges_lost + counts.not_noted, 0U);
}

}  // namespace
}  // namespace xgaze
