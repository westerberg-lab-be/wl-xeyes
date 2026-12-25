// Several recordings in one program's life, opened and closed by the console: each with the drive's locks, its steps as the drive
// fills and its events to itself; and what a refused `open` leaves behind. What each command takes is in tests/test_control.py.
#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <filesystem>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../../src/control_shape.hpp"
#include "../../src/held.hpp"
#include "../../src/kept.hpp"
#include "../../src/storage_watch.hpp"
#include "feed.hpp"
#include "folder.hpp"
#include "hand_rig.hpp"
#include "xgaze/control.hpp"
#include "xgaze/copy.hpp"
#include "xgaze/lab_clock.hpp"

namespace xgaze {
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
  std::atomic<bool> gone{false}, still{false};              // it is not there; it answers nobody
  std::atomic<bool> stalled{false};                         // the recorder's own thread stands still, as on a drive that does
  const Picture picture = eye();
  std::uint64_t pulse = 0;
  std::unique_ptr<Control> control;

  /// `drive_gone`: from the start, as after a restart whose drive does not answer. `window_s`: what `--lost-over` says. `audits`: whether
  /// condensed video keeps its audit stretches, which fall where the calendar's minute does, so a test of the events cannot know.
  explicit Program(Kept* kept = nullptr, Lamp* lamp = nullptr, Motors* motors = nullptr, EyeBox* box = nullptr, bool drive_gone = false,
                   double window_s = 10, bool audits = true) {
    gone = drive_gone;
    Control::Parts parts{.setup = plain_setup(1000, kWide, kHigh), .options = {.in_step = true, .clock = clock}};
    parts.window_s = window_s;
    parts.setup.space.look_s = 0.001;
    if (!audits) parts.setup.condensed.audit_every_s = 0;
    parts.make = [this](const Setup&, Tracker::Options options) {
      auto l = std::make_unique<HandCamera>(), r = std::make_unique<HandCamera>();
      left = l.get(), right = r.get();
      return std::make_unique<Tracker>(TrackedEye{std::move(l), {}, {}}, TrackedEye{std::move(r), {}, {}},
                                       std::make_unique<Sender>(cable.give(), live::Message{}), kRun, std::move(options));
    };
    parts.storage_name = "eyes", parts.storage_root = (folder.at / "storage").string();
    parts.drive_s = 0.2;
    parts.kept = kept, parts.lamp = lamp, parts.motors = motors, parts.box = box;
    parts.limits.free_bytes = [this](const std::string&) -> std::optional<std::uint64_t> {
      while (still) std::this_thread::sleep_for(1ms);
      return gone ? std::nullopt : std::optional(free.load());
    };
    parts.limits.lab_clock = [this] {
      while (stalled) std::this_thread::sleep_for(1ms);
      return lab_clock_state();
    };
    control = std::make_unique<Control>(std::move(parts));
  }
  ~Program() {
    still = false, stalled = false;
    if (left) left->end("end of file"), right->end("end of file");
  }

  Json ask(const std::string& what, Json values = Json::object()) {
    Json request{{"v", 1}, {"id", 1}, {"do", what}};
    request.update(values);
    return Json::from_msgpack(control->answer(Json::to_msgpack(request)));
  }
  Json state() { return ask("state"); }
  /// So many pulses more, each with its sample.
  void images(std::uint64_t more) { images(more, picture); }
  void images(std::uint64_t more, const Picture& shown) { images(more, shown, shown); }
  /// Each eye its own.
  void images(std::uint64_t more, const Picture& to_left, const Picture& to_right) {
    for (const std::uint64_t end = pulse + more; pulse < end;) {
      const std::int64_t arrived = 2'000'000'000 + static_cast<std::int64_t>(++pulse) * kMs;
      left->give(pulse, arrived, to_left), right->give(pulse, arrived, to_right);
      ASSERT_TRUE(cable.take(10));
    }
  }
  Places places(const std::string& name) const {
    return {(folder.at / name / "xeyes").string(), "eyes", (folder.at / "storage").string(), name};
  }
  Json open(const std::string& name, Json more = Json::object()) {
    fs::create_directories(folder.at / name);
    // These tests are of full video giving way to condensed: they ask for full. Left unsaid, a session is condensed (PI, 2026-12-13).
    Json values{{"who", "a tester"}, {"session", name}, {"animal", "simulated"}, {"folder", places(name).session}, {"video", "full"}};
    values.update(more);
    return ask("open", values);
  }
  /// Closes, and waits for the files.
  Json close(Json more = Json::object()) {
    Json values{{"who", "a tester"}};
    values.update(more);
    const Json answer = ask("close", values);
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
    std::istringstream lines(text(places(name).session + "/1/events.jsonl"));
    for (std::string line; std::getline(lines, line);) out.push_back(Json::parse(line));
    return out;
  }
  /// Their names, sorted: whether a word of the console's or the first image's is written first is chance.
  std::vector<std::string> named(const std::string& name) const {
    std::vector<std::string> out;
    for (const Json& one : events(name)) {
      if (one["event"] != "pc_temperature") out.push_back(one["event"]);  // only where the machine says
    }
    std::sort(out.begin(), out.end());
    return out;
  }
  bool tells(const std::string& name, const std::string& event) const {
    return comes([&] { return text(places(name).session + "/1/events.jsonl").find("\"event\":\"" + event + "\"") != std::string::npos; });
  }
};

/// What a second's, an hour's, a session's bytes are, as `Space` sums them for `Program`'s cameras.
std::uint64_t room_for(const Space::Needs& needs, double full_video_s) {
  return static_cast<std::uint64_t>(needs.rows * 8 * 3600 + needs.patches * 4 * 3600 + full_video_s * (needs.video + needs.patches + needs.rows));
}

/// Says what it was asked for, and what would be known of its level if the program were killed before it answers.
struct WatchedLamp final : Lamp {
  explicit WatchedLamp(const Kept& kept) : kept(kept) {}
  const Kept& kept;
  std::vector<int> asked;
  std::vector<std::string> then;
  std::string ask(LampLevel level) override {
    asked.push_back(level.w_per_m2());
    then.push_back(kept.text().value_or(""));
    level_ = level.w_per_m2();
    return {};
  }
};

/// Images that came incomplete are counted by themselves, for each eye, of the session or since the start without one.
TEST(Sessions, the_console_is_told_of_images_that_came_incomplete) {
  Program one;
  const auto count = [&](const char* eye, const char* name) { return one.state()["eyes"][eye][name].get<int>(); };
  const auto broken = [&](HandCamera* camera, std::size_t eye, std::uint64_t so_many) {
    camera->give_broken(2'000'000'000 + static_cast<std::int64_t>(one.pulse) * kMs);
    EXPECT_TRUE(comes([&] { return one.control->tracker().counts().eyes[eye].incomplete == so_many; }));
  };
  one.images(2);
  EXPECT_EQ(count("left", "images_incomplete"), 0);
  broken(one.left, 0, 1), broken(one.left, 0, 2), broken(one.right, 1, 1);
  EXPECT_EQ(count("left", "images_incomplete"), 2);
  EXPECT_EQ(count("right", "images_incomplete"), 1);
  EXPECT_EQ(count("left", "images"), 2) << "the whole ones";
  EXPECT_EQ(count("left", "images_late"), 0);
  EXPECT_TRUE(one.open("one")["ok"]);
  EXPECT_EQ(count("left", "images_incomplete"), 0) << "of this session";
  broken(one.right, 1, 2);
  EXPECT_EQ(count("right", "images_incomplete"), 1);
  one.images(2);
}


/// **A restart never turns the lamp up**: it asks once, for the level that a person had set, or for 0 where that is not known.
TEST(Restarted, the_lamp_gets_the_level_it_had_or_none) {
  Kept kept = Kept::made();
  const auto next = [&](std::uint32_t restarts) {  // the program that is started, its lamp, and what that was asked for before anybody spoke
    kept.starting({restarts, "it was killed", "", 1});
    WatchedLamp lamp(kept);
    const Program program(&kept, &lamp);
    return lamp.asked;
  };
  std::string unanswered;
  {
    WatchedLamp lamp(kept);
    Program program(&kept, &lamp);
    EXPECT_TRUE(lamp.asked.empty()) << "at a first start nobody asks";
    for (const int level : {20, 30}) EXPECT_TRUE(program.ask("lamp", {{"who", "a tester"}, {"level_w_m2", level}})["ok"]);
    EXPECT_FALSE(program.ask("lamp", {{"who", "a tester"}, {"level_w_m2", 80}})["ok"]);
    ASSERT_EQ(lamp.then.size(), 2U);
    unanswered = lamp.then[1];  // on its way from 20 to 30
  }
  EXPECT_EQ(next(1), std::vector{30});
  EXPECT_EQ(next(2), std::vector{30}) << "and again after the next";
  ASSERT_TRUE(kept.keep(unanswered));  // as if it had been killed while the lamp was being asked
  EXPECT_EQ(next(3), std::vector{0});
  ASSERT_TRUE(kept.keep("no such thing"));
  EXPECT_EQ(next(4), std::vector{0});
}

TEST(Sessions, each_has_the_drives_locks_its_steps_and_its_events_to_itself) {
  Program program(nullptr, nullptr, nullptr, nullptr, false, 10, false);  // an `audit` line came when a condensing fell in a minute's first 2 s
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
    EXPECT_EQ(at(root / name / "1"), Held::recorder) << name;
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
    EXPECT_EQ(at(root / name / "1"), Held::nobody) << name;
    EXPECT_EQ(last["video"], name == "c" ? "full" : "condensed") << name;
    const std::vector<std::string> roomy{"closed", "closed_by", "lab_clock", "opened", "opened_by", "run"}, filled{"closed", "closed_by", "condensed", "lab_clock", "opened", "opened_by", "run", "space_low"};
    EXPECT_EQ(program.named(name), name == "c" ? roomy : filled) << name;
    const CopyCounts counts = copy(name);
    EXPECT_EQ(counts.stopped, "");
    EXPECT_EQ(counts.removed, counts.checked) << name;
    EXPECT_EQ(counts.checked, 3U) << name << ": both eyes' video, and the patches";
  }
  EXPECT_TRUE(program.control->end());
}

/// The recorder's thread stands still and its words for the files fill all the room it has: wl-xcon's word that the session is over then
/// goes into the session's folder, `session_over.json`, and the copy writes DONE by it.
TEST(Sessions, the_end_the_recorder_had_no_room_for_is_written_beside_it) {
  Program program;
  const fs::path root = program.folder.at / "storage", lab = program.folder.at / "lab";
  fs::create_directories(lab);
  mark_lab_storage(lab.string());
  program.images(3);
  program.stalled = true;
  ASSERT_TRUE(program.open("a")["ok"]);
  program.images(2);
  for (int k = 0; k < 400 && program.control->recorder()->counts().notes_lost == 0; ++k) {
    ASSERT_TRUE(program.ask("set", {{"who", "a tester"}, {"eye", "both"}, {"settings", {{"p4_min_snr", 9 + k % 2}}}})["ok"]);
    ASSERT_TRUE(program.ask("apply")["ok"]);
    program.images(2);
  }
  ASSERT_GT(program.control->recorder()->counts().notes_lost, 0U) << "no room left";
  const Json answer = program.ask("close", {{"who", "a tester"}, {"over", true}});
  program.stalled = false;
  ASSERT_TRUE(answer["ok"]) << answer;
  program.images(1);
  ASSERT_TRUE(comes([&] {
    program.control->serve(1ms);
    return program.state()["recording"].is_null();
  }));
  const Json over = Json::parse(text(program.places("a").session + "/session_over.json"));
  EXPECT_EQ(over["event"], "session_over");
  EXPECT_EQ(over["who"], "a tester");
  EXPECT_EQ(over["after"], 1);
  for (const Json& one : program.events("a")) EXPECT_NE(one["event"], "session_over") << one;
  const CopyCounts counts = copy_recordings({.from = (root / "a").string(), .to = (lab / "a").string(), .session = program.places("a").session});
  EXPECT_TRUE(counts.done) << counts.not_done;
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
  EXPECT_EQ(program.named("a"), (std::vector<std::string>{"closed", "closed_by", "lab_clock", "opened", "opened_by", "run"}));
}

struct AnyMotors final : Motors {
  std::string move(const Move&) override { return {}; }
};

/// What the console says of a session that only it knows: which eyes see the screen, the slides it moved between recordings,
/// and that the session is over. What the hardware says of itself is tests/cpp/hardware_test.cpp's.
TEST(Sessions, the_eyes_that_see_the_slides_moved_and_the_end_are_written) {
  AnyMotors motors;
  SimEyeBox box;
  Program program(nullptr, nullptr, &motors, &box);
  program.images(3);
  const Json refused = program.open("a", {{"viewing", "both eyes"}});
  EXPECT_NE(refused["why"].get<std::string>().find("viewing is \"both\", \"left\" or \"right\""), std::string::npos) << refused;
  ASSERT_TRUE(program.ask("move", {{"who", "a tester"}, {"slide", "focus left"}, {"um", 150}, {"person_at_rig", true}})["ok"]);
  ASSERT_TRUE(program.open("a", {{"viewing", "left"}})["ok"]);
  program.images(5);
  const Json last = program.close({{"over", true}});
  EXPECT_TRUE(last["whole"]) << last;
  const Json live = Json::parse(text(program.places("a").session + "/1/live.json"));
  EXPECT_EQ(live["viewing"], "left");
  EXPECT_EQ(live["eye_box"]["model"], "simulated");
  EXPECT_EQ(live["eyes"]["left"]["camera_read"]["read"], "this kind of camera says nothing of itself") << "the tracker's camera, asked";
  std::vector<Json> moved, over, closed_by;
  for (const Json& one : program.events("a")) {
    if (one["event"] == "motors") moved.push_back(one);
    if (one["event"] == "session_over") over.push_back(one);
    if (one["event"] == "closed_by") closed_by.push_back(one);
  }
  ASSERT_EQ(moved.size(), 1U);
  EXPECT_EQ(moved[0]["slide"], "focus left");
  EXPECT_EQ(moved[0]["um"], 150);
  EXPECT_EQ(moved[0]["who"], "a tester");
  ASSERT_EQ(over.size(), 1U);
  EXPECT_EQ(over[0]["who"], "a tester");
  ASSERT_EQ(closed_by.size(), 1U);
  EXPECT_GE(over[0]["lab_ns"], closed_by[0]["lab_ns"]);
  // The next recording of the session is told of no move, and a close that does not say the session is over does not.
  ASSERT_TRUE(program.open("a")["ok"]);
  program.images(2);
  ASSERT_TRUE(program.close({{"over", false}})["whole"]);
  std::istringstream second(text(program.places("a").session + "/2/events.jsonl"));
  for (std::string line; std::getline(second, line);) {
    EXPECT_EQ(line.find("\"motors\""), std::string::npos) << line;
    EXPECT_EQ(line.find("\"session_over\""), std::string::npos) << line;
  }
  EXPECT_TRUE(Json::parse(text(program.places("a").session + "/2/live.json"))["viewing"].is_null()) << "not stated";
  ASSERT_TRUE(program.open("a")["ok"]);
  const Json wrong = program.ask("close", {{"who", "a tester"}, {"over", 1}});
  EXPECT_NE(wrong["why"].get<std::string>().find("over is not true or false"), std::string::npos) << wrong;
  program.close();
}

bool says(const Json& answer, const std::string& words) {
  for (const Json& one : answer["warnings"]) {
    if (one.get<std::string>().find(words) != std::string::npos) return true;
  }
  return false;
}

/// Each eye's `lamp_dim` and `fault_over` lines, in their order.
std::vector<std::pair<std::string, std::string>> lamp_lines(const std::vector<Json>& events) {
  std::vector<std::pair<std::string, std::string>> out;
  for (const Json& one : events) {
    const std::string event = one["event"];
    if (event == "lamp_dim" || (event == "fault_over" && one["why"] == "lamp_dim")) out.emplace_back(event, one.value("eye", ""));
  }
  return out;
}

/// **Every warning shown is recorded** (PI, 2026-12-13). The recording looks once a real second; here no look comes between the dim lamp
/// that `state` shows and the light that is back. Only the console's `state` saw it, and the files have it, begun and over.
TEST(Sessions, a_warning_shown_between_two_looks_is_recorded) {
  Program program(nullptr, nullptr, nullptr, nullptr, false, 1);
  const auto look = [&] {  // the recording's own look comes at most once a real second, and only when the program is served
    std::this_thread::sleep_for(1100ms);
    program.control->serve(1ms);
  };
  program.images(50);
  look();  // how bright P1 is, at this level
  ASSERT_TRUE(program.open("dip")["ok"]);
  program.images(50);
  look();
  look();  // the window now begins after the last bright image
  ASSERT_FALSE(says(program.state(), "bright reflection")) << program.state();
  program.images(40, eye(200, 170, 3500));  // P1 half as bright: the lamp is dimmer
  const Json dim = program.state();
  ASSERT_TRUE(says(dim, "the left eye's bright reflection is at")) << dim;
  program.images(200);
  const Json back = program.state();
  ASSERT_FALSE(says(back, "bright reflection")) << back;
  program.close();
  using Line = std::pair<std::string, std::string>;
  EXPECT_EQ(lamp_lines(program.events("dip")),
            (std::vector<Line>{{"lamp_dim", "left"}, {"lamp_dim", "right"}, {"fault_over", "left"}, {"fault_over", "right"}}));
}

/// A lamp that takes every level, and counts what it was asked.
struct CountingLamp final : Lamp {
  int asked = 0;
  std::string ask(LampLevel level) override {
    ++asked;
    level_ = level.w_per_m2();
    return {};
  }
};

/// P1 at so much of its usual brightness, in the eye `eye()` draws: 7000 is the usual.
Picture p1_at(double part) { return eye(200, 170, 7000 * part); }
/// What `p1_at` gives as `p1_percent` is not the same on every platform: 0.66 is 67.4 % with Apple clang and 64.8 % with g++ on Ubuntu,
/// 0.72 is 74.2 and 71.0, 0.79 about 81 and 77.8 (measured 2026-12-19). These are chosen to fall inside the same band on both.
constexpr double kDim = 0.66;          // below 0.7
constexpr double kInsideBand = 0.72;   // above 0.7 and below 0.75
constexpr double kInsideWide = 0.79;   // above 0.75 and below 0.85
/// Inside the band of 0.05 above the threshold of 0.7, as `state` rounds it.
bool inside_band(double percent) { return percent > 70.0 && percent < 75.0; }

/// How one recording's lamp warnings go while P1 hovers at the threshold (0.7): a little below it, a little above it, below, above,
/// and at last well above, each for a look of its own, with `state` asked after each. `band`: the `warn` that a person gave first.
/// What `state` said of the left eye's lamp after each look is in `said`.
struct Hovered {
  std::vector<std::pair<std::string, std::string>> lines;
  std::vector<bool> said;
  int lamp_asked = 0;
};
Hovered hovering(double band) {
  CountingLamp lamp;
  Program program(nullptr, &lamp, nullptr, nullptr, false, 1);
  const auto look = [&] {  // the recording's own look comes at most once a real second, and only when the program is served
    std::this_thread::sleep_for(1100ms);
    program.control->serve(1ms);
  };
  Hovered out;
  program.images(50);
  look();  // how bright P1 is, at this level
  const Json warn = program.ask("warn", {{"who", "a tester"}, {"lamp_dim_band", band}});
  EXPECT_TRUE(warn["ok"]) << warn;
  EXPECT_EQ(program.state()["warn"]["lamp_dim_band"], band);
  EXPECT_TRUE(program.open("hover")["ok"]);
  program.images(50);
  look();
  look();  // each look's window now holds the images given since the look before, and no other
  // Below, inside the band, below, inside, and past it. Each `p1_percent` is checked, so that a finder that measures P1 otherwise
  // cannot make this test pass by hovering elsewhere.
  for (const auto& [part, low, high] : {std::tuple{kDim, 60.0, 70.0}, {kInsideBand, 70.0, 75.0}, {kDim, 60.0, 70.0}, {kInsideBand, 70.0, 75.0},
                                        {0.85, 80.0, 90.0}}) {
    program.images(100, p1_at(part));
    look();
    const Json state = program.state();
    const double percent = state["eyes"]["left"]["p1_percent"].get<double>();
    EXPECT_TRUE(percent > low && percent < high) << part << ": " << state["eyes"]["left"];
    out.said.push_back(says(state, "the left eye's bright reflection is at"));
  }
  program.close();
  out.lines = lamp_lines(program.events("hover"));
  out.lamp_asked = lamp.asked;
  return out;
}

using Line = std::pair<std::string, std::string>;

/// **XY-072, welfare item 2, the lamp's warning only** (the PI, 2026-12-16: "Yes, small dead band"). With the band, a P1 that hovers at
/// the threshold gives one `lamp_dim` for each eye, held through every look and `state` inside the band, and one `fault_over` once P1 is
/// back above it. The lamp is asked for nothing, ever.
TEST(Sessions, a_lamp_warning_at_the_threshold_holds_until_p1_is_past_its_band) {
  const Hovered hovered = hovering(0.05);
  EXPECT_EQ(hovered.said, (std::vector<bool>{true, true, true, true, false}));
  EXPECT_EQ(hovered.lines, (std::vector<Line>{{"lamp_dim", "left"}, {"lamp_dim", "right"}, {"fault_over", "left"}, {"fault_over", "right"}}));
  EXPECT_EQ(hovered.lamp_asked, 0);
}

/// A band of 0 is the rule before XY-072: the same hover begins and ends the warning at every look.
TEST(Sessions, a_lamp_warning_without_a_band_goes_on_and_off_at_every_look) {
  const Hovered hovered = hovering(0);
  EXPECT_EQ(hovered.said, (std::vector<bool>{true, false, true, false, false}));
  EXPECT_EQ(hovered.lines, (std::vector<Line>{{"lamp_dim", "left"}, {"lamp_dim", "right"}, {"fault_over", "left"}, {"fault_over", "right"},
                                              {"lamp_dim", "left"}, {"lamp_dim", "right"}, {"fault_over", "left"}, {"fault_over", "right"}}));
  EXPECT_EQ(hovered.lamp_asked, 0);
}

/// The program with a window of 1 s, P1's usual brightness learned, and a session "name" open unless `name` is empty. Each look's window
/// then holds the images given since the look before, and no other. With `kept`, what outlives it is kept there.
struct Hovering {
  CountingLamp lamp;
  Program program;
  explicit Hovering(const std::string& name, Kept* kept = nullptr) : program(kept, &lamp, nullptr, nullptr, false, 1) {
    program.images(50);
    look();  // how bright P1 is, at this level
    if (!name.empty()) {
      EXPECT_TRUE(program.open(name)["ok"]);
    }
    program.images(50);
    look();
    look();
  }
  void look() {  // the recording's own look comes at most once a real second, and only when the program is served
    std::this_thread::sleep_for(1100ms);
    program.control->serve(1ms);
  }
  /// P1 of that eye, in percent of its usual, as `state` says it now.
  double percent(const Json& state, const char* eye) const { return state["eyes"][eye]["p1_percent"].get<double>(); }
};

/// **Each eye holds its own warning** (XY-072). The left eye dips below the threshold and comes back inside the band; the right eye stays
/// inside the band all along, and so is never said to be dim: held for the left, it is not held for the right.
TEST(Sessions, each_eye_holds_its_own_lamp_warning) {
  Hovering hover("eyes");
  Program& program = hover.program;
  program.images(100, p1_at(kDim), p1_at(kInsideBand));
  hover.look();
  Json state = program.state();
  EXPECT_TRUE(hover.percent(state, "left") < 70 && inside_band(hover.percent(state, "right"))) << state["eyes"];
  EXPECT_TRUE(says(state, "the left eye's bright reflection")) << state;
  EXPECT_FALSE(says(state, "the right eye's bright reflection")) << state;
  program.images(100, p1_at(kInsideBand));
  hover.look();
  state = program.state();
  EXPECT_TRUE(says(state, "the left eye's bright reflection")) << "held: " << state;
  EXPECT_FALSE(says(state, "the right eye's bright reflection")) << "never said, so not held: " << state;
  program.images(100, p1_at(0.85));
  hover.look();
  EXPECT_FALSE(says(program.state(), "bright reflection"));
  program.close();
  EXPECT_EQ(lamp_lines(program.events("eyes")), (std::vector<Line>{{"lamp_dim", "left"}, {"fault_over", "left"}}));
  EXPECT_EQ(hover.lamp.asked, 0);
}

/// **`state` holds the warning as the look does, with no session open** (XY-072). No look comes here: `state` alone judges the window
/// growing since the last one. It says the lamp is dim below the threshold, holds it with P1 inside the band, and ends it past the band.
TEST(Sessions, state_holds_the_lamp_warning_with_no_session_open) {
  Hovering hover("");
  Program& program = hover.program;
  program.images(10, p1_at(0.60));
  Json state = program.state();
  EXPECT_LT(hover.percent(state, "left"), 70) << state["eyes"];
  EXPECT_TRUE(says(state, "the left eye's bright reflection")) << state;
  program.images(900, p1_at(kInsideBand));  // the window's P1 now inside the band: few dim images, many inside it
  state = program.state();
  EXPECT_TRUE(inside_band(hover.percent(state, "left"))) << state["eyes"];
  EXPECT_TRUE(says(state, "the left eye's bright reflection")) << "held by state itself: " << state;
  program.images(600, p1_at(1.0));  // past the band
  state = program.state();
  EXPECT_GT(hover.percent(state, "left"), 76) << state["eyes"];
  EXPECT_FALSE(says(state, "bright reflection")) << state;
  EXPECT_EQ(state["recording"], nullptr);
}

/// **A band changed while the warning is on holds from the next judgement** (XY-072): the warning does not keep the band it began with.
TEST(Sessions, a_band_changed_while_the_lamp_warning_is_on_holds_at_once) {
  Hovering hover("changed");
  Program& program = hover.program;
  program.images(100, p1_at(kDim));
  hover.look();
  program.images(100, p1_at(kInsideBand));
  hover.look();
  ASSERT_TRUE(says(program.state(), "the left eye's bright reflection")) << "held inside the usual band";
  EXPECT_TRUE(program.ask("warn", {{"who", "a tester"}, {"lamp_dim_band", 0}})["ok"]);
  EXPECT_FALSE(says(program.state(), "bright reflection")) << "without a band, above 70% is not dim";
  EXPECT_TRUE(program.ask("warn", {{"who", "a tester"}, {"lamp_dim_band", 0.15}})["ok"]);
  program.images(100, p1_at(kDim));
  hover.look();
  program.images(100, p1_at(kInsideWide));  // past 0.75, inside 0.85
  hover.look();
  const Json state = program.state();
  EXPECT_TRUE(hover.percent(state, "left") > 75.0 && hover.percent(state, "left") < 85.0) << state["eyes"];
  EXPECT_TRUE(says(state, "the left eye's bright reflection")) << "held inside the wider band, set before it began";
  program.close();
  EXPECT_EQ(lamp_lines(program.events("changed")),
            (std::vector<Line>{{"lamp_dim", "left"}, {"lamp_dim", "right"}, {"fault_over", "left"}, {"fault_over", "right"}, {"lamp_dim", "left"},
                               {"lamp_dim", "right"}}));
  std::vector<std::pair<double, std::string>> bands;
  for (const Json& one : program.events("changed")) {
    if (one["event"] == "lamp_dim_band") bands.emplace_back(one["value"].get<double>(), one["who"].get<std::string>());
  }
  EXPECT_EQ(bands, (std::vector<std::pair<double, std::string>>{{0, "a tester"}, {0.15, "a tester"}}));
  EXPECT_EQ(hover.lamp.asked, 0);
}

/// **A restart holds a lamp warning that was on** (XY-072), also before any image has come to judge it by, and ends it only past the band.
TEST(Restarted, a_lamp_warning_that_was_on_is_held) {
  Kept kept = Kept::made();
  {  // said at a look, with no reply after it: kept as it was judged, not at the next reply
    Hovering hover("", &kept);
    hover.program.images(100, p1_at(kDim));
    hover.look();
  }
  kept.starting({1, "it was killed", "", 1});
  CountingLamp lamp;
  Program program(&kept, &lamp, nullptr, nullptr, false, 1);
  EXPECT_TRUE(says(program.state(), "the left eye's bright reflection")) << "no image yet: held";
  program.images(100, p1_at(kInsideBand));
  Json state = program.state();
  EXPECT_TRUE(inside_band(state["eyes"]["left"]["p1_percent"].get<double>())) << state["eyes"];
  EXPECT_TRUE(says(state, "the left eye's bright reflection")) << "inside the band, after the restart: " << state;
  program.images(300, p1_at(1.0));
  EXPECT_FALSE(says(program.state(), "bright reflection"));
  EXPECT_EQ(lamp.asked, 1) << "once, by the restart, for the level a person had set: none here";
  EXPECT_EQ(lamp.level(), std::optional<int>(0)) << "nothing turns it up";
}

/// **A kept band that cannot be used costs only itself** (XY-072): after a restart whose kept band is not from 0 to 0.2, the settings' file's
/// band holds, a person's other settings stay, and the console says so.
TEST(Restarted, a_band_that_cannot_be_taken_up_leaves_the_other_settings) {
  Kept kept = Kept::made();
  {
    Program program(&kept);
    program.images(5);
    ASSERT_TRUE(program.ask("set", {{"who", "a tester"}, {"eye", "both"}, {"settings", {{"p4_min_snr", 9}}}})["ok"]);
    ASSERT_TRUE(program.ask("apply")["ok"]);
    ASSERT_TRUE(program.ask("warn", {{"who", "a tester"}, {"lamp_dim_band", 0.1}})["ok"]);
  }
  Json was = Json::parse(*kept.text());
  ASSERT_EQ(was["lamp_dim_band"], 0.1);
  was["lamp_dim_band"] = 0.35;
  ASSERT_TRUE(kept.keep(was.dump()));
  kept.starting({1, "it was killed", "", 1});
  Program program(&kept);
  const Json state = program.state();
  EXPECT_EQ(state["settings"]["left"]["p4_min_snr"], 9) << "a person's setting stays";
  EXPECT_EQ(state["warn"]["lamp_dim_band"], 0.05) << "the settings' file's";
  EXPECT_TRUE(says(state, "the lamp warning's band from before the restart, 0.35, could not be taken up")) << state["warnings"];
  EXPECT_FALSE(says(state, "the settings from before the restart could not be taken up")) << state["warnings"];
}

/// **Every warning shown is recorded** (PI, 2026-12-13). While the console's thread answers nothing for `kAnswerWithinS`, `xgaze-run`
/// answers `state` in its place and says so, and the samples go on. Once the thread is back, the recording has the silence: how long,
/// and the newest pulse as it began. A shorter one was never shown, and is not recorded.
TEST(Sessions, a_console_silent_long_enough_to_be_answered_for_is_recorded) {
  Program program;
  ASSERT_TRUE(program.open("silent", {{"video", "condensed"}})["ok"]);
  const auto silent_for = [&](std::chrono::milliseconds how_long) {  // samples come, and nobody serves the console's thread
    program.control->serve(1ms);
    const std::uint64_t from = program.pulse;
    for (const auto until = std::chrono::steady_clock::now() + how_long; std::chrono::steady_clock::now() < until;) {
      program.images(1);
      std::this_thread::sleep_for(5ms);
    }
    program.control->serve(1ms);
    return from;
  };
  silent_for(1000ms);
  const auto answered_for = std::chrono::milliseconds(std::llround(kAnswerWithinS * 1000));
  const std::uint64_t from = silent_for(answered_for + 300ms);
  program.close();
  std::vector<Json> silences;
  for (const Json& one : program.events("silent")) {
    if (one["event"] == "console_silent") silences.push_back(one);
  }
  ASSERT_EQ(silences.size(), 1U) << "the second silence only";
  EXPECT_EQ(silences[0]["pulse"], from) << silences[0];
  const double seconds = silences[0]["value"];
  EXPECT_GE(seconds, kAnswerWithinS + 0.3) << silences[0];
  EXPECT_LT(seconds, kAnswerWithinS + 3) << silences[0];
}

/// What the console goes on showing after a restart, every recording has from its start: here, that what was kept could not be taken up.
TEST(Restarted, what_was_not_taken_up_is_in_every_recording) {
  Kept kept = Kept::made();
  ASSERT_TRUE(kept.keep("no such thing"));
  kept.starting({1, "it was killed", "", 1});
  WatchedLamp lamp(kept);
  Program program(&kept, &lamp);
  std::vector<std::string> shown;
  const Json state = program.state();
  for (const Json& one : state["warnings"]) {
    if (one.get<std::string>().find("restart") != std::string::npos) shown.push_back(one);
  }
  ASSERT_EQ(shown.size(), 2U) << state;
  program.images(3);
  for (const std::string name : {"a", "b"}) {
    ASSERT_TRUE(program.open(name)["ok"]);
    program.images(3);
    program.close();
    std::vector<std::string> recorded;
    for (const Json& one : program.events(name)) {
      if (one["event"] == "not_taken_up") recorded.push_back(one["why"]);
    }
    EXPECT_EQ(recorded, shown) << name;
  }
}

/// After a restart that has not recorded the session again it is open all the same, and the lamp, the speed and the slides wait for its
/// end (welfare items 2 and 4).
TEST(Restarted, an_open_session_not_recorded_again_holds_the_lamp_the_speed_and_the_slides) {
  Kept kept = Kept::made();
  {
    WatchedLamp lamp(kept);
    Program program(&kept, &lamp);
    ASSERT_TRUE(program.ask("lamp", {{"who", "a tester"}, {"level_w_m2", 20}})["ok"]);
    program.images(3);
    ASSERT_TRUE(program.open("a")["ok"]);
    program.images(3);
  }  // killed with the session open: what it kept says so
  kept.starting({1, "it was killed", "", 1});
  WatchedLamp lamp(kept);
  AnyMotors motors;
  Program program(&kept, &lamp, &motors, nullptr, true);
  EXPECT_TRUE(says(program.state(), "IS NOT RECORDED since the restart")) << program.state();
  const auto refused = [&](const char* what, const Json& values) {
    const Json answer = program.ask(what, values);
    EXPECT_FALSE(answer["ok"]) << what;
    EXPECT_NE(answer["why"].get<std::string>().find("not recorded since the restart"), std::string::npos) << what << answer;
  };
  refused("lamp", {{"who", "a tester"}, {"level_w_m2", 30}});
  refused("speed", {{"who", "a tester"}, {"rate_hz", 500}});
  refused("move", {{"who", "a tester"}, {"slide", "sideways"}, {"um", 100}, {"person_at_rig", true}});
  EXPECT_EQ(lamp.asked, std::vector{20}) << "only the restart's own, to the level a person had set";
  ASSERT_TRUE(program.ask("close", {{"who", "a tester"}})["ok"]);
  EXPECT_TRUE(program.ask("lamp", {{"who", "a tester"}, {"level_w_m2", 30}})["ok"]) << "between sessions";
  EXPECT_TRUE(program.ask("move", {{"who", "a tester"}, {"slide", "sideways"}, {"um", 100}, {"person_at_rig", true}})["ok"]);
}

/// **What a restart kept may name a level that the list no longer has**, 80 of the list before 2026-12-24: the lamp is asked for 0, which is
/// dark, never for the nearest one, and the console says which level is gone.
TEST(Restarted, a_level_kept_from_before_that_is_gone_from_the_list_becomes_0_and_is_said) {
  Kept kept = Kept::made();
  {
    WatchedLamp lamp(kept);
    Program program(&kept, &lamp);
    ASSERT_TRUE(program.ask("lamp", {{"who", "a tester"}, {"level_w_m2", 40}})["ok"]);
  }
  const Json was = Json::parse(*kept.text());
  std::uint32_t restarts = 0;
  for (const int gone : {80, 88, 71, 1, -2}) {
    Json now = was;
    now["lamp_w_m2"] = gone;
    ASSERT_TRUE(kept.keep(now.dump()));
    kept.starting({++restarts, "it was killed", "", 1});
    WatchedLamp lamp(kept);
    Program program(&kept, &lamp);
    EXPECT_EQ(lamp.asked, std::vector{0}) << gone;
    const Json state = program.state();
    EXPECT_EQ(state["lamp_w_m2"], 0) << gone;
    EXPECT_TRUE(says(state, "the lamp is off: its level from before the restart, " + std::to_string(gone) + " W/m2, is not one of its levels")) << state;
  }
}

/// Why the lamp is off is said until a person sets a level, through any number of restarts, and not after that.
TEST(Restarted, why_the_lamp_is_off_is_said_until_a_person_sets_a_level) {
  const std::string words = "80 W/m2, is not one of its levels";
  Kept kept = Kept::made();
  {
    WatchedLamp lamp(kept);
    Program program(&kept, &lamp);
    ASSERT_TRUE(program.ask("lamp", {{"who", "a tester"}, {"level_w_m2", 40}})["ok"]);
  }
  Json was = Json::parse(*kept.text());
  was["lamp_w_m2"] = 80;
  ASSERT_TRUE(kept.keep(was.dump()));
  for (const std::uint32_t restarts : {1U, 2U, 3U}) {
    kept.starting({restarts, "it was killed", "", 1});
    WatchedLamp lamp(kept);
    Program program(&kept, &lamp);
    EXPECT_EQ(lamp.asked, std::vector{0}) << restarts;
    EXPECT_TRUE(says(program.state(), words)) << "restart " << restarts;
    if (restarts < 3) continue;
    EXPECT_FALSE(program.ask("lamp", {{"who", "a tester"}, {"level_w_m2", 80}})["ok"]);
    EXPECT_TRUE(says(program.state(), words)) << "a level that was refused is none";
    ASSERT_TRUE(program.ask("lamp", {{"who", "a tester"}, {"level_w_m2", 2}})["ok"]);
    EXPECT_FALSE(says(program.state(), words)) << "a person has set a level";
  }
  kept.starting({4, "it was killed", "", 1});
  WatchedLamp lamp(kept);
  Program program(&kept, &lamp);
  EXPECT_EQ(lamp.asked, std::vector{2});
  EXPECT_FALSE(says(program.state(), words));
}

/// A lamp that takes no level at a restart: the console says that its level is not known.
TEST(Restarted, a_lamp_that_refuses_its_level_is_said_to_be_at_no_known_level) {
  struct Refusing final : Lamp {
    std::string ask(LampLevel) override { return "its driver does not answer"; }
  };
  Kept kept = Kept::made();
  {
    WatchedLamp lamp(kept);
    Program program(&kept, &lamp);
    ASSERT_TRUE(program.ask("lamp", {{"who", "a tester"}, {"level_w_m2", 40}})["ok"]);
  }
  kept.starting({1, "it was killed", "", 1});
  Refusing lamp;
  Program program(&kept, &lamp);
  const Json state = program.state();
  EXPECT_TRUE(state["lamp_w_m2"].is_null()) << state;
  EXPECT_TRUE(says(state, "its level is not known")) << state;
}

/// What a console offers first is said, and only said: neither `facts` nor a session asks the lamp for it.
TEST(Sessions, facts_offers_2_first_and_asks_for_nothing) {
  Kept kept = Kept::made();
  WatchedLamp lamp(kept);
  Program program(&kept, &lamp);
  const Json facts = program.ask("facts")["lamp"];
  EXPECT_EQ(facts.value("first_w_m2", -1), 2) << facts;
  EXPECT_EQ(facts["levels_w_m2"].back(), 70) << facts;
  EXPECT_TRUE(program.state()["lamp_w_m2"].is_null());
  program.images(3);
  ASSERT_TRUE(program.open("a")["ok"]);
  program.images(3);
  program.close();
  EXPECT_TRUE(program.ask("facts")["ok"]);
  EXPECT_TRUE(lamp.asked.empty()) << "nobody asked for a level";
  EXPECT_TRUE(program.state()["lamp_w_m2"].is_null());
}

/// **The `warn`s of an owed session are one kept entry, however many** (XY-072): the last band, who asked it, how many asks and between
/// which times. A slider's every step does not lengthen what outlives the tracker (XY-069), and nothing is written while it is owed.
TEST(Restarted, many_bands_asked_while_not_recorded_keep_one_entry) {
  Kept kept = Kept::made();
  {
    Program program(&kept);
    program.images(3);
    ASSERT_TRUE(program.open("a")["ok"]);
    program.images(3);
  }
  kept.starting({1, "it was killed", "", 1});
  Program program(&kept, nullptr, nullptr, nullptr, true);
  ASSERT_TRUE(says(program.state(), "IS NOT RECORDED since the restart"));
  const auto warn = [&](int step) {
    return program.ask("warn", {{"who", "a tester"}, {"lamp_dim_band", step % 2 == 0 ? 0.1 : 0.15}})["ok"].get<bool>();
  };
  for (int step = 1; step <= 10; ++step) ASSERT_TRUE(warn(step));
  const std::size_t after_10 = kept.text()->size();
  for (int step = 11; step <= 1000; ++step) ASSERT_TRUE(warn(step));
  const Json now = Json::parse(*kept.text());
  EXPECT_LE(kept.text()->size(), after_10 + 4) << "only the count's digits grow";
  EXPECT_EQ(now["owed_warn"]["asks"], 1000) << "kept to the last ask";
  EXPECT_EQ(now["owed_warn"]["value"], 0.1);
  EXPECT_EQ(now["owed_warn"]["who"], "a tester");
  EXPECT_LE(now["owed_warn"]["first_lab_ns"].get<std::int64_t>(), now["owed_warn"]["last_lab_ns"].get<std::int64_t>());
  for (const auto& one : std::filesystem::recursive_directory_iterator(program.folder.at)) {
    EXPECT_FALSE(one.path().filename().string().starts_with("lamp_dim_band")) << "nothing written while it is owed: " << one.path();
  }
}

/// **A log that nobody reads does not hold up a restart's lamp** (XY-072): with stderr a pipe already full, a restart that has something
/// to say before it asks the lamp for its level, a band it cannot take up, still asks it, and starts.
TEST(Restarted, a_full_log_does_not_hold_up_the_lamp) {
  Kept kept = Kept::made();
  {
    WatchedLamp lamp(kept);
    Program program(&kept, &lamp);
    ASSERT_TRUE(program.ask("lamp", {{"who", "a tester"}, {"level_w_m2", 20}})["ok"]);
  }
  Json was = Json::parse(*kept.text());
  was["lamp_dim_band"] = 0.35;  // said in the log, before the lamp is asked
  ASSERT_TRUE(kept.keep(was.dump()));
  kept.starting({1, "it was killed", "", 1});
  std::array<int, 2> pipe_ends{};
  ASSERT_EQ(::pipe(pipe_ends.data()), 0);
  const int flags = fcntl(pipe_ends[1], F_GETFL);
  ASSERT_EQ(fcntl(pipe_ends[1], F_SETFL, flags | O_NONBLOCK), 0);
  const std::string block(4096, 'x');
  while (::write(pipe_ends[1], block.data(), block.size()) > 0) {
  }
  ASSERT_EQ(fcntl(pipe_ends[1], F_SETFL, flags), 0);  // full, and a write to it waits
  const int stderr_was = ::dup(STDERR_FILENO);
  ASSERT_EQ(::dup2(pipe_ends[1], STDERR_FILENO), STDERR_FILENO);
  WatchedLamp lamp(kept);
  std::unique_ptr<Program> program;
  std::atomic<bool> started = false;
  std::thread start([&] {
    program = std::make_unique<Program>(&kept, &lamp);
    started = true;
  });
  const bool in_time = comes([&] { return started.load(); });
  if (!in_time) {  // let it go, to end the test
    std::string drained(1 << 16, '\0');
    const int read_flags = fcntl(pipe_ends[0], F_GETFL);
    fcntl(pipe_ends[0], F_SETFL, read_flags | O_NONBLOCK);
    while (!started) {
      [[maybe_unused]] const ssize_t got = ::read(pipe_ends[0], drained.data(), drained.size());
      std::this_thread::sleep_for(10ms);
    }
  }
  start.join();
  ::dup2(stderr_was, STDERR_FILENO);
  ::close(stderr_was), ::close(pipe_ends[0]), ::close(pipe_ends[1]);
  EXPECT_TRUE(in_time) << "the restart waited on its log";
  EXPECT_EQ(lamp.asked, std::vector{20});
  EXPECT_TRUE(says(program->state(), "could not be taken up")) << "still said on the console";
}

/// What `Program`'s two cameras need, full.
Space::Needs needs() { return needs_of(plain_setup(1000, kWide, kHigh), {}); }

TEST(Storage, the_console_is_told_what_still_fits_and_what_was_given_up) {
  Program program;
  const auto storage = [&] { return program.state()["storage"]; };
  const auto shows = [&](const std::string& step) { return comes([&] { return storage()["step"] == step; }); };
  // Nothing is open: what would fit if one were opened now.
  program.free = room_for(needs(), 2 * 3600);
  ASSERT_TRUE(comes([&] { return storage()["hours_left"].is_object() && storage()["hours_left"]["full"] == 2.0; })) << program.state();
  EXPECT_EQ(storage()["step"], "enough");
  EXPECT_GT(storage()["hours_left"]["condensed"], 2.0);
  EXPECT_NEAR(storage()["free_gb"].get<double>(), static_cast<double>(program.free) / 1e9, 0.1);
  EXPECT_TRUE(program.state()["recording"].is_null());
  EXPECT_FALSE(says(program.state(), "room for"));
  // Judged by condensed video, which a session opened now keeps: half an hour of full video is no warning.
  program.free = room_for(needs(), 1800);
  ASSERT_TRUE(comes([&] { return storage()["hours_left"]["full"] == 0.5; })) << program.state();
  EXPECT_EQ(storage()["step"], "enough");
  EXPECT_FALSE(says(program.state(), "room for")) << program.state()["warnings"];
  program.free = room_for(needs(), 150);
  ASSERT_TRUE(shows("low"));
  EXPECT_TRUE(says(program.state(), " of condensed video, which a session keeps (0 h of full, for bursts)")) << program.state()["warnings"];

  program.images(3);
  program.free = std::uint64_t{1} << 60;
  ASSERT_TRUE(shows("enough"));
  ASSERT_TRUE(program.open("a")["ok"]);
  EXPECT_EQ(program.state()["recording"]["given_up"], Json::array());
  const std::vector<std::pair<std::uint64_t, std::pair<std::string, std::string>>> steps{
      // A little more than half an hour: what waits in memory to be written counts as taken (P56), and the hours are shown cut down.
      {room_for(needs(), 1800) + (1 << 20), {"low", "the drive has room for only 0.5 h of full video"}},
      {room_for(needs(), 300), {"condensed", "only condensed video is kept from here on: room for less than 10 minutes more of full video"}},
      {room_for(needs(), 0) - 1'000'000'000, {"no video", "no video is kept any more: what room is left is for 4 h of patches and measurements"}},
      {static_cast<std::uint64_t>(needs().rows * 7 * 3600), {"no patches", "only measurements are kept any more: what room is left is for 8 h of measurements"}}};
  std::size_t count = 0;
  for (const auto& [bytes, said] : steps) {
    program.free = bytes;
    ASSERT_TRUE(shows(said.first)) << said.first << program.state();
    ASSERT_TRUE(comes([&] { return program.state()["recording"]["given_up"].size() == count + 1; })) << said.first;
    ++count;
    EXPECT_TRUE(says(program.state(), said.second)) << said.first << program.state()["warnings"];
  }
  EXPECT_FALSE(says(program.state(), "of condensed")) << "there is no video to have room for";
  const Json last = program.close();
  Json written = Json::array();
  for (const Json& one : program.events("a")) {
    const std::string name = one["event"];
    if (name == "space_low" || name == "condensed" || name == "video_stopped" || name == "patches_stopped") written.push_back(one);
  }
  EXPECT_EQ(last["given_up"], written) << "as they are in events.jsonl";
  EXPECT_EQ(written.size(), 4U);
}

TEST(Storage, a_persons_own_word_is_shown_and_is_no_warning) {
  Program program;
  program.images(3);
  ASSERT_TRUE(program.open("a")["ok"]);
  ASSERT_TRUE(program.ask("video", {{"who", "a tester"}, {"video", "condensed"}})["ok"]);
  ASSERT_TRUE(comes([&] { return program.state()["recording"]["given_up"].size() == 1; }));
  EXPECT_EQ(program.state()["recording"]["given_up"][0]["who"], "a tester");
  EXPECT_FALSE(says(program.state(), "condensed"));
}

TEST(Storage, a_check_says_before_the_start_whether_the_planned_hours_fit) {
  Program program;
  const auto check = [&](const Json& planned) {
    Json out;
    EXPECT_TRUE(comes([&] { return (out = program.ask("check", {{"what", "storage"}, {"hours", planned}}))["stage"] != "collecting"; }));
    return out;
  };
  program.free = room_for(needs(), 2 * 3600);
  ASSERT_TRUE(comes([&] { return program.state()["storage"]["hours_left"].is_object() && program.state()["storage"]["hours_left"]["full"] == 2.0; }));
  const double condensed = program.state()["storage"]["hours_left"]["condensed"];
  ASSERT_GT(condensed, 3);
  ASSERT_LT(condensed, 20);
  Json said = check(1.5);
  EXPECT_EQ(said["fits"], (Json{{"full", true}, {"condensed", true}})) << said;
  EXPECT_EQ(said["warnings"], Json::array());
  EXPECT_EQ(said["hours_left"]["full"], 2.0);
  said = check(3);
  EXPECT_EQ(said["fits"], (Json{{"full", false}, {"condensed", true}})) << said;
  EXPECT_EQ(said["warnings"], Json::array()) << "sessions keep condensed video; full is for bursts";
  said = check(20);
  EXPECT_EQ(said["fits"], (Json{{"full", false}, {"condensed", false}})) << said;
  EXPECT_TRUE(says(said, "even if condensed, and 20 h are planned. When video stops, measurements go on")) << said;
  for (const Json& bad : {Json(0), Json(-1), Json(24.5), Json("3"), Json(nullptr)}) EXPECT_FALSE(program.ask("check", {{"what", "storage"}, {"hours", bad}})["ok"]) << bad;
  EXPECT_FALSE(program.ask("check", {{"what", "storage"}})["ok"]);
  EXPECT_FALSE(program.ask("check", {{"what", "animal"}, {"hours", 3}})["ok"]);
  program.gone = true;
  ASSERT_TRUE(comes([&] { return says(program.state(), "the folder that video goes to is not there"); }));
  EXPECT_TRUE(program.state()["storage"]["hours_left"].is_null());
  EXPECT_FALSE(check(1)["ok"]) << "a drive that is not there has no room";
}

/// The drive stands still before a session, and again in the middle of one.
TEST(Storage, a_drive_that_stands_still_keeps_no_answer_and_no_sample) {
  Program program;
  program.images(3);
  ASSERT_TRUE(comes([&] { return program.state()["storage"]["step"] == "enough"; }));
  const auto stands_still = [&] {
    program.still = true;
    ASSERT_TRUE(comes([&] { return says(program.state(), "has not answered for"); }));
    const std::int64_t start = real_clock().now();
    for (int k = 0; k < 50; ++k) {
      const Json state = program.state();
      ASSERT_TRUE(state["ok"]);
      for (const char* const name : {"free_gb", "hours_left", "step", "waiting_for_nas"}) EXPECT_TRUE(state["storage"][name].is_null()) << name;
      program.images(1);
    }
    // A limit to end a test that has gone wrong, and no claim about speed: one that waited would never have come here.
    EXPECT_LT(real_clock().now() - start, 10'000'000'000);
    EXPECT_FALSE(program.ask("check", {{"what", "storage"}, {"hours", 1}})["ok"]);
  };
  stands_still();
  const Json refused = program.open("a");
  EXPECT_NE(refused["why"].get<std::string>().find("does not answer"), std::string::npos) << refused;
  EXPECT_FALSE(fs::exists(program.folder.at / "a" / "xeyes"));
  program.still = false;
  ASSERT_TRUE(program.open("a")["ok"]);
  stands_still();
  EXPECT_FALSE(program.state()["recording"].is_null());
  program.still = false;
  ASSERT_TRUE(comes([&] { return program.state()["storage"]["step"] == "enough"; }));
  const Json last = program.close();
  EXPECT_EQ(last["rows"], 50);
  EXPECT_EQ(last["could_not_write"], 0);
}

TEST(Storage, what_waits_for_the_labs_storage_is_counted) {
  Program program;
  const fs::path root = program.folder.at / "storage", lab = root / "lab";  // a mistake, but one that must not count as waiting
  fs::create_directories(lab);
  mark_lab_storage(lab.string());
  const auto waiting = [&](std::uint64_t count) { return comes([&] { return program.state()["storage"]["waiting_for_nas"] == count; }); };
  EXPECT_TRUE(waiting(0));
  program.images(3);
  ASSERT_TRUE(program.open("a")["ok"]);
  program.images(20);
  std::this_thread::sleep_for(50ms);  // counted again and again while it is written
  EXPECT_TRUE(waiting(0)) << "what is being recorded does not wait";
  program.close();
  EXPECT_TRUE(waiting(3)) << "both eyes' video, and the patches: " << program.state()["storage"];
  ASSERT_TRUE(program.open("b")["ok"]);
  program.images(5);
  EXPECT_TRUE(waiting(3)) << "those of the session before, while the next is recorded";
  program.close();
  EXPECT_TRUE(waiting(6));
  program.free = room_for(needs(), 150);  // too little for condensed video, which is what is judged before a session
  EXPECT_TRUE(comes([&] { return says(program.state(), "6 files wait there to be copied to the lab's storage, which makes room"); })) << program.state()["warnings"];
  const std::string out = (program.folder.at / "lab").string();
  fs::create_directories(out), mark_lab_storage(out);
  EXPECT_EQ(copy_recordings({.from = (root / "a").string(), .to = out + "/a"}).removed, 3U);
  EXPECT_TRUE(waiting(3));
  EXPECT_EQ(copy_recordings({.from = (root / "b").string(), .to = out + "/b", .keep = true}).checked, 3U);
  EXPECT_TRUE(waiting(0)) << "still here, as asked, and no longer waiting";
  EXPECT_EQ(program.open("b")["recording"], 2);
  program.images(5);
  std::this_thread::sleep_for(50ms);
  EXPECT_TRUE(waiting(0)) << "nor does the session's second recording, while it is written";
  EXPECT_EQ(program.close()["recording"], 2);
  EXPECT_TRUE(waiting(3)) << "and then that one alone";
}

TEST(Storage, a_drive_that_has_answered_owes_nothing_until_it_is_asked_again) {
  const Folder folder;
  std::atomic<bool> still{false};
  StorageWatch watch({.root = (folder.at / "storage").string(), .look_s = 60, .free_bytes = [&](const std::string&) {
                        while (still) std::this_thread::sleep_for(1ms);
                        return std::optional(std::uint64_t{5});
                      }});
  ASSERT_TRUE(comes([&] { return watch.seen().waiting.has_value(); }));
  for (int k = 0; k < 3; ++k) ASSERT_TRUE(watch.answers(10s));
  std::this_thread::sleep_for(20ms);
  EXPECT_EQ(watch.seen().quiet_s, 0);
  EXPECT_EQ(watch.seen().free_bytes, 5U);
  still = true;
  EXPECT_FALSE(watch.answers(20ms));
  EXPECT_GT(watch.seen().quiet_s, 0.01);
  still = false;
  EXPECT_TRUE(watch.answers(10s));
}

TEST(Storage, counting_follows_no_link_and_looks_into_every_folder) {
  const Folder folder;
  const fs::path root = folder.at / "storage";
  const auto recording = [](const fs::path& at, int files) {
    fs::create_directories(at / "video");
    std::ofstream(at / "storage.json") << "{}";
    for (int k = 1; k <= files; ++k) std::ofstream(at / "video" / ("left-000" + std::to_string(k) + ".ximg")) << "x";
    std::ofstream(at / "video" / "left-0001.json") << "{}";
    std::ofstream(at / "video" / "notes.ximg") << "x";
  };
  const auto waiting = [&](const std::string& recorded = "") { return waiting_to_be_copied(root.string(), recorded, [] {}); };
  EXPECT_EQ(waiting(), 0U);
  recording(root / "x/y/1", 2);
  recording(root / "x/y/2", 3);
  recording(folder.at / "elsewhere", 4);
  fs::create_directory_symlink(folder.at / "elsewhere", root / "link");
  fs::create_symlink(folder.at / "elsewhere/video/left-0001.ximg", root / "x/y/1/video/right-0001.ximg");
  fs::create_directories(root / "no recording/video");
  std::ofstream(root / "no recording/video/left-0001.ximg") << "x";
  EXPECT_EQ(waiting(), 5U);
  EXPECT_EQ(waiting("x/y/2"), 2U);
  EXPECT_EQ(waiting("x/y/2/"), 2U);
  EXPECT_EQ(waiting("./x//y/1"), 3U);
  recording(root / "lab/a", 1);
  mark_lab_storage((root / "lab").string());
  EXPECT_EQ(waiting(), 5U) << "what is in the lab's storage has come there";
  std::ofstream(root / "x/y/1/copies.jsonl") << "{\"event\":\"kept\",\"file\":\"video/left-0001.ximg\"}\n{\"event\":\"checked\",\"file\":\"video/left-0002.ximg\"}\n{\"eve";
  EXPECT_EQ(waiting(), 4U) << "one was checked; one was only kept, and waits";
  EXPECT_EQ(waiting_to_be_copied((root / "nowhere").string(), "", [] {}), 0U);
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
  fs::create_directories(storage / "1");
  std::ofstream(storage / "1" / "mine") << "x";
  EXPECT_EQ(program.open("a")["recording"], 2);
  EXPECT_EQ(text(storage / "1" / "mine"), "x");
}

}  // namespace
}  // namespace xgaze
