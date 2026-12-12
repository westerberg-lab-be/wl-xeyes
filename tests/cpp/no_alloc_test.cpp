// CLAUDE.md's hot path: from image to sent sample, and to the recorder's memory, nothing asks for more.
#include <gtest/gtest.h>

#include <atomic>
#include <memory>
#include <vector>

#include "allocations.hpp"
#include "folder.hpp"
#include "plain_eye.hpp"
#include "socket_pair.hpp"
#include "xeyes/track.hpp"

namespace xeyes {
namespace {

using namespace std::chrono_literals;

/// Both eyes' images from the simulated camera, through every thread to a socket. In step, so all 10,000 of
/// each are found; some hold no eye, some an eye elsewhere, one in 50 never comes and one in 70 comes late.
void through_every_thread(std::uint64_t images, Recorder* recorder, SteppedClock& clock) {
  const CameraFacts facts{"test", kWide, kHigh, 9, kUm, 1000, 0.95, 8, 4.7, 19557, 0.1, 0.2, 35, 25};
  const std::vector<Picture> pictures{eye(), eye(), eye(203, 168), eye(), Picture(kWide * kHigh, 20), eye(), eye(260, 120)};
  const auto camera = [&](std::uint64_t seed) {
    const Faults faults{.drop_every = 50, .late_every = 70, .late_ms = 0.7, .die_at = images, .rng_seed = seed};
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
  EXPECT_EQ(counts.eyes[0].images, images - images / 50);
  EXPECT_EQ(counts.eyes[1].images, images - images / 50);
  EXPECT_GT(counts.eyes[0].late, 0U);
  EXPECT_EQ(counts.send.refused, 0U);
  EXPECT_GT(counts.send.sent, images - images / 50);  // all but the pulses neither eye had
}

TEST(NoAlloc, TenThousandImagesFromTheFirstOn) {
  SteppedClock clock(1'000'000'000);
  through_every_thread(10'000, nullptr, clock);
}

/// The recorder's own threads, which write files, may ask. Its video is stopped at once: an image is 136 kB.
TEST(NoAlloc, NorWhileRecording) {
  const Folder folder;
  SteppedClock clock(1'000'000'000);
  struct Setup setup;
  for (auto& eye : setup.eyes) eye.camera = {"test", kWide, kHigh, 9, kUm, 1000, 0.95, 8, 4.7, 19557, 0.1, 0.2, 35, 25};
  RecordLimits limits;
  limits.at_thread_start = [] { leave_this_thread_out(); };
  Recorder recorder(folder.places(), setup, Keep::full, limits, clock);
  recorder.stop_video("a test");
  through_every_thread(2'000, &recorder, clock);
  recorder.close();
  while (!recorder.wait(1s)) {
  }
  EXPECT_TRUE(recorder.closed());
  EXPECT_EQ(recorder.counts().rows, 2'000U);
}

}  // namespace
}  // namespace xeyes
