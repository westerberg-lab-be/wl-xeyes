// A session's recordings, each in a folder of its own; and how the lab's clock stands, as a recording tells of it.
#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "feed.hpp"
#include "folder.hpp"
#include "roomy.hpp"
#include "xeyes/lab_clock.hpp"
#include "xeyes/record.hpp"

namespace xeyes {
namespace {

using namespace std::chrono_literals;
namespace fs = std::filesystem;
using Json = nlohmann::json;

const Setup kSetup = plain_setup(1000, 8, 8);

bool end(Recorder& recorder) {
  recorder.close();
  while (!recorder.wait(1s)) {
  }
  return recorder.closed();
}

Json read(const fs::path& path) { return Json::parse(text(path)); }

std::string why_not(const Places& places) {
  try {
    Recorder recorder(places, kSetup, Keep::full, roomy());
  } catch (const RecordError& e) {
    return e.what();
  }
  return "";
}

TEST(Recordings, each_has_the_next_number_in_both_places_always) {
  const Folder folder;
  Places places = folder.places();
  places.session_id = "s";
  const fs::path xeyes = folder.at / "session/xeyes", under = folder.at / "storage/one";
  for (std::uint32_t n = 1; n <= 3; ++n) {
    EXPECT_EQ(next_recording(places), n);
    Recorder recorder(places, kSetup, Keep::full, roomy());
    EXPECT_EQ(recorder.number(), n);
    const fs::path name = std::to_string(n);
    EXPECT_TRUE(end(recorder));
    const Json live = read(xeyes / name / "live.json"), storage = read(under / name / "storage.json");
    EXPECT_EQ(live["number"], n);
    EXPECT_EQ(storage["number"], n);
    EXPECT_EQ(live["storage"]["path"], "one/" + std::to_string(n));
    EXPECT_EQ(live["recording"], storage["recording"]);
  }
  EXPECT_FALSE(fs::exists(xeyes / "live.json") || fs::exists(under / "storage.json"));
}

TEST(Recordings, the_number_goes_past_the_highest_in_either_place) {
  const Folder folder;
  const fs::path xeyes = folder.at / "session/xeyes", under = folder.at / "storage/one";
  fs::create_directories(xeyes / "2");
  fs::create_directories(under / "10");
  for (const char* const no_number : {"11 old", "012", "99x", "-40", "notes"}) fs::create_directories(xeyes / no_number);
  EXPECT_EQ(next_recording(folder.places()), 11U);
}

TEST(Recordings, one_that_is_there_is_never_written_to_again) {
  const Folder folder;
  Places places = folder.places();
  {
    Recorder recorder(places, kSetup, Keep::full, roomy());
    EXPECT_TRUE(end(recorder));
  }
  const std::string was = text(folder.session() / "live.json");
  places.number = 1;
  EXPECT_NE(why_not(places).find("something is there already"), std::string::npos);
  EXPECT_EQ(text(folder.session() / "live.json"), was);
  fs::remove_all(folder.at / "session");
  EXPECT_NE(why_not(places).find("something is there already"), std::string::npos) << "the storage's is";
  EXPECT_FALSE(fs::exists(folder.at / "session/xeyes")) << "and what was made for it is gone again";
  EXPECT_TRUE(fs::exists(folder.storage() / "storage.json"));
}

/// The wrong folder given is the one way that two sessions' files could come to lie together.
TEST(Recordings, another_sessions_place_is_refused) {
  const Folder folder;
  Places places = folder.places();
  places.session_id = "monday";
  {
    Recorder recorder(places, kSetup, Keep::full, roomy());
    end(recorder);
  }
  places.session_id = "tuesday";
  EXPECT_NE(why_not(places).find("the recordings there are of session monday"), std::string::npos) << why_not(places);
  places.session = (folder.at / "tuesday/xeyes").string();
  EXPECT_NE(why_not(places).find("the recordings there are of session monday"), std::string::npos) << "the storage's alone";
  places.storage_path = "two";
  EXPECT_EQ(why_not(places), "");
  places.session_id.clear();
  EXPECT_NE(why_not(places).find("session tuesday"), std::string::npos) << "one that does not say whose it is";
}

TEST(Recordings, one_that_lies_in_the_sessions_folder_itself_is_refused) {
  const Folder folder;
  fs::create_directories(folder.at / "session/xeyes");
  std::ofstream(folder.at / "session/xeyes/live.json") << "{}";
  EXPECT_NE(why_not(folder.places()).find("a recording lies there itself"), std::string::npos);
}

TEST(Recordings, a_killed_one_is_left_as_it_is) {
  const Folder folder;
  fs::create_directories(folder.session());  // killed before it had written a word
  Recorder recorder(folder.places(), kSetup, Keep::full, roomy());
  EXPECT_EQ(recorder.number(), 2U);
  EXPECT_TRUE(fs::is_empty(folder.session()));
}

// The lab's clock ----------------------------------------------------------------------------------------------------

struct Told {
  std::string state;
  Json line;
};
std::vector<Told> told(const Folder& folder) {
  std::vector<Told> out;
  std::istringstream lines(text(folder.session() / "events.jsonl"));
  for (std::string line; std::getline(lines, line);) {
    const Json one = Json::parse(line);
    if (one["event"] == "lab_clock") out.push_back({one["state"], one});
  }
  return out;
}

struct Standing {
  const Folder folder;
  SteppedClock clock{1'000'000'000};
  std::atomic<LabClockState::Is> is{LabClockState::Is::synchronized};
  std::atomic<int> looks{0};
  std::optional<Recorder> recorder;
  explicit Standing(double every_s = 60) {
    RecordLimits limits = roomy();
    limits.lab_clock = [this]() -> LabClockState {
      ++looks;
      const LabClockState::Is now = is;
      if (now == LabClockState::Is::unknown) return {};
      return {now, -1500, 40'000, 900'000};
    };
    Setup setup = kSetup;
    setup.lab_clock_every_s = every_s;
    recorder.emplace(folder.places(), setup, Keep::full, limits, clock);
    while (looks == 0) std::this_thread::sleep_for(1ms);
  }
  /// So many seconds more, looked at in each.
  void seconds(int more) {
    for (int k = 0; k < more; ++k) {
      const int before = looks;
      clock.wait_until(clock.now() + 1'000'000'000);
      for (int ms = 0; looks == before && ms < 20'000; ++ms) std::this_thread::sleep_for(1ms);
      ASSERT_GT(looks, before);
    }
  }
};

TEST(RecordedLabClock, is_told_at_the_opening_and_at_each_change) {
  Standing one;
  one.seconds(3);
  one.is = LabClockState::Is::not_synchronized;
  one.seconds(2);
  one.is = LabClockState::Is::unknown;
  one.seconds(2);
  one.is = LabClockState::Is::synchronized;
  one.seconds(1);
  EXPECT_TRUE(end(*one.recorder));
  const auto events = told(one.folder);
  ASSERT_EQ(events.size(), 4U);
  EXPECT_EQ(events[0].state, "synchronized");
  EXPECT_EQ(events[0].line["offset_ns"], -1500);
  EXPECT_EQ(events[0].line["error_ns"], 40'000);
  EXPECT_EQ(events[0].line["most_ns"], 900'000);
  EXPECT_EQ(events[1].state, "not synchronized");
  EXPECT_EQ(events[2].state, "unknown");
  for (const char* const name : {"offset_ns", "error_ns", "most_ns"}) EXPECT_TRUE(events[2].line[name].is_null()) << name;
  EXPECT_EQ(events[3].state, "synchronized");
}

TEST(RecordedLabClock, is_told_again_every_so_often) {
  Standing one(10);
  one.seconds(35);
  EXPECT_TRUE(end(*one.recorder));
  const auto events = told(one.folder);
  ASSERT_EQ(events.size(), 4U);
  for (std::size_t k = 1; k < 4; ++k) {
    EXPECT_EQ(events[k].line["lab_ns"].get<std::int64_t>() - events[k - 1].line["lab_ns"].get<std::int64_t>(), 10'000'000'000);
  }
}

TEST(LabClock, says_unknown_where_nobody_can_tell) {
  const LabClockState is = lab_clock_state();
#ifdef __linux__
  // Whatever this machine's is. In a container it may be forbidden to ask.
  EXPECT_EQ(is.is == LabClockState::Is::unknown, !is.most_ns);
  if (is.most_ns) {
    EXPECT_GE(*is.most_ns, 0);
    EXPECT_TRUE(is.offset_ns && is.error_ns);
  }
#else
  EXPECT_EQ(is.is, LabClockState::Is::unknown);
  EXPECT_FALSE(is.offset_ns || is.error_ns || is.most_ns);
#endif
}

}  // namespace
}  // namespace xeyes
