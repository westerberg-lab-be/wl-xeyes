// The recorder's two promises: nothing here waits for a disk, and what could not be written is counted, told and
// shown. What the files say is tests/test_files.py's.
#include "xeyes/record.hpp"

#include <gtest/gtest.h>
#include <sys/resource.h>

#include <csignal>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "allocations.hpp"
#include "feed.hpp"
#include "folder.hpp"

namespace xeyes {
namespace {

using namespace std::chrono_literals;
namespace fs = std::filesystem;

constexpr int kSmall = 32;

/// A recorder fed at 1000/s of simulated time, with small pictures.
struct Rig {
  SteppedClock clock{1'000'000'000};
  Recorder recorder;
  Feed feed;
  explicit Rig(const Folder& folder, RecordLimits limits = {}, Keep keep = Keep::full)
      : recorder(folder.places(), plain_setup(1000, kSmall, kSmall), keep, std::move(limits), clock),
        feed(recorder, clock, 1000, kSmall, kSmall) {}
  void pulses(std::uint64_t from, std::uint64_t to) {
    for (std::uint64_t p = from; p < to; ++p) {
      while (recorder.behind()) std::this_thread::sleep_for(1ms);
      feed.pulse(p, 'g', 'g');
    }
  }
  bool end() {
    recorder.close();
    while (!recorder.wait(1s)) {
    }
    return recorder.closed();
  }
};

bool comes(const std::function<bool()>& there) {
  for (int ms = 0; ms < 20'000; ++ms) {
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

TEST(Recorder, a_whole_session_is_written_and_closed) {
  const Folder folder;
  Rig rig(folder);
  rig.pulses(0, 3000);
  EXPECT_TRUE(rig.end());
  const auto counts = rig.recorder.counts();
  EXPECT_EQ(counts.rows, 3000U);
  EXPECT_EQ(counts.rows_lost + counts.patches_lost + counts.notes_lost + counts.not_noted, 0U);
  for (const auto& eye : counts.eyes) {
    EXPECT_EQ(eye.images, 3000U);
    EXPECT_EQ(eye.lost, 0U);
  }
  EXPECT_EQ(rig.recorder.trouble(), "");
}

/// **The program never waits for the disk**: here every thread of the recorder stands still, as at a drive that
/// does not answer, and the caller goes on through far more than there is memory for. If it waited, this would
/// never end.
TEST(Recorder, the_caller_goes_on_though_every_writer_stands_still) {
  const Folder folder;
  Gate gate;
  RecordLimits limits;
  limits.images_s = 0.1;
  limits.at_thread_start = [&] { gate.pass(); };
  Rig rig(folder, limits);
  constexpr std::uint64_t kPulses = 20'000;
  for (std::uint64_t p = 0; p < kPulses; ++p) rig.feed.pulse(p, 'g', 'g');
  bool room = true;
  for (int k = 0; k < 1000; ++k) room = rig.recorder.event({.event = "still"});
  EXPECT_FALSE(room);
  const auto held = rig.recorder.counts();
  EXPECT_GT(held.eyes[0].lost, kPulses / 2);
  EXPECT_GT(held.not_noted, 0U);
  EXPECT_GT(held.notes_lost, 0U);
  EXPECT_TRUE(rig.recorder.behind());
  gate.open();
  EXPECT_TRUE(rig.end());
  const auto counts = rig.recorder.counts();
  for (const auto& eye : counts.eyes) EXPECT_EQ(eye.images + eye.lost, kPulses) << "every image is in the video or counted";
  const std::string events = text(folder.session() / "events.jsonl");
  for (const char* said : {"\"video_lost\"", "\"not_noted\"", "\"notes_lost\""}) {
    EXPECT_NE(events.find(said), std::string::npos) << said;
  }
}

TEST(Recorder, the_callers_side_allocates_nothing) {
  const Folder folder;
  RecordLimits limits;
  limits.at_thread_start = [] { leave_this_thread_out(); };
  Rig rig(folder, limits, Keep::condensed);
  rig.pulses(0, 10);
  const std::size_t before = allocations();
  for (std::uint64_t p = 10; p < 10'000; ++p) {
    rig.feed.pulse(p, p % 100 == 0 ? 'd' : 'g', p % 70 == 0 ? 'l' : p % 50 == 0 ? 'b' : 'g');
    if (p % 500 == 0) {
      rig.recorder.event({.event = "temperature", .why = "a reading", .value = 41.5});
      rig.recorder.setting("p4_min_snr", Eye::left, "8", "10", "a test", p);
      rig.recorder.condense("a test");
      rig.recorder.keep_all("a test");
      rig.recorder.stop_video("a test");
    }
    rig.recorder.counts();
  }
  EXPECT_EQ(allocations(), before);
  EXPECT_TRUE(rig.end());
}

/// A limit on the size of any file stands in for a full disk: writes stop in the middle of a row, and go on
/// once there is room.
class FullDisk {
 public:
  explicit FullDisk(rlim_t bytes) {
    std::signal(SIGXFSZ, SIG_IGN);
    getrlimit(RLIMIT_FSIZE, &was_);
    const rlimit now{bytes, was_.rlim_max};
    setrlimit(RLIMIT_FSIZE, &now);
  }
  ~FullDisk() { room(); }
  void room() const { setrlimit(RLIMIT_FSIZE, &was_); }

 private:
  rlimit was_{};
};

TEST(Recorder, a_disk_that_fills_costs_only_what_did_not_fit) {
  const Folder folder;
  RecordLimits limits;
  limits.retry_s = 0.01;
  const FullDisk disk(200'001);  // 490 rows and some; 186 images and some
  Rig rig(folder, limits);
  rig.pulses(0, 3000);
  ASSERT_TRUE(comes([&] { return rig.recorder.trouble().find("live.bin: ") != std::string::npos; }));
  const auto told = [&] { return text(folder.session() / "events.jsonl").find("\"cannot_write\",\"file\":\"live.bin\"") != std::string::npos; };
  EXPECT_TRUE(comes(told));
  EXPECT_NE(rig.recorder.trouble().find("video of the left eye"), std::string::npos);
  EXPECT_EQ(fs::file_size(folder.session() / "live.bin"), 200'001U);
  EXPECT_EQ(rig.recorder.counts().rows_lost, 0U) << "they wait in memory for room";
  EXPECT_GT(rig.recorder.counts().eyes[0].lost, 0U);
  disk.room();
  rig.pulses(3000, 6000);
  EXPECT_TRUE(rig.end());
  const auto counts = rig.recorder.counts();
  EXPECT_EQ(counts.rows, 6000U);
  EXPECT_EQ(fs::file_size(folder.session() / "live.bin"), 6000U * 408);
  for (const auto& eye : counts.eyes) EXPECT_EQ(eye.images + eye.lost, 6000U);
  EXPECT_EQ(rig.recorder.trouble(), "");
  for (const auto& file : fs::directory_iterator(folder.storage() / "video")) {
    if (file.path().extension() == ".ximg") {
      EXPECT_EQ(file.file_size() % (kImageHeaderBytes + kSmall * kSmall), 0U) << file.path();
    }
  }
  const std::string events = text(folder.session() / "events.jsonl");
  EXPECT_NE(events.find("\"writing_again\",\"file\":\"live.bin\""), std::string::npos);
  EXPECT_NE(events.find("\"video_lost\""), std::string::npos);
}

TEST(Recorder, a_disk_that_stays_full_ends_the_writing_and_is_not_called_whole) {
  const Folder folder;
  RecordLimits limits;
  limits.retry_s = 0.01;
  const FullDisk disk(100'000);
  Rig rig(folder, limits);
  rig.pulses(0, 2000);
  EXPECT_FALSE(rig.end());
  const auto counts = rig.recorder.counts();
  EXPECT_EQ(counts.rows, 245U);
  EXPECT_EQ(counts.rows + counts.rows_lost, 2000U);
  EXPECT_EQ(text(folder.session() / "live.json").find("\"closed\": {"), std::string::npos);
}

TEST(Recorder, a_storage_that_vanishes_leaves_the_rows) {
  const Folder folder;
  RecordLimits limits;
  limits.retry_s = 0.01;
  limits.minute_s = 0.5;  // so that some files were finished before
  Rig rig(folder, limits);
  rig.pulses(0, 2000);
  rig.feed.settled(folder.session().string());
  fs::remove_all(folder.at / "storage");
  rig.pulses(2000, 6000);
  EXPECT_FALSE(rig.end()) << "not everything is there, and it may not say so";
  const auto counts = rig.recorder.counts();
  EXPECT_EQ(counts.rows, 6000U);
  EXPECT_EQ(counts.rows_lost, 0U);
  for (const auto& eye : counts.eyes) {
    EXPECT_EQ(eye.images, 0U) << "the finished files went with the folder";
    EXPECT_EQ(eye.lost, 6000U);
  }
  EXPECT_NE(rig.recorder.trouble(), "");
  const std::string events = text(folder.session() / "events.jsonl");
  EXPECT_NE(events.find("\"video_lost\""), std::string::npos);
  EXPECT_NE(text(folder.session() / "live.json").find("\"closed\": {"), std::string::npos) << "the rows are whole";
}

TEST(Recorder, a_session_folder_that_vanishes_leaves_the_video) {
  const Folder folder;
  Rig rig(folder);
  rig.pulses(0, 1000);
  fs::remove_all(folder.at / "session");
  ASSERT_TRUE(comes([&] { return rig.recorder.counts().rows_lost > 0; }));
  EXPECT_NE(rig.recorder.trouble().find("live.bin: the file was removed"), std::string::npos);
  rig.pulses(1000, 3000);
  EXPECT_FALSE(rig.end());
  const auto counts = rig.recorder.counts();
  EXPECT_EQ(counts.rows, 0U);
  EXPECT_EQ(counts.rows_lost, 3000U);
  for (const auto& eye : counts.eyes) EXPECT_EQ(eye.images, 3000U);
}

/// Or a condensed session would fill the disk as a full one does, until its end.
TEST(Recorder, condensed_lets_go_while_the_session_runs) {
  const Folder folder;
  RecordLimits limits;
  limits.start_s = 1, limits.end_s = 2, limits.for_now_s = 0.5;
  Rig rig(folder, limits, Keep::condensed);
  rig.pulses(0, 20'000);
  // Kept: the first second, the last two, and at most one file that is partly older and one half decided.
  EXPECT_TRUE(comes([&] {
    const auto counts = rig.recorder.counts();
    return counts.rows > 19'000 && counts.eyes[0].images < 4500 && counts.eyes[1].images < 4500;
  })) << rig.recorder.counts().eyes[0].images;
  EXPECT_TRUE(rig.end());
  for (const auto& eye : rig.recorder.counts().eyes) {
    EXPECT_EQ(eye.images, 3000U);
    EXPECT_EQ(eye.lost, 0U);
  }
}

TEST(Recorder, left_without_a_word_it_still_closes) {
  const Folder folder;
  {
    Rig rig(folder);
    rig.pulses(0, 500);
  }
  EXPECT_EQ(fs::file_size(folder.session() / "live.bin"), 500U * 408);
  EXPECT_NE(text(folder.session() / "live.json").find("\"closed\": {"), std::string::npos);
}

TEST(Recorder, notes_come_from_any_thread) {
  const Folder folder;
  Rig rig(folder);
  std::atomic<std::uint64_t> taken{0};
  std::vector<std::thread> threads;
  for (int k = 0; k < 4; ++k) {
    threads.emplace_back([&] {
      for (int n = 0; n < 2000; ++n) taken += rig.recorder.event({.event = "note", .value = static_cast<double>(n)});
    });
  }
  rig.pulses(0, 1000);
  for (std::thread& thread : threads) thread.join();
  EXPECT_TRUE(rig.end());
  EXPECT_EQ(taken + rig.recorder.counts().notes_lost, 8000U);
  const std::string events = text(folder.session() / "events.jsonl");
  std::uint64_t there = 0;
  for (std::size_t at = 0; (at = events.find("\"event\":\"note\"", at)) != std::string::npos; ++at) ++there;
  EXPECT_EQ(there, taken);
}

TEST(Recorder, a_word_too_long_for_its_place_is_refused_and_counted) {
  const Folder folder;
  Rig rig(folder);
  EXPECT_TRUE(rig.recorder.event({.event = std::string(64, 'x')}));
  EXPECT_FALSE(rig.recorder.event({.event = std::string(65, 'x')}));
  EXPECT_FALSE(rig.recorder.event({.event = "x", .why = std::string(401, 'x')}));
  EXPECT_FALSE(rig.recorder.setting("x", Eye::left, "1", std::string(201, '1'), "a test"));
  EXPECT_EQ(rig.recorder.counts().notes_lost, 3U);
  EXPECT_TRUE(rig.end());
  EXPECT_FALSE(rig.recorder.event({.event = "after the end"}));
}

TEST(Patches, are_cut_around_what_was_found_and_stay_inside_the_image) {
  constexpr int kWide = 100, kHigh = 60;
  std::vector<std::uint8_t> pixels(kWide * kHigh);
  for (std::size_t k = 0; k < pixels.size(); ++k) pixels[k] = static_cast<std::uint8_t>(k % 251);
  Found found;
  found.p1 = {50.4, 29.6};
  Patches out;
  cut(out, pixels, kWide, kHigh, found);
  EXPECT_EQ(out.p1.at, (std::array<std::int16_t, 2>{38, 18}));
  EXPECT_EQ(out.p4.at, (std::array<std::int16_t, 2>{-1, -1})) << "nothing found, nothing cut";
  for (int row = 0; row < kPatch; ++row) {
    for (int column = 0; column < kPatch; ++column) {
      ASSERT_EQ(out.p1.pixels[static_cast<std::size_t>(row * kPatch + column)],
                pixels[static_cast<std::size_t>((18 + row) * kWide + 38 + column)]);
    }
  }
  found.p1 = {2, 1}, found.p4 = {98.9, 58.9};
  cut(out, pixels, kWide, kHigh, found);
  EXPECT_EQ(out.p1.at, (std::array<std::int16_t, 2>{0, 0}));
  EXPECT_EQ(out.p4.at, (std::array<std::int16_t, 2>{kWide - kPatch, kHigh - kPatch}));
  found.p1 = {-5, 1};
  cut(out, pixels, kWide, kHigh, found);
  EXPECT_EQ(out.p1.at[0], -1) << "outside the image";
  cut(out, std::span(pixels).first(20 * 100), kWide, 20, found);
  EXPECT_EQ(out.p4.at[0], -1) << "an image smaller than a patch";
}

TEST(LabTime, follows_the_clock_it_was_made_for) {
  SteppedClock clock(5'000);
  const LabClock lab = lab_time(clock);
  const std::int64_t at = lab(5'000).ns;
  EXPECT_GT(at, 1'700'000'000'000'000'000);
  EXPECT_EQ(lab(6'000).ns - at, 1'000);
  EXPECT_EQ(lab(5'000).error_ns, live::kErrorUnknown);
}

}  // namespace
}  // namespace xeyes
