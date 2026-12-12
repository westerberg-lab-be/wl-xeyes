// Several recordings in one program's life, opened and closed by the console: each with the drive's locks, its steps as the drive
// fills and its events to itself; and what a refused `open` leaves behind. What each command takes is in tests/test_control.py.
#include <gtest/gtest.h>
#include <sys/resource.h>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <filesystem>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../../src/held.hpp"
#include "feed.hpp"
#include "folder.hpp"
#include "hand_rig.hpp"
#include "xeyes/control.hpp"
#include "xeyes/copy.hpp"

namespace xeyes {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;

Held at(const fs::path& folder) {
  const Descriptor one(::open(folder.c_str(), O_RDONLY | O_DIRECTORY));
  EXPECT_TRUE(one) << folder;
  return holder_of(one.get());
}

/// The program, with a test for its console, its cameras and its drive.
struct Program {
  Folder folder;
  SteppedClock clock{1'000'000'000};
  SocketPair cable;
  HandCamera *left = nullptr, *right = nullptr;
  std::atomic<std::uint64_t> free{std::uint64_t{1} << 60};  // on the drive, in bytes
  const Picture picture = eye();
  std::uint64_t pulse = 0;
  std::unique_ptr<Control> control;

  Program() {
    Control::Parts parts{.setup = plain_setup(1000, kWide, kHigh), .options = {.in_step = true, .clock = clock}};
    parts.setup.space.look_s = 0.001;
    parts.make = [this](const Setup&, Tracker::Options options) {
      auto l = std::make_unique<HandCamera>(), r = std::make_unique<HandCamera>();
      left = l.get(), right = r.get();
      return std::make_unique<Tracker>(TrackedEye{std::move(l), {}, {}}, TrackedEye{std::move(r), {}, {}},
                                       std::make_unique<Sender>(cable.give(), live::Message{}), kRun, std::move(options));
    };
    parts.storage_name = "eyes", parts.storage_root = (folder.at / "storage").string();
    parts.limits.free_bytes = [this](const std::string&) { return free.load(); };
    control = std::make_unique<Control>(std::move(parts));
  }
  ~Program() {
    if (left) left->end("end of file"), right->end("end of file");
  }

  Json ask(const std::string& what, Json values = Json::object()) {
    Json request{{"v", 1}, {"id", 1}, {"do", what}};
    request.update(values);
    return Json::from_msgpack(control->answer(Json::to_msgpack(request)));
  }
  Json state() { return ask("state"); }
  /// So many pulses more, each with its sample.
  void images(std::uint64_t more) {
    for (const std::uint64_t end = pulse + more; pulse < end;) {
      const std::int64_t arrived = 2'000'000'000 + static_cast<std::int64_t>(++pulse) * kMs;
      left->give(pulse, arrived, picture), right->give(pulse, arrived, picture);
      ASSERT_TRUE(cable.take(10));
    }
  }
  Places places(const std::string& name) const {
    return {(folder.at / name / "xeyes").string(), "eyes", (folder.at / "storage").string(), name};
  }
  Json open(const std::string& name) {
    fs::create_directories(folder.at / name);
    return ask("open", {{"who", "a tester"}, {"session", name}, {"animal", "simulated"}, {"folder", places(name).session}});
  }
  /// Closes, and waits for the files.
  Json close() {
    const Json answer = ask("close", {{"who", "a tester"}});
    EXPECT_TRUE(answer["ok"]) << answer;
    images(1);  // the first image after it, so that every thread has left
    Json last;
    EXPECT_TRUE(comes([&] {
      control->serve(1ms);
      const Json now = state();
      last = now["last_recording"];
      return now["recording"].is_null();
    }));
    return last;
  }
  std::vector<Json> events(const std::string& name) const {
    std::vector<Json> out;
    std::istringstream lines(text(places(name).session + "/events.jsonl"));
    for (std::string line; std::getline(lines, line);) out.push_back(Json::parse(line));
    return out;
  }
  /// Their names, sorted: whether a word of the console's or the first image's is written first is chance.
  std::vector<std::string> named(const std::string& name) const {
    std::vector<std::string> out;
    for (const Json& one : events(name)) out.push_back(one["event"]);
    std::sort(out.begin(), out.end());
    return out;
  }
  bool tells(const std::string& name, const std::string& event) const {
    return comes([&] { return text(places(name).session + "/events.jsonl").find("\"event\":\"" + event + "\"") != std::string::npos; });
  }
};

/// What a second's, an hour's, a session's bytes are, as `Space` sums them for `Program`'s cameras.
std::uint64_t room_for(const Space::Needs& needs, double full_video_s) {
  return static_cast<std::uint64_t>(needs.rows * 8 * 3600 + needs.patches * 4 * 3600 + full_video_s * (needs.video + needs.patches + needs.rows));
}

TEST(Sessions, each_has_the_drives_locks_its_steps_and_its_events_to_itself) {
  Program program;
  const fs::path root = program.folder.at / "storage", lab = program.folder.at / "lab";
  fs::create_directories(lab);
  mark_lab_storage(lab.string());
  const auto copy = [&](const std::string& name) { return copy_recordings({.from = (root / name).string(), .to = (lab / name).string()}); };
  program.images(5);
  for (const std::string name : {"a", "b", "c"}) {
    program.free = std::uint64_t{1} << 60;
    EXPECT_EQ(at(root), Held::nobody) << name;
    const Json opened = program.open(name);
    ASSERT_TRUE(opened["ok"]) << name << opened;
    EXPECT_EQ(at(root), Held::recorder) << name;
    EXPECT_EQ(at(root / name), Held::recorder) << name;
    EXPECT_THROW(copy(name), CopyError) << name;
    if (name != "a") {
      EXPECT_THROW(copy("a"), CopyError) << "another session's, while " << name << " is recorded";
    }
    EXPECT_EQ(program.control->recorder()->space().state, SpaceState::enough) << name << ": what the one before gave up is its own";
    program.images(10);
    if (name != "c") {
      program.free = room_for(program.control->recorder()->space().needs, 300);
      EXPECT_TRUE(program.tells(name, "condensed")) << name;
    }
    program.images(10);
    const Json last = program.close();
    EXPECT_TRUE(last["whole"]) << last;
    EXPECT_EQ(last["rows"], 20) << name;
    EXPECT_EQ(at(root), Held::nobody) << name;
    EXPECT_EQ(at(root / name), Held::nobody) << name;
    EXPECT_EQ(last["video"], name == "c" ? "full" : "condensed") << name;
    const std::vector<std::string> roomy{"closed", "closed_by", "opened", "opened_by", "run"}, filled{"closed", "closed_by", "condensed", "opened", "opened_by", "run", "space_low"};
    EXPECT_EQ(program.named(name), name == "c" ? roomy : filled) << name;
    const CopyCounts counts = copy(name);
    EXPECT_EQ(counts.stopped, "");
    EXPECT_EQ(counts.removed, counts.checked) << name;
    EXPECT_EQ(counts.checked, 3U) << name << ": both eyes' video, and the patches";
  }
  EXPECT_TRUE(program.control->end());
}

TEST(Sessions, what_the_recorder_gave_up_holds_for_the_console_too) {
  Program program;
  program.images(3);
  ASSERT_TRUE(program.open("a")["ok"]);
  program.free = room_for(program.control->recorder()->space().needs, 300);
  ASSERT_TRUE(program.tells("a", "condensed"));
  EXPECT_EQ(program.state()["recording"]["video"], "condensed");
  const auto video = [&](const std::string& kept) { return program.ask("video", {{"who", "a tester"}, {"video", kept}}); };
  EXPECT_NE(video("full")["why"].get<std::string>().find("does not become full again"), std::string::npos);
  EXPECT_TRUE(video("condensed")["ok"]);
  program.free = room_for(program.control->recorder()->space().needs, 0) - 1'000'000'000;
  ASSERT_TRUE(program.tells("a", "video_stopped"));
  EXPECT_EQ(program.state()["recording"]["video"], "stopped");
  for (const std::string kept : {"full", "condensed"}) EXPECT_NE(video(kept)["why"].get<std::string>().find("no video is kept any more"), std::string::npos) << kept;
  EXPECT_EQ(program.close()["video"], "stopped");
  const std::vector<std::string> names = program.named("a");
  EXPECT_EQ(std::count(names.begin(), names.end(), "condensed"), 1);
  EXPECT_EQ(std::count(names.begin(), names.end(), "refused"), 2) << "asked for full";
}

TEST(Sessions, a_refused_open_leaves_nothing_behind_and_the_next_one_works) {
  Program program;
  const fs::path root = program.folder.at / "storage", session = program.folder.at / "a" / "xeyes";
  program.images(3);
  const auto nothing_left = [&](const std::string& why) {
    EXPECT_FALSE(fs::exists(session)) << why;
    EXPECT_TRUE(fs::is_empty(root)) << why;
    EXPECT_EQ(at(root), Held::nobody) << why;
    EXPECT_EQ(program.control->recorder(), nullptr) << why;
    EXPECT_TRUE(program.state()["recording"].is_null()) << why;
  };
  {
    const Descriptor copier(::open(root.c_str(), O_RDONLY | O_DIRECTORY));
    ASSERT_TRUE(try_lock(copier.get(), LOCK_EX));
    const Json answer = program.open("a");
    EXPECT_NE(answer["why"].get<std::string>().find("another program has it"), std::string::npos) << answer;
  }
  nothing_left("somebody else had the storage");
  {
    std::signal(SIGXFSZ, SIG_IGN);
    rlimit was;
    ASSERT_EQ(getrlimit(RLIMIT_FSIZE, &was), 0);
    for (const rlim_t bytes : {0, 3000}) {  // nothing can be written; then the storage's description can, and not the session's, which is longer
      const rlimit none{bytes, was.rlim_max};
      ASSERT_EQ(setrlimit(RLIMIT_FSIZE, &none), 0);
      const Json answer = program.open("a");
      setrlimit(RLIMIT_FSIZE, &was);
      EXPECT_FALSE(answer["ok"]) << bytes << answer;
      nothing_left("the drive was full after " + std::to_string(bytes));
    }
  }
  const Json opened = program.open("a");
  ASSERT_TRUE(opened["ok"]) << opened;
  program.images(5);
  EXPECT_TRUE(program.close()["whole"]);
  EXPECT_EQ(program.named("a"), (std::vector<std::string>{"closed", "closed_by", "opened", "opened_by", "run"}));
}

/// The count of pulses has room for two years of them. A camera that says more is not followed, and nothing is made for it.
TEST(Sessions, a_pulse_count_too_high_leaves_nothing_behind) {
  Program program;
  program.pulse = std::uint64_t{1} << 36;
  program.images(3);
  const Json answer = program.open("a");
  EXPECT_NE(answer["why"].get<std::string>().find("too high"), std::string::npos) << answer;
  EXPECT_FALSE(fs::exists(program.folder.at / "a" / "xeyes"));
  EXPECT_TRUE(fs::is_empty(program.folder.at / "storage"));
}

/// Somebody's own files are never taken for what a failed start left.
TEST(Sessions, a_refused_open_takes_away_only_what_it_made) {
  Program program;
  program.images(3);
  const fs::path session = program.folder.at / "a" / "xeyes", storage = program.folder.at / "storage" / "a";
  fs::create_directories(session), fs::create_directories(storage);
  {
    const Descriptor copier(::open((program.folder.at / "storage").c_str(), O_RDONLY | O_DIRECTORY));
    ASSERT_TRUE(try_lock(copier.get(), LOCK_EX));
    EXPECT_FALSE(program.open("a")["ok"]);
  }
  EXPECT_TRUE(fs::is_empty(session)) << "it was there before, and stays";
  EXPECT_TRUE(fs::is_empty(storage));
  std::ofstream(storage / "mine") << "x";
  EXPECT_NE(program.open("a")["why"].get<std::string>().find("something is there already"), std::string::npos);
  EXPECT_EQ(text(storage / "mine"), "x");
}

}  // namespace
}  // namespace xeyes
