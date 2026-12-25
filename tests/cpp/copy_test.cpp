// What goes to the lab's storage, in pieces: packing without loss, the lock by which nobody copies a recording that is still made,
// and what is given up as a drive fills. The copying itself is tests/test_copy.py's.
#include "xgaze/copy.hpp"

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <csignal>
#include <cstdint>
#include <fstream>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "../../src/bytes.hpp"
#include "../../src/held.hpp"
#include "../../src/packed.hpp"
#include "feed.hpp"
#include "folder.hpp"
#include "roomy.hpp"

namespace xgaze {
namespace {

using namespace std::chrono_literals;
namespace fs = std::filesystem;
using Bytes = std::vector<std::byte>;

// Packing -------------------------------------------------------------------------------------------------------------

#ifdef __linux__
using Residence = unsigned char;
#else
using Residence = char;
#endif

/// Images that differ by noise, the way a camera's do; those of one block reach from black to white now and then.
Bytes video(std::size_t images, int wide, int high, unsigned seed = 1) {
  std::mt19937 random(seed);
  Bytes out;
  for (std::size_t k = 0; k < images; ++k) {
    ImageHeader header;
    header.frame = k, header.pulse = k + 7, header.camera_ns = static_cast<std::int64_t>(random());
    header.width = static_cast<std::uint16_t>(wide), header.height = static_cast<std::uint16_t>(high);
    std::array<std::byte, kImageHeaderBytes> head;
    pack(header, head);
    out.insert(out.end(), head.begin(), head.end());
    for (int p = 0; p < wide * high; ++p) {
      const unsigned noise = random();
      out.push_back(static_cast<std::byte>(noise % 50 == 0 ? noise >> 8 : 60 + static_cast<unsigned>(p) % 90 + noise % 7));
    }
  }
  return out;
}

/// The same images as raw video's version 1 wrote them: 48 bytes of header, of which all is as version 2 has it but the version.
Bytes as_version_1(const Bytes& video, int wide, int high) {
  const std::size_t pixels = static_cast<std::size_t>(wide * high);
  Bytes out;
  for (std::size_t at = 0; at + kImageHeaderBytes + pixels <= video.size(); at += kImageHeaderBytes + pixels) {
    out.insert(out.end(), video.begin() + static_cast<std::ptrdiff_t>(at), video.begin() + static_cast<std::ptrdiff_t>(at + kImageHeaderBytesV1));
    out[out.size() - kImageHeaderBytesV1 + 4] = std::byte{1};
    out.insert(out.end(), video.begin() + static_cast<std::ptrdiff_t>(at + kImageHeaderBytes),
               video.begin() + static_cast<std::ptrdiff_t>(at + kImageHeaderBytes + pixels));
  }
  return out;
}

/// Images of 10 bits a pixel, packed: noise on a ramp.
Bytes deep_video(std::size_t images, int wide, int high, unsigned seed = 1) {
  std::mt19937 random(seed);
  Bytes out;
  std::vector<std::uint16_t> values(static_cast<std::size_t>(wide * high));
  std::vector<std::uint8_t> laid(pixel_bytes(static_cast<std::uint16_t>(wide), static_cast<std::uint16_t>(high), PixelFormat::mono10p));
  for (std::size_t k = 0; k < images; ++k) {
    ImageHeader header;
    header.frame = k, header.pulse = k + 7, header.camera_ns = static_cast<std::int64_t>(random());
    header.width = static_cast<std::uint16_t>(wide), header.height = static_cast<std::uint16_t>(high);
    header.bits = 10, header.format = PixelFormat::mono10p;
    std::array<std::byte, kImageHeaderBytes> head;
    pack(header, head);
    out.insert(out.end(), head.begin(), head.end());
    for (std::size_t p = 0; p < values.size(); ++p) values[p] = static_cast<std::uint16_t>((240 + p % 360 + random() % 28) & 0x3FF);
    lay_out(values, PixelFormat::mono10p, laid);
    for (const std::uint8_t b : laid) out.push_back(static_cast<std::byte>(b));
  }
  return out;
}

Bytes joined(Bytes a, const Bytes& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

struct File : Folder {
  fs::path path = at / "file";
  Descriptor with(const Bytes& bytes) const {
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return Descriptor(::open(path.c_str(), O_RDONLY));
  }
};

/// By a way that shares nothing with the packing: the polynomial, a bit at a time.
Sum sum_of(const Bytes& bytes) {
  std::uint32_t crc = 0xFFFFFFFF;
  for (const std::byte b : bytes) {
    crc ^= static_cast<std::uint32_t>(b);
    for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (crc & 1 ? 0xEDB88320U : 0U);
  }
  return {bytes.size(), ~crc};
}

TEST(Packed, any_bytes_come_back_as_they_were) {
  const File file;
  const Bytes whole = video(70, 40, 30);  // two blocks and a part of one
  Bytes noise(100'000);
  std::mt19937 random(5);
  for (auto& b : noise) b = static_cast<std::byte>(random());
  const std::vector<std::pair<std::string, Bytes>> all{
      {"nothing", {}},
      {"one image", video(1, 40, 30)},
      {"whole blocks", video(64, 40, 30)},
      {"a part of a block", whole},
      {"cut in the last image's pixels", Bytes(whole.begin(), whole.end() - 100)},
      {"cut in the last image's header", Bytes(whole.begin(), whole.end() - 1230)},
      {"cut in the first header", Bytes(whole.begin(), whole.begin() + 20)},
      {"another size halfway", joined(video(40, 40, 30), video(40, 30, 20))},
      {"as many pixels, another shape", joined(video(10, 40, 30), video(10, 30, 40))},
      {"garbage after images", joined(video(10, 40, 30), noise)},
      {"no video at all", noise},
      {"version 1", as_version_1(whole, 40, 30)},
      {"version 1, then 2", joined(as_version_1(video(40, 40, 30), 40, 30), video(40, 40, 30))},
      {"10 bits packed", deep_video(70, 40, 30)},
      {"8 bits, then 10", joined(video(40, 40, 30), deep_video(40, 40, 30))},
      {"10 bits of an odd size", deep_video(40, 41, 31)},
  };
  for (const auto& [name, bytes] : all) {
    for (const int threads : {1, 3}) {
      Bytes packed, back;
      EXPECT_EQ(pack(file.with(bytes).get(), threads, [&](auto some) { packed.insert(packed.end(), some.begin(), some.end()); }, nullptr), sum_of(bytes)) << name;
      EXPECT_EQ(unpacked_sum(file.with(packed).get(), threads, nullptr), sum_of(bytes)) << name;
      unpack(file.with(packed).get(), threads, [&](auto some) { back.insert(back.end(), some.begin(), some.end()); });
      EXPECT_TRUE(back == bytes) << name;
    }
  }
}

/// Its own checks or the sum of what it holds: one of the two sees each bit, and each cut.
TEST(Packed, no_changed_bit_and_no_cut_goes_unseen) {
  const File file;
  const Bytes bytes = video(34, 16, 12);
  Bytes packed;
  pack(file.with(bytes).get(), 1, [&](auto some) { packed.insert(packed.end(), some.begin(), some.end()); }, nullptr);
  const auto holds = [&](const Bytes& what) {
    try {
      return unpacked_sum(file.with(what).get(), 1, nullptr) == sum_of(bytes);
    } catch (const PackError&) {
      return false;
    }
  };
  ASSERT_TRUE(holds(packed));
  int harmless = 0, tried = 0;
  for (std::size_t at = 0; at < packed.size(); at += at < 40 ? 1 : 37) {
    Bytes other = packed;
    other[at] ^= std::byte{8};
    ++tried;
    harmless += holds(other);  // what it held came back whole all the same: no loss, then
  }
  EXPECT_LE(harmless, 1) << "of " << tried;  // zstd has one bit that no reader looks at
  for (std::size_t size : {std::size_t{0}, std::size_t{3}, packed.size() / 2, packed.size() - 1}) {
    EXPECT_FALSE(holds(Bytes(packed.begin(), packed.begin() + static_cast<std::ptrdiff_t>(size)))) << size;
  }
  EXPECT_FALSE(holds(joined(packed, Bytes(5)))) << "something after it";
}

TEST(Packed, a_block_that_says_more_than_it_holds_is_refused) {
  const Bytes good = unpack_block(pack_block(video(3, 8, 8)));
  EXPECT_EQ(good.size(), 3 * (72 + 64U));
  EXPECT_THROW(unpack_block(Bytes(100)), PackError);
  EXPECT_THROW(unpack_block({}), PackError);
}

/// What was just written lies in this PC's memory, and a copy read from there says nothing of the drive.
TEST(Packed, a_file_is_read_back_from_its_drive) {
  const File file;
  const std::size_t size = 4 << 20;
  const Descriptor bytes(::open(file.path.c_str(), O_CREAT | O_RDWR, 0644));
  ASSERT_EQ(::write(bytes.get(), Bytes(size, std::byte{7}).data(), size), static_cast<ssize_t>(size));
  ASSERT_EQ(fsync(bytes.get()), 0);
  const auto in_memory = [&] {
    void* const all = mmap(nullptr, size, PROT_READ, MAP_SHARED, bytes.get(), 0);
    const auto page = static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
    std::vector<Residence> pages(size / page);
    EXPECT_EQ(mincore(all, size, pages.data()), 0);
    munmap(all, size);
    return std::count_if(pages.begin(), pages.end(), [](auto is) { return (is & 1) != 0; });
  };
  ASSERT_GT(in_memory(), 0);
  forget_cached(bytes.get());
  EXPECT_EQ(in_memory(), 0);
}

// Who is at it --------------------------------------------------------------------------------------------------------

Held at(const fs::path& folder) { return holder_of(Descriptor(::open(folder.c_str(), O_RDONLY | O_DIRECTORY)).get()); }

TEST(Held, a_recorder_is_at_its_storage_from_before_its_first_file_until_its_last) {
  const Folder folder;
  SteppedClock clock(1'000'000'000);
  Recorder recorder(folder.places(), plain_setup(100, 32, 32), Keep::full, roomy(), clock);
  EXPECT_EQ(at(folder.storage()), Held::recorder);
  EXPECT_EQ(at(folder.at / "storage"), Held::recorder);
  recorder.close();
  while (!recorder.wait(1s)) {
  }
  EXPECT_EQ(at(folder.storage()), Held::nobody) << "closed, though the program goes on";
  EXPECT_EQ(at(folder.at / "storage"), Held::nobody);
}

TEST(Held, a_killed_recorder_leaves_no_lock) {
  const Folder folder;
  std::array<int, 2> ends{};
  ASSERT_EQ(pipe(ends.data()), 0);
  const pid_t child = fork();
  if (child == 0) {
    const Descriptor held = held_by_recorder(folder.at / "storage");
    [[maybe_unused]] const ssize_t said = write(ends[1], "x", 1);
    pause();
    _exit(0);
  }
  char byte = 0;
  ASSERT_EQ(read(ends[0], &byte, 1), 1);
  EXPECT_EQ(at(folder.at / "storage"), Held::recorder);
  kill(child, SIGKILL);
  waitpid(child, nullptr, 0);
  EXPECT_EQ(at(folder.at / "storage"), Held::nobody);
}

TEST(Held, a_copier_is_told_from_a_recorder_and_keeps_one_out) {
  const Folder folder;
  const Descriptor copier(::open((folder.at / "storage").c_str(), O_RDONLY | O_DIRECTORY));
  ASSERT_TRUE(try_lock(copier.get(), LOCK_EX));
  EXPECT_EQ(at(folder.at / "storage"), Held::copier);
  EXPECT_THROW(held_by_recorder(folder.at / "storage"), RecordError);
}

// A drive that fills --------------------------------------------------------------------------------------------------

constexpr double kGb = 1e9;

/// The design's two cameras: 496,048 bytes an image, 1000 a second each.
Space drive(double storage_bytes) {
  return {.needs = {.video = 992'096'000, .patches = 2'344'000, .rows = 432'000, .for_now = 992'096'000 * 140.0, .one_drive = true},
          .limits = {},
          .storage_bytes = storage_bytes};
}

TEST(Space, the_hours_left_are_what_fits_before_video_stops) {
  // Kept back: 8 h of rows, 4 h of patches.
  const double kept = (432'000.0 * 8 + 2'344'000.0 * 4) * 3600;
  const Space full = drive(kept + 3600 * (992'096'000.0 + 2'344'000 + 432'000));
  EXPECT_NEAR(full.hours_left(Keep::full), 1, 1e-9);
  Space condensed = drive(kept + 992'096'000.0 * 140 + 7200 * (992'096'000.0 * 0.21 + 2'344'000 + 432'000));
  EXPECT_NEAR(condensed.hours_left(Keep::condensed), 2, 1e-9) << "what is kept only for now has to fit too";
  condensed.for_now_there = condensed.needs.for_now, condensed.storage_bytes -= condensed.needs.for_now;
  EXPECT_NEAR(condensed.hours_left(Keep::condensed), 2, 1e-9) << "and once it is there, no more than it takes";
  EXPECT_EQ(drive(0).hours_left(Keep::full), 0);
  Space two = drive(1e15);
  two.needs.one_drive = false, two.session_bytes = 3600 * 432'000.0;
  EXPECT_NEAR(two.hours_left(Keep::full), 1, 1e-9) << "the drive with the measurements fills first";
  EXPECT_EQ(two.calls_for(Keep::full), SpaceState::enough);
  two.session_bytes -= 1e6;
  EXPECT_EQ(two.calls_for(Keep::full), SpaceState::low);
  two.storage_bytes = 59 * 2'344'000.0;
  EXPECT_EQ(two.calls_for(Keep::full), SpaceState::no_patches) << "before one would be cut";
}

/// Condensed keeps one image in so many and a stretch each minute besides what it keeps near losses (PI 2026-12-13), and the hours
/// left say so: 1000 images a second, one every 100 ms and 2 s a minute, are 1/100 + 1/30 of full video more.
TEST(Space, condensed_counts_what_it_keeps_whatever_the_eye_does) {
  xgaze::Setup setup = plain_setup(1000, 32, 32);
  const Space::Needs needs = needs_of(setup, {});
  EXPECT_NEAR(needs.condensed_more, 0.01 + 2.0 / 60, 1e-12);
  Space space{.needs = needs, .limits = {}, .storage_bytes = 1e13, .session_bytes = 1e13};
  EXPECT_NEAR(space.condensed_share(), 0.21 + 0.01 + 2.0 / 60, 1e-12);
  Space without = space;
  without.needs.condensed_more = 0;
  EXPECT_LT(space.hours_left(Keep::condensed), without.hours_left(Keep::condensed));
  setup.condensed = {.every_ms = 0, .audit_s = 2, .audit_every_s = 0};
  EXPECT_EQ(needs_of(setup, {}).condensed_more, 0);
  setup.condensed = {.every_ms = 0.1, .audit_s = 60, .audit_every_s = 60};
  space.needs = needs_of(setup, {});
  EXPECT_EQ(space.condensed_share(), 1) << "never more than full";
}

TEST(Space, the_least_is_given_up_first) {
  std::vector<SpaceState> states;
  for (double bytes = 8000 * kGb; bytes > 0; bytes -= 0.5 * kGb) {
    const SpaceState state = drive(bytes).calls_for(Keep::full);
    if (states.empty() || states.back() != state) states.push_back(state);
  }
  EXPECT_EQ(states, (std::vector{SpaceState::enough, SpaceState::low, SpaceState::condensed, SpaceState::no_video, SpaceState::no_patches}));
  EXPECT_EQ(drive(200 * kGb).calls_for(Keep::condensed), SpaceState::low) << "condensed already";
}

/// A drive that stands still as a recording ends keeps the recorder's own thread, never the recorder's owner.
TEST(Space, a_drive_that_stands_still_does_not_keep_the_owner) {
  const Folder folder;
  std::atomic<bool> stands{false};
  std::atomic<int> kept{0};
  RecordLimits limits;
  limits.free_bytes = [&](const std::string&) {
    for (bool counted = false; stands; std::this_thread::sleep_for(1ms)) kept += !std::exchange(counted, true);
    return std::uint64_t{1} << 50;
  };
  xgaze::Setup setup = plain_setup(100, 32, 32);
  setup.space.look_s = 0.001;
  SteppedClock clock(1'000'000'000);
  Recorder recorder(folder.places(), setup, Keep::full, limits, clock);
  stands = true;
  while (kept == 0) std::this_thread::sleep_for(1ms);
  recorder.close();
  EXPECT_FALSE(recorder.wait(300ms)) << "it has ended, and whoever takes it away now would wait for the drive";
  stands = false;
  for (int k = 0; k < 10 && !recorder.wait(1s); ++k) {
  }
  EXPECT_TRUE(recorder.closed());
}

/// What waits in memory to be written is counted as taken already: a drive shows it only once it is written, and a step decided
/// before then left the rows less than their room (P56). Images whose fate is not to be written are not counted.
TEST(Space, what_waits_to_be_written_counts_as_taken) {
  const Folder folder;
  constexpr double kFree = 1e12;
  std::atomic<bool> stands{true};
  RecordLimits limits;
  limits.free_bytes = [](const std::string&) { return static_cast<std::uint64_t>(kFree); };
  limits.refuse_video = [&](Eye, std::uint64_t) {  // a drive that stands still for video: its images wait in memory
    while (stands) std::this_thread::sleep_for(1ms);
    return false;
  };
  xgaze::Setup setup = plain_setup(1000, 32, 32);
  setup.space.look_s = 0.001;
  SteppedClock clock(1'000'000'000);
  Recorder recorder(folder.places(), setup, Keep::full, limits, clock);
  Feed feed(recorder, clock, 1000, 32, 32);
  constexpr double kImage = 72 + 32 * 32;
  const auto comes_to = [&](double bytes) {
    for (int ms = 0; ms < 10'000; ++ms, std::this_thread::sleep_for(1ms)) {
      const Space space = recorder.space();
      if (space.storage_bytes == bytes && space.session_bytes == bytes) return true;  // one drive: both see all of it
    }
    return false;
  };
  std::uint64_t pulse = 0;
  for (; pulse < 50; ++pulse) feed.pulse(pulse, 'g', 'g');
  EXPECT_TRUE(comes_to(kFree - 2 * 50 * kImage)) << "the rows and patches went to the drive, the images wait: " << recorder.space().storage_bytes;
  recorder.stop_video("a test");
  const auto said = [&] { return text(folder.session() / "events.jsonl").find("\"event\":\"video_stopped\"") != std::string::npos; };
  for (int ms = 0; ms < 10'000 && !said(); ++ms) std::this_thread::sleep_for(1ms);
  ASSERT_TRUE(said());
  for (; pulse < 100; ++pulse) feed.pulse(pulse, 'g', 'g');
  feed.settled(folder.session().string());
  EXPECT_TRUE(comes_to(kFree - 2 * 50 * kImage)) << "those after the stop are never written: " << recorder.space().storage_bytes;
  stands = false;
  EXPECT_TRUE(comes_to(kFree)) << recorder.space().storage_bytes;
  recorder.close();
  while (!recorder.wait(1s)) {
  }
  EXPECT_EQ(recorder.counts().eyes[0].images, 50U);
}

/// A day of filling in a moment, through a real recorder: each step once, in order, with its reason, and the rows go on.
TEST(Space, a_recorder_gives_up_the_least_first_and_never_its_rows) {
  const Folder folder;
  std::atomic<std::uint64_t> free{std::uint64_t{1} << 50};
  RecordLimits limits;
  limits.free_bytes = [&](const std::string&) { return free.load(); };
  xgaze::Setup setup = plain_setup(1000, 32, 32);  // 2.1 MB/s of video
  setup.space.look_s = 0.001;
  SteppedClock clock(1'000'000'000);
  Recorder recorder(folder.places(), setup, Keep::full, limits, clock);
  Feed feed(recorder, clock, 1000, 32, 32);
  const Space::Needs needs = recorder.space().needs;
  EXPECT_EQ(needs.video, 2'192'000.0);  // (72 + 32 x 32) x 2 x 1000
  EXPECT_EQ(needs.patches, 2'344'000.0);
  EXPECT_EQ(needs.rows, 440'000.0);
  EXPECT_TRUE(needs.one_drive);
  const double rows = needs.rows * 8 * 3600, patches = needs.patches * 4 * 3600, all = needs.video + needs.patches + needs.rows;
  std::uint64_t pulse = 0;
  const auto until = [&](double bytes, SpaceState state, const std::string& event) {
    free = static_cast<std::uint64_t>(bytes);
    const auto said = [&] { return text(folder.session() / "events.jsonl").find("\"event\":\"" + event + "\"") != std::string::npos; };
    for (int ms = 0; ms < 10'000 && !said(); ++ms) std::this_thread::sleep_for(1ms);
    EXPECT_TRUE(said()) << event;
    EXPECT_EQ(recorder.space().state, state) << event;
    for (const std::uint64_t end = pulse + 100; pulse < end; ++pulse) feed.pulse(pulse, 'g', 'g');
    feed.settled(folder.session().string());
  };
  until(rows + patches + 3599 * all, SpaceState::low, "space_low");
  until(rows + patches + 599 * all, SpaceState::condensed, "condensed");
  until(rows + patches - 1e6, SpaceState::no_video, "video_stopped");
  until(rows - 1e6, SpaceState::no_patches, "patches_stopped");
  free = 0;
  feed.pulse(pulse++, 'g', 'g');
  feed.settled(folder.session().string());
  free = std::uint64_t{1} << 50;  // room again: nothing starts again by itself
  feed.settled(folder.session().string());
  EXPECT_EQ(recorder.space().state, SpaceState::no_patches);
  recorder.close();
  while (!recorder.wait(1s)) {
  }
  EXPECT_EQ(recorder.counts().rows, 401U);
  EXPECT_EQ(recorder.counts().patches, 300U) << "one for each pulse, until they stopped";
  const std::string events = text(folder.session() / "events.jsonl");
  std::size_t last = 0;
  for (const char* event : {"space_low", "condensed", "video_stopped", "patches_stopped"}) {
    const std::size_t there = events.find(std::string("\"event\":\"") + event + "\"");
    ASSERT_NE(there, std::string::npos) << event;
    EXPECT_GT(there, last) << event;
    EXPECT_EQ(events.find(std::string("\"event\":\"") + event + "\"", there + 1), std::string::npos) << event << " twice";
    last = there;
  }
  EXPECT_NE(events.find("\"who\":\"automatic\""), std::string::npos);
}

}  // namespace
}  // namespace xgaze
