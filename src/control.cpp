#include "xgaze/control.hpp"

#include <nlohmann/json.hpp>
#include <poll.h>
#include <unistd.h>
#include <zmq.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>

#include "control_asked.hpp"
#include "control_socket.hpp"
#include "kept.hpp"
#include "lamp_dim.hpp"
#include "watch.hpp"
#include "setting_facts.hpp"
#include "setting_names.hpp"
#include "storage_watch.hpp"
#include "xgaze/copy.hpp"
#include "xgaze/preview.hpp"
#include "xgaze/suggest.hpp"
#include "xgaze/version.hpp"

namespace xgaze {
namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

constexpr std::array kEyes{"left", "right"};
constexpr std::array kMarkWords{"good", "blink", "P1 lost", "P4 lost", "pupil lost", "late", "not believable", "no image"};
constexpr std::array<int, 2> kSpeeds{500, 1000};  // the design's
constexpr double kLookedPerSecond = 25;           // images of each eye, while somebody collects
constexpr double kAheadS = 10;                    // the farthest a change may wait for its pulse
constexpr double kDroppedPercent = 1;             // the design's warning (§7)
constexpr std::array kSteps{"enough", "low", "condensed", "no video", "no patches"};  // `SpaceState`
constexpr double kLongestSessionH = 24;
constexpr double kWorsePercent = 1;               // lost samples that doubled, but stay under this, are chance
constexpr double kSeenEnough = 0.25;              // of the images: P1 found in fewer says little of how bright it is

Json list(const std::vector<double>& values) { return values.size() == 1 ? Json(values[0]) : Json(values); }
/// To so many places. Null if there is no number.
Json rounded(double value, int places) {
  const double by = std::pow(10, places);
  return std::isfinite(value) ? Json(std::round(value * by) / by) : Json(nullptr);
}

/// One setting of one eye that waits for a trial's end.
struct Waiting {
  std::vector<double> is;
  std::string who;
};
using Place = std::pair<std::size_t, std::string>;  // the eye, and the setting's name

}  // namespace

struct Control::Work {
  explicit Work(Parts given)
      : parts(std::move(given)),
        setup(parts.setup),
        lamp(parts.lamp ? *parts.lamp : no_lamp),
        motors(parts.motors ? *parts.motors : no_motors),
        clock(parts.options.clock) {
    const std::optional<std::string> was = parts.kept ? parts.kept->text() : std::nullopt;
    for (const std::string& one : setup.notes) note(one);
    if (was) take_up_settings(*was), take_up_band();
    if (!parts.address.empty()) {
      preview = pictures();
      console.emplace(context, parts.address);
    }
    if (!parts.storage_root.empty()) {
      drive = std::make_unique<StorageWatch>(
          StorageWatch::Options{parts.storage_root, setup.space.look_s, parts.limits.free_bytes, parts.limits.at_thread_start});
    }
    if (was) take_up_lamp();
    tracker = made(setup);
    heat_gate->to(tracker.get());
    if (parts.record && !was) {  // after a restart, what was open then. Told what the cameras are, and recorded from the first image
      Recording made = begin(*parts.record, parts.keep);
      tracker->record_from_start(made.recorder.get());
      rig_to(made.recorder.get());
      recording = std::move(made);
    }
    tracker->start();
    snapshot();
    if (was) take_up_session();
    keep();
  }
  ~Work() {
    heat_gate->to(nullptr);  // the recorder's thread may still ask, after the tracker is gone
    if (thinking.joinable()) thinking.join();
    if (preview) preview->collect_no_more();
  }

  std::unique_ptr<Preview> pictures() {
    Preview::Options options;
    options.address = parts.pictures, options.per_second = parts.pictures_per_second;
    options.at_thread_start = parts.limits.at_thread_start;
    options.clock = &clock;
    // After a restart where they came from before, if nobody has taken that: whoever looks then goes on looking.
    if (const std::uint32_t port = parts.kept ? parts.kept->signs().pictures.load() : 0; port != 0) {
      Preview::Options same = options;
      same.address = options.address.substr(0, options.address.rfind(':') + 1) + std::to_string(port);
      try {
        return std::make_unique<Preview>(setup.eyes[0].camera, same);
      } catch (const std::invalid_argument&) {
      }
    }
    return std::make_unique<Preview>(setup.eyes[0].camera, options);
  }

  // What outlives this program --------------------------------------------------------------------------------------

  /// For the next one, should this one stop: the settings, what waits, the session and the lamp's level, as they are now.
  void keep() {
    if (!parts.kept) return;
    Json all{{"number", setup.number}, {"rate_hz", rate_hz()}, {"waiting", said_waiting()}, {"automatic", automatic}};
    for (std::size_t k = 0; k < 2; ++k) {
      Json& eye = all[kEyes[k]] = Json::object();
      Settings find = setup.eyes[k].find;
      Limits judge = setup.eyes[k].judge;
      for (const auto& [name, places] : setting_names(find, judge)) {
        for (const Number& one : places) eye[name].push_back(one(nullptr));
      }
    }
    all["lamp_w_m2"] = lamp.level() && !lamp_asked ? Json(*lamp.level()) : Json(nullptr);
    all["lamp_said"] = lamp_said;
    all["lamp_dim_band"] = setup.lamp_dim_band;
    all["lamp_dim_said"] = dim_said;  // a restart holds a warning that was on (XY-072)
    all["owed_warn"] = owed_warn;
    all["p1_usual"] = {rounded(p1_usual[0], 3), rounded(p1_usual[1], 3)};
    all["watched_usual"] = Json::array();
    for (const Watched& one : watched_usual) all["watched_usual"].push_back({rounded(one.p1_wide, 6), rounded(one.p4_wide, 6), rounded(one.x, 6), rounded(one.y, 6)});
    const bool open = recording && recording->stage == Recording::Stage::open;
    if (open || owed) {
      const Places& places = open ? recording->places : owed->places;
      const bool full = open ? std::string_view(recording->video()) == "full" : owed->keep == Keep::full;
      all["session"] = {{"folder", places.session}, {"under", places.storage_path}, {"session", places.session_id}, {"animal", places.animal},
                        {"viewing", places.viewing}, {"video", full ? "full" : "condensed"}};
    } else {
      all["session"] = nullptr;
    }
    if (!parts.kept->keep(all.dump(-1, ' ', false, Json::error_handler_t::replace))) trouble_kept = true;
  }

  /// As the one before had them. What cannot be used is left as the settings' file has it, and said.
  void take_up_settings(const std::string& text) {
    try {
      before = Json::parse(text);
      Setup was = setup;
      was.number = before.at("number").get<std::uint32_t>();
      for (std::size_t k = 0; k < 2; ++k) {
        was.eyes[k].camera.rate_hz = before.at("rate_hz").get<double>();
        const auto names = setting_names(was.eyes[k].find, was.eyes[k].judge);
        for (const auto& [name, numbers] : before.at(kEyes[k]).items()) {
          const auto is = numbers.get<std::vector<double>>();
          if (names.at(name).size() != is.size()) throw std::invalid_argument(name);
          for (std::size_t n = 0; n < is.size(); ++n) names.at(name)[n](&is[n]);
        }
      }
      const Setup from_file = std::exchange(setup, was);
      try {
        with({});
      } catch (...) {
        setup = from_file;
        throw;
      }
      for (const Json& one : before.at("waiting")) {
        const Json& is = one.at("is");
        waiting[{one.at("eye") == kEyes[1] ? 1U : 0U, one.at("setting").get<std::string>()}] = {
            is.is_array() ? is.get<std::vector<double>>() : std::vector{is.get<double>()}, one.at("who").get<std::string>()};
      }
      automatic = before.at("automatic").get<bool>();
      for (std::size_t k = 0; k < 2; ++k) {
        if (const Json& usual = before.at("p1_usual").at(k); usual.is_number()) p1_usual[k] = usual.get<double>();
      }
      if (const auto all = before.find("watched_usual"); all != before.end()) {  // of the session's start, not of the restart's
        for (std::size_t k = 0; k < 2; ++k) {
          const Json& one = all->at(k);
          if (std::all_of(one.begin(), one.end(), [](const Json& v) { return v.is_number(); }) && one.size() == 4)
            watched_usual[k] = {one[0].get<double>(), one[1].get<double>(), one[2].get<double>(), one[3].get<double>()};
        }
      }
      // Whether the lamp's warning was on, with the brightness it is judged against: a restart does not end it (XY-072).
      if (const auto said = before.find("lamp_dim_said"); said != before.end()) dim_said = said->get<std::array<bool, 2>>();
    } catch (const std::exception& e) {
      waiting.clear();
      not_taken_up.push_back(std::string("the settings from before the restart could not be taken up, and those of the settings' file hold: ") + e.what());
    }
  }

  /// The lamp warning's band as a person set it (`warn`), by itself: one that does not go with this settings' file leaves the file's band,
  /// says so, and costs none of the other settings (XY-072).
  void take_up_band() {
    const auto band = before.is_object() ? before.find("lamp_dim_band") : before.end();
    if (!before.is_object() || band == before.end()) return;
    const double is = band->is_number() ? band->get<double>() : std::numeric_limits<double>::quiet_NaN();
    const std::string why = !lamp_dim_band_allowed(is) ? "it is not from 0 to 0.2" : lamp_dim_band_refused(is, setup.lamp_dim_part);
    if (why.empty()) {
      setup.lamp_dim_band = is;
      return;
    }
    note("the lamp warning's band from before the restart, " + band->dump() + ", could not be taken up (" + why + "): the settings' file's " +
         short_(setup.lamp_dim_band) + " holds");
  }
  /// Said on the console, in every recording's first lines while it stands, and in the log if somebody takes it: **a reader that has
  /// stopped reading must not stop this program**, which may not have asked the lamp for its level yet. As `xgaze-run`'s `say`.
  void note(const std::string& words) {
    not_taken_up.push_back(words);
    const std::string line = "xgaze-track: " + words + "\n";
    pollfd out{STDERR_FILENO, POLLOUT, 0};
    if (::poll(&out, 1, 0) != 1 || !(out.revents & POLLOUT)) return;
    [[maybe_unused]] const ssize_t wrote = ::write(STDERR_FILENO, line.data(), std::min<std::size_t>(line.size(), 1000));
  }

  /// **The lamp comes back only at the level that a person had set, or off if that cannot be known or is no level any more.** This
  /// asks for a level by itself, and nothing else does (`Lamp`).
  void take_up_lamp() {
    if (!lamp.absent().empty()) return;
    const Json level = before.is_object() ? before.value("lamp_w_m2", Json()) : Json();
    lamp_said = lamp_after_restart(lamp, level.is_number_integer() ? std::optional(level.get<std::int64_t>()) : std::nullopt);
    // As it was left by the restart before: said until a person sets a level, however many restarts come between.
    const Json said = before.is_object() ? before.value("lamp_said", Json()) : Json();
    if (lamp_said.empty() && said.is_string()) lamp_said = said.get<std::string>();
    if (!lamp_said.empty()) not_taken_up.push_back(lamp_said);
  }
  /// The session that was open goes on, in a recording of its own, from the next image.
  void take_up_session() {
    const Json open = before.is_object() ? before.value("session", Json()) : Json();
    if (!open.is_object()) return;
    Places places;
    places.session = open.value("folder", ""), places.storage_path = open.value("under", "");
    places.session_id = open.value("session", ""), places.animal = open.value("animal", ""), places.viewing = open.value("viewing", "");
    places.storage_name = parts.storage_name, places.storage_root = parts.storage_root;
    owed = Owed{places, open.value("video", "") == "full" ? Keep::full : Keep::condensed, "the drive that video goes to does not answer", 0};
    if (const Json warn = before.value("owed_warn", Json()); warn.is_object()) owed_warn = warn;
    if (drive && drive->answers(1s)) try_to_go_on();
  }
  /// Why what waits for a session's end waits, while the session is owed.
  std::string not_recorded_yet() const {
    return "session " + owed->places.session_id + " is open, not recorded since the restart: close it first";
  }
  /// The session of before is being recorded again.
  void went_on() {
    const Kept::Start start = parts.kept->start();
    recording->recorder->event({.event = "restarted", .why = std::string_view(start.why).substr(0, 400), .value = static_cast<double>(start.restarts), .who = start.who});
    // The `warn`s while the session was not recorded come now, after `restarted`, as their last; without room, beside the recordings.
    if (owed_warn.is_object()) {
      const std::string why = "asked while the session was not recorded since a restart: the last of " + owed_warn["asks"].dump() +
                              ", asked from lab_ns " + owed_warn["first_lab_ns"].dump() + " to " + owed_warn["last_lab_ns"].dump();
      const std::string who = owed_warn.value("who", "");
      if (recording->recorder->event({.event = "lamp_dim_band", .why = why, .value = owed_warn.value("value", 0.0), .who = who})) owed_warn = nullptr;
    }
    write_owed_warn(owed->places.session);
    owed.reset();
  }
  /// One that could not go on yet is tried again, while the drive answers.
  void try_to_go_on() {
    if (!owed || recording || real_clock().now() < owed->next_ns) return;
    owed->next_ns = real_clock().now() + std::llround(parts.drive_s * 1e9);
    if (!drive) return;
    if (const StorageWatch::Seen seen = drive->seen(); !seen.looked || !seen.free_bytes || seen.quiet_s > parts.drive_s) return;
    try {
      open(owed->places, owed->keep);
      went_on();
      keep();
    } catch (const std::exception& e) {
      owed->why = e.what();
    }
  }

  // The tracker -------------------------------------------------------------------------------------------------

  std::unique_ptr<Tracker> made(const Setup& with) {
    Tracker::Options options = parts.options;
    options.recorder = recording ? recording->recorder.get() : nullptr;
    if (parts.kept) {
      // With one camera gone, the other eye's positions are worth having; at a first start a person is there to see to it.
      options.one_camera_will_do = parts.kept->start().restarts > 0;
      options.sent_at = &parts.kept->signs().sent_ns, options.sent_pulse = &parts.kept->signs().pulse;
    }
    if (preview) {
      options.look = [to = preview.get()](const ImageHeader& header, std::span<const std::uint8_t> pixels, const Found& found,
                                          const live::EyeSample& said) { to->seen(header, pixels, found, said); };
    }
    return parts.make(with, std::move(options));
  }

  double rate_hz() const { return setup.eyes[0].camera.rate_hz; }

  /// Until every thread has gone over to the last change. False if one waits for a pulse that has not come.
  bool settled() {
    for (int ms = 0; ms < 400; ++ms) {
      if (tracker->settled()) return true;
      std::this_thread::sleep_for(1ms);
    }
    return tracker->settled();
  }

  // What has gone by, over the last seconds -----------------------------------------------------------------------

  struct Then {
    std::int64_t at_ns = 0;
    Tracker::Counts counts;
  };
  bool snapshot() {
    const std::int64_t now = real_clock().now();
    if (!past.empty() && now - past.back().at_ns < 1'000'000'000) return false;
    past.push_back({now, tracker->counts()});
    // The oldest kept is the window's start; before a change, longer, to compare with.
    while (past.size() > 2 && now - past[1].at_ns >= std::llround(parts.window_s * 1e9)) past.pop_front();
    return true;
  }

  /// Samples of one eye that were not good, percent of all pulses between two moments.
  static double lost_percent(const Tracker::Counts& from, const Tracker::Counts& to, std::size_t eye, bool fine) {
    const auto& before = fine ? from.eyes[eye].fine : from.eyes[eye].coarse;
    const auto& after = fine ? to.eyes[eye].fine : to.eyes[eye].coarse;
    std::uint64_t all = to.without_sample - from.without_sample, good = after[0] - before[0];
    for (std::size_t k = 0; k < kMarks; ++k) all += after[k] - before[k];
    return all == 0 ? kNotFound : 100.0 * static_cast<double>(all - good) / static_cast<double>(all);
  }
  static double dropped_percent(const Tracker::Counts& from, const Tracker::Counts& to, std::size_t eye) {
    std::uint64_t all = to.without_sample - from.without_sample, dropped = all;
    for (std::size_t k = 0; k < kMarks; ++k) {
      const std::uint64_t some = to.eyes[eye].coarse[k] - from.eyes[eye].coarse[k];
      all += some;
      if (k == static_cast<std::size_t>(live::Mark::late) || k == static_cast<std::size_t>(live::Mark::no_image)) dropped += some;
    }
    return all == 0 ? kNotFound : 100.0 * static_cast<double>(dropped) / static_cast<double>(all);
  }

  // What is wrong now ------------------------------------------------------------------------------------------------

  /// How bright P1 was on average between two moments; nothing if it was found in too few images to tell.
  static double p1_between(const Tracker::EyeCounts& from, const Tracker::EyeCounts& to) {
    const auto images = static_cast<double>(to.images - from.images), seen = static_cast<double>(to.p1_seen - from.p1_seen);
    return seen > 0 && seen >= kSeenEnough * images ? (to.p1_sum - from.p1_sum) / seen : kNotFound;
  }
  /// P1 as bright as it was in the first seconds at this level of the lamp, 1; nothing until those are over.
  double p1_part(const Tracker::Counts& from, const Tracker::Counts& to, std::size_t eye) const {
    return p1_between(from.eyes[eye], to.eyes[eye]) / p1_usual[eye];
  }
  /// How wide its spots were and where the eye was between two moments, on average.
  static Watched watched_between(const Tracker::EyeCounts& from, const Tracker::EyeCounts& to) {
    const auto images = static_cast<double>(to.images - from.images);
    const auto mean_mm = [images](std::uint64_t seen, double um) {
      return seen > 0 && static_cast<double>(seen) >= kSeenEnough * images ? um / static_cast<double>(seen) / 1000 : kNotFound;
    };
    const std::uint64_t placed = to.place_seen - from.place_seen;
    return {mean_mm(to.p1_wide_seen - from.p1_wide_seen, to.p1_wide_um - from.p1_wide_um),
            mean_mm(to.p4_wide_seen - from.p4_wide_seen, to.p4_wide_um - from.p4_wide_um),
            mean_mm(placed, to.place_x_um - from.place_x_um), mean_mm(placed, to.place_y_um - from.place_y_um)};
  }
  /// What the watch on focus and on the head compares with begins anew: a session began, or something was moved.
  void watch_anew() { watched_usual = {}, watched_from_ns = real_clock().now(); }
  void learn_the_usual_look() {
    if (past.size() < 2 || past.front().at_ns < watched_from_ns || past.back().at_ns - past.front().at_ns < std::llround((parts.window_s - 1) * 1e9)) return;
    for (std::size_t k = 0; k < 2; ++k) {
      if (watched_usual[k].whole()) continue;
      const Watched now = watched_between(past.front().counts.eyes[k], past.back().counts.eyes[k]);
      if (now.whole()) watched_usual[k] = now, keep();
    }
  }
  void learn_the_usual_p1() {
    if (past.size() < 2 || past.back().at_ns - past.front().at_ns < std::llround((parts.window_s - 1) * 1e9)) return;
    for (std::size_t k = 0; k < 2; ++k) {
      if (std::isfinite(p1_usual[k])) continue;
      p1_usual[k] = p1_between(past.front().counts.eyes[k], past.back().counts.eyes[k]);
      if (std::isfinite(p1_usual[k])) keep();
    }
  }

  /// One thing that is wrong: its name in the files, whose it is, and words for a person. Without a name it is on the console only: the
  /// rows have what it was judged from.
  struct Wrong {
    std::string_view event;
    Eye eye;
    std::string words;
  };
  bool already(std::string_view event, Eye eye) const {
    return std::any_of(wrong.begin(), wrong.end(), [&](const Wrong& one) { return one.event == event && one.eye == eye; });
  }
  /// Why that camera gives no more images, if nobody here ended it.
  std::optional<std::string> gone(std::size_t eye) const {
    auto over = tracker->over(eye == 0 ? Eye::left : Eye::right);
    return over == "stopped" ? std::nullopt : over;
  }
  int cameras_gone() const { return (gone(0) ? 1 : 0) + (gone(1) ? 2 : 0); }
  /// `state` shows these, and the recording gets each as it begins and ends. **Nothing is done about any of them here.**
  std::vector<Wrong> all_wrong(const Tracker::Counts& then, const Tracker::Counts& now) const {
    std::vector<Wrong> out;
    if (now.apart > then.apart) {
      out.push_back({"cameras_apart", Eye::not_stated, "the two cameras put one exposure at two times: one camera's file is wrong, or they are out of step. "
                                                       "Each eye by itself is good; the two together are not"});
    }
    bool both_dark = true;
    for (std::size_t k = 0; k < 2; ++k) {
      const Eye side = k == 0 ? Eye::left : Eye::right;
      const std::string eye = std::string("the ") + kEyes[k] + " eye";
      const double dropped = dropped_percent(then, now, k);
      if (const auto over = gone(k)) {
        out.push_back({"camera_lost", side, eye + "'s camera gives no more images: " + *over});
      } else if (dropped > (already("images_dropped", side) ? kDroppedPercent / 2 : kDroppedPercent)) {
        out.push_back({"images_dropped", side, eye + ": " + short_(std::round(dropped * 10) / 10) + "% of its images did not come, or came too late"});
      }
      const double part = p1_part(then, now, k);
      if (lamp_looks_dim(part, setup.lamp_dim_part, setup.lamp_dim_band, dim_said[k])) {  // welfare item 2, the warning only (XY-072)
        out.push_back({"lamp_dim", side, eye + "'s bright reflection is at " + short_(std::round(100 * part)) + "% of what it was: the lamp is dimmer, or something is in its way. Nothing here turns it up"});
      } else if (dim_said[k] && now.eyes[k].images == then.eyes[k].images && !gone(k)) {  // no image to judge by, as after a restart: it holds
        out.push_back({"lamp_dim", side, eye + "'s bright reflection was dim at its last images, and none has come since: the lamp is still taken to be dim. Nothing here turns it up"});
      }
      const Tracker::EyeCounts &from = then.eyes[k], &to = now.eyes[k];
      if (const auto words = dim_words(static_cast<double>(to.p1_seen - from.p1_seen), static_cast<double>(to.p1_dim - from.p1_dim)))
        out.push_back({"", side, eye + "'s " + *words});
      if (const auto words = two_words(static_cast<double>(to.images - from.images), static_cast<double>(to.p1_two - from.p1_two)))
        out.push_back({"", side, eye + "'s " + *words});
      if (const auto words = too_dim_words(static_cast<double>(to.images - from.images), static_cast<double>(to.p1_too_dim - from.p1_too_dim)))
        out.push_back({"", side, eye + "'s " + *words});
      const Watched looks = watched_between(from, to);
      const CameraFacts& camera = setup.eyes[k].camera;
      if (const auto words = soft_words(watched_usual[k], looks, setup.eyes[k].judge.p1_widest_mm, setup.eyes[k].judge.p4_widest_mm))
        out.push_back({"", side, eye + "'s " + *words});
      if (const auto words = slid_words(watched_usual[k], looks, camera.width * camera.um_per_px / 1000, camera.height * camera.um_per_px / 1000))
        out.push_back({"", side, eye + "'s " + *words});
      // Images came, and it was in hardly any of them.
      both_dark &= std::isfinite(p1_usual[k]) && now.eyes[k].images > then.eyes[k].images && !std::isfinite(part);
    }
    if (both_dark) out.push_back({"lamp_dim", Eye::not_stated, "neither eye has shown its bright reflection for " + short_(parts.window_s) + " s: the lamp is off, or both eyes are shut"});
    return out;
  }
  /// The recording gets each as it begins and ends. **Every warning shown is recorded** (PI, 2026-12-13), so this is told both by the look
  /// once a second and by every `state`, which judges the same window whenever it is asked: a dim lamp that came and went between two
  /// looks was on the console and not in the files. Both are the console's thread; an event is handed over without a wait.
  void tell(const std::vector<Wrong>& now) {
    if (!recording || recording->stage != Recording::Stage::open) return;
    if (told_in != begun) told.clear(), told_in = begun;  // each recording has it from its start
    const auto in = [](const std::vector<Wrong>& list, const Wrong& one) {
      return std::any_of(list.begin(), list.end(), [&](const Wrong& other) { return other.event == one.event && other.eye == one.eye; });
    };
    Recorder& to = *recording->recorder;
    for (const Wrong& one : told) {
      if (!one.event.empty() && !in(now, one)) to.event({.event = "fault_over", .why = one.event, .eye = one.eye});
    }
    for (const Wrong& one : now) {
      if (!one.event.empty() && !in(told, one)) to.event({.event = one.event, .why = std::string_view(one.words).substr(0, 400), .eye = one.eye});
    }
    told = now;
  }
  /// What was judged is what the console shows, and the lamp's warning holds from it until P1 is back past its band (XY-072): judged at
  /// the look and at every `state` alike, so neither ends a warning that the other would hold.
  void judged(const std::vector<Wrong>& now) {
    const std::array<bool, 2> was = dim_said;
    for (std::size_t k = 0; k < 2; ++k) {
      const Eye side = k == 0 ? Eye::left : Eye::right;
      dim_said[k] = std::any_of(now.begin(), now.end(), [&](const Wrong& one) { return one.event == "lamp_dim" && one.eye == side; });
    }
    if (dim_said != was) keep();  // for a restart
  }
  void tell_what_is_wrong() {
    const std::vector<Wrong> now = all_wrong(past.front().counts, tracker->counts());
    judged(now);
    tell(now);
    wrong = now;  // only this look's: what `already` halves the dropped images' threshold by is as it was
  }

  /// The console's thread is back at its socket. A silence of one stretch past the time after which `xgaze-run` would answer `state`
  /// in its place ("the tracker has not answered for 5 s") is recorded, with how long it was and the newest pulse when it began:
  /// every warning shown is recorded (PI, 2026-12-13). Whether a request came meanwhile, or an `xgaze-run` answered it, is not known
  /// here, and a wait split across turns of this loop is not recorded (XY-076). This thread is never the path's, and nothing here
  /// asks for memory.
  void heard() {
    const std::int64_t now = real_clock().now(), silent = heard_ns == 0 ? 0 : now - heard_ns;
    if (silent >= std::llround(kAnswerWithinS * 1e9) && recording && recording->stage == Recording::Stage::open) {
      recording->recorder->event({.event = "console_silent",
                                  .why = "this program's console went unanswered this long, past the time after which xeyes-run would answer state for it",
                                  .value = static_cast<double>(silent) / 1e9,
                                  .pulse = heard_pulse});
    }
    heard_ns = now, heard_pulse = tracker->counts().now.pulse;
  }

  // Recording ------------------------------------------------------------------------------------------------------

  struct Recording {
    std::unique_ptr<Recorder> recorder;
    Places places;
    bool condensed = false;  // asked for; the recorder may have come to it by itself
    std::optional<std::uint64_t> from = std::nullopt;  // none: from the first image on
    Tracker::Counts at_start;
    enum class Stage { open, ending, closing } stage = Stage::open;
    const char* video() const {
      const Recorder::Kept kept = recorder->kept();
      return !kept.video ? "stopped" : condensed || kept.condensed ? "condensed" : "full";
    }
  };

  std::uint64_t open(const Places& places, Keep keep) {
    if (recording) throw No(recording->stage == Recording::Stage::open ? "a session is open already: " + in_quotes(recording->places.session_id)
                                                                         : "the session before is still being closed");
    if (tracker->over(Eye::left) && tracker->over(Eye::right)) throw No("both cameras have ended: nothing comes to be recorded");
    if (!settled()) throw No("a change of settings waits for its pulse: open the session once it has come");
    if (!tracker->has_room()) throw No("the pulse count is too high for a session to begin");
    Recording made = begin(places, keep);
    made.at_start = tracker->counts();
    const auto from = tracker->record(made.recorder.get());
    if (!from) {
      if (drive) drive->recording_to("");
      throw No("the pulse count is too high for a session to begin");
    }
    made.from = *from;
    rig_to(made.recorder.get());
    recording = std::move(made);
    return *from;
  }
  Recording begin(const Places& places, Keep keep) {
    Recording made;
    made.places = places;
    made.places.number = next_recording(places);
    if (drive) drive->recording_to(places.storage_path + "/" + std::to_string(made.places.number));  // before it has files that could be counted
    try {
      made.recorder = std::make_unique<Recorder>(made.places, setup, keep, parts.limits, clock, nullptr, hardware_now());
    } catch (...) {
      if (drive) drive->recording_to("");
      throw;
    }
    moved.clear();  // told in this recording's first lines
    ++begun;
    made.condensed = keep == Keep::condensed;
    if (lamp.level()) made.recorder->event({.event = "lamp_level", .value = static_cast<double>(*lamp.level())});
    // What the console goes on showing from before this recording, the recording has from its start: every warning shown is recorded
    // (PI, 2026-12-13). The faults of `all_wrong` it gets at the next look or `state`.
    for (const std::string& one : not_taken_up) made.recorder->event({.event = "not_taken_up", .why = std::string_view(one).substr(0, 400)});
    if (newest_look && newest_look->back) made.recorder->event({.event = "worse_since_change", .why = std::string_view(newest_look->why).substr(0, 400)});
    return made;
  }

  std::uint64_t close() {
    if (!recording) throw No("no session is open");
    if (recording->stage != Recording::Stage::open) throw No("the session is being closed already");
    if (!settled()) throw No("the last change has not been taken up yet: ask again");
    const auto until = tracker->record(nullptr);
    if (!until) throw No("the pulse count is too high");
    recording->stage = Recording::Stage::ending;
    return *until;
  }

  /// A step further with a session that is being closed, if it is time. Never waits.
  void go_on_closing() {
    if (!recording || recording->stage == Recording::Stage::open) return;
    Recorder& recorder = *recording->recorder;
    if (recording->stage == Recording::Stage::ending) {
      if (!tracker->settled()) return;
      rig_to(nullptr);
      recorder.close();
      recording->stage = Recording::Stage::closing;
    }
    if (!recorder.wait(0ns)) return;
    last = said(*recording);
    last["whole"] = recorder.closed();
    whole = whole && recorder.closed();
    recording.reset();
    if (drive) drive->recording_to("");
  }

  static Json said(const Recording& of) {
    const Recorder::Counts c = of.recorder->counts();
    const std::uint64_t lost = c.rows_lost + c.patches_lost + c.eyes[0].lost + c.eyes[1].lost + c.notes_lost + c.exchanges_lost + c.not_noted;
    Json given_up = Json::array();
    for (const std::string& line : of.recorder->given_up()) given_up.push_back(Json::parse(line));
    return {{"session", of.places.session_id.empty() ? Json(nullptr) : Json(of.places.session_id)},
            {"animal", of.places.animal.empty() ? Json(nullptr) : Json(of.places.animal)},
            {"recording", of.places.number},
            {"from", of.from ? Json(*of.from) : Json(nullptr)},
            {"video", of.video()},
            {"given_up", given_up},
            {"rows", c.rows},
            {"could_not_write", lost},
            {"trouble", of.recorder->trouble()}};
  }

  // The drive that video goes to --------------------------------------------------------------------------------------

  /// As it was last seen. **Nothing here asks the drive.**
  struct Storage {
    std::optional<Space> space;  // none: not known, or not known any more
    std::optional<std::uint64_t> waiting;
    std::string trouble;
  };
  Storage storage() const {
    Storage out;
    if (!drive) return out;
    const StorageWatch::Seen seen = drive->seen();
    if (seen.quiet_s > parts.drive_s) {
      out.trouble = "the drive that video goes to has not answered for " + short_(std::floor(seen.quiet_s)) + " s";
      return out;
    }
    if (seen.looked && !seen.free_bytes) {
      out.trouble = "the folder that video goes to is not there";
      return out;
    }
    out.waiting = seen.waiting;
    if (recording) {
      out.space = recording->recorder->space();
    } else if (seen.free_bytes) {  // for a session opened now: condensed, as real sessions are (PI, 2026-12-13)
      const auto free = static_cast<double>(*seen.free_bytes);
      out.space = Space{.needs = needs_of(setup, parts.limits), .limits = setup.space, .storage_bytes = free, .session_bytes = free};
      out.space->state = out.space->calls_for(Keep::condensed);
    }
    return out;
  }
  static Json hours_left(const Space& space) {
    return {{"full", rounded(space.hours_left(Keep::full), 2)}, {"condensed", rounded(space.hours_left(Keep::condensed), 2)}};
  }
  static std::string hours(double value) { return short_(std::floor(value * 10) / 10) + " h"; }
  static std::string that_wait(const Storage& of) {
    const std::uint64_t count = of.waiting.value_or(0);
    return count == 0 ? "" : ". " + std::to_string(count) + (count == 1 ? " file waits" : " files wait") + " there to be copied to the lab's storage, which makes room";
  }

  /// What a person should know of it, in words.
  void warn_of(const Storage& of, Json& warnings) const {
    if (!of.trouble.empty()) warnings.push_back(of.trouble);
    if (recording) {
      const std::vector<std::string> given_up = recording->recorder->given_up();
      const Json last = given_up.empty() ? Json::object() : Json::parse(given_up.back());
      const std::string event = last.value("event", "");
      if (event != "space_low" && last.value("who", "") == "automatic") {
        warnings.push_back(std::string(event == "condensed" ? "only condensed video is kept from here on" : event == "video_stopped" ? "no video is kept any more" : "only measurements are kept any more") +
                           ": " + last.value("why", "") + that_wait(of));
      }
    }
    if (!of.space) return;
    // Judged by what is kept: before a session, condensed, as a session opened now keeps. Full video is for short bursts, and what
    // fits of it is said beside, not warned of.
    const bool only_condensed = !recording || std::string_view(recording->video()) == "condensed";
    if (recording && std::string_view(recording->video()) == "stopped") return;
    if (of.space->calls_for(only_condensed ? Keep::condensed : Keep::full) == SpaceState::enough) return;
    if (!recording) {
      warnings.push_back("the drive has room for only " + hours(of.space->hours_left(Keep::condensed)) + " of condensed video, which a session keeps (" +
                         hours(of.space->hours_left(Keep::full)) + " of full, for bursts)" + that_wait(of));
      return;
    }
    warnings.push_back("the drive has room for only " + (only_condensed ? "" : hours(of.space->hours_left(Keep::full)) + " of full video, or ") +
                       hours(of.space->hours_left(Keep::condensed)) + " of condensed" + that_wait(of));
  }

  /// Exchanges of times go from the rig's thread to whichever recorder is open. That thread is not the path's.
  void rig_to(Recorder* to) {
    const std::lock_guard hold(rig_mutex);
    rig_recorder = to;
  }

  // Settings -------------------------------------------------------------------------------------------------------

  static std::vector<double> value(const Settings& find, const Limits& judge, const std::string& name) {
    Settings s = find;
    Limits l = judge;
    const auto names = setting_names(s, l);
    std::vector<double> out;
    for (const Number& one : names.at(name)) out.push_back(one(nullptr));
    return out;
  }
  static void put(Setup::OneEye& eye, const std::string& name, const std::vector<double>& is) {
    const auto names = setting_names(eye.find, eye.judge);
    for (std::size_t k = 0; k < is.size(); ++k) names.at(name)[k](&is[k]);
  }

  /// One setting as the console sent it, inside what makes sense for it. Throws `No`, with its name.
  static std::vector<double> allowed(const std::string& name, const Json& given) {
    const SettingFact* const fact = fact_of(name);
    if (!fact) throw No("no setting is called " + in_quotes(name));
    const std::size_t count = value({}, {}, name).size();
    const std::size_t sent = given.is_array() ? given.size() : 1;
    if (sent != count) throw No(name + " takes " + std::to_string(count) + (count == 1 ? " number" : " numbers") + ", not " + std::to_string(sent));
    std::vector<double> out;
    for (std::size_t k = 0; k < count; ++k) {
      const double one = Asked::number(given.is_array() ? given[k] : given, name);
      if (!(one >= fact->low && one <= fact->high)) {
        throw No(name + " (" + std::string(fact->label) + ") is " + short_(fact->low) + " to " + short_(fact->high) +
                 (fact->unit.empty() ? "" : " " + std::string(fact->unit)) + ", not " + short_(one));
      }
      if (fact->whole && one != std::floor(one)) throw No(name + " (" + std::string(fact->label) + ") is a whole number, not " + short_(one));
      out.push_back(one);
    }
    return out;
  }

  /// The setup with these in it. Throws `No` if finder or judge could not work with them together.
  Setup with(const std::map<Place, Waiting>& changes) const {
    Setup out = setup;
    for (const auto& [place, one] : changes) put(out.eyes[place.first], place.second, one.is);
    for (std::size_t k = 0; k < 2; ++k) {
      const CameraFacts& camera = out.eyes[k].camera;
      try {
        Finder(out.eyes[k].find, static_cast<int>(camera.width), static_cast<int>(camera.height), static_cast<float>(camera.um_per_px));
        Judge(out.eyes[k].judge, camera.rate_hz);
      } catch (const std::invalid_argument& e) {
        throw No(std::string("these settings do not go together in the ") + kEyes[k] + " eye: " + e.what());
      }
    }
    return out;
  }

  /// Puts some aside until a trial's end, all or none. What is already so leaves the list.
  void put_aside(const std::map<Place, Waiting>& more) {
    std::map<Place, Waiting> all = waiting;
    for (const auto& [place, one] : more) {
      const Setup::OneEye& eye = setup.eyes[place.first];
      if (value(eye.find, eye.judge, place.second) == one.is) all.erase(place);
      else all[place] = one;
    }
    with(all);
    waiting = std::move(all);
  }

  Json said_waiting() const {
    Json out = Json::array();
    for (const auto& [place, one] : waiting) out.push_back(change_of(place, one));
    return out;
  }
  Json change_of(const Place& place, const Waiting& to) const {
    const Setup::OneEye& eye = setup.eyes[place.first];
    return {{"setting", place.second}, {"eye", kEyes[place.first]}, {"was", list(value(eye.find, eye.judge, place.second))}, {"is", list(to.is)}, {"who", to.who}};
  }

  Json said_settings() const {
    Json out{{"number", setup.number}};
    for (std::size_t k = 0; k < 2; ++k) {
      Json& eye = out[kEyes[k]] = Json::object();
      for (const SettingFact& fact : kSettingFacts) {
        const std::string name(fact.name);
        eye[name] = list(value(setup.eyes[k].find, setup.eyes[k].judge, name));
      }
    }
    return out;
  }

  // A few seconds of images, looked at by a thread of its own ---------------------------------------------------------

  struct Look {
    std::array<std::vector<std::vector<std::uint8_t>>, 2> images;
    std::array<std::int64_t, 2> first{}, newest{};
    std::mutex mutex;  // between the pictures' thread, which fills them, and this one
  };
  struct Looked {
    std::uint64_t id = 0;
    bool back = false;  // the settings before the last change, offered again
    std::array<Suggestion, 2> eyes;
    std::array<double, 2> lost_fine{kNotFound, kNotFound}, lost_coarse{kNotFound, kNotFound};
    std::string why;
  };

  std::size_t images_wanted() const { return static_cast<std::size_t>(std::ceil(look_s * kLookedPerSecond)); }

  void begin_look(double seconds) {
    look = std::make_shared<Look>();
    look_s = seconds;
    look_began = real_clock().now(), look_at_start = tracker->counts();
    const std::size_t wanted = images_wanted();
    for (auto& eye : look->images) eye.reserve(wanted);
    preview->collect(kLookedPerSecond, [to = look, wanted](const Taken& one) {
      const std::lock_guard hold(to->mutex);
      const std::size_t eye = one.header.eye == Eye::right;
      if (to->images[eye].size() == wanted) return;
      if (to->images[eye].empty()) to->first[eye] = one.header.arrived_ns;
      to->newest[eye] = one.header.arrived_ns;
      to->images[eye].push_back(one.pixels);
    });
  }
  double look_left_s() const {
    return std::max(0.0, look_s - static_cast<double>(real_clock().now() - look_began) / 1e9);
  }

  /// Enough images, or none will come any more: a thread thinks about them. And takes up what it found.
  void go_on_looking() {
    if (look && !thinking.joinable()) {
      const std::size_t wanted = images_wanted();
      bool enough;
      {
        const std::lock_guard hold(look->mutex);
        enough = look->images[0].size() == wanted && look->images[1].size() == wanted;
      }
      if (!enough && look_left_s() > 0) return;
      preview->collect_no_more();
      auto out = std::make_shared<Looked>();
      const Tracker::Counts now = tracker->counts();
      for (std::size_t k = 0; k < 2; ++k) {
        out->lost_fine[k] = lost_percent(look_at_start, now, k, true);
        out->lost_coarse[k] = lost_percent(look_at_start, now, k, false);
      }
      thought = false;
      thinking = std::thread([this, from = look, out, with = setup] {
        if (parts.limits.at_thread_start) parts.limits.at_thread_start();
        for (std::size_t k = 0; k < 2; ++k) {
          const auto& images = from->images[k];
          const double s = static_cast<double>(from->newest[k] - from->first[k]) / 1e9;
          const double per_second = images.size() > 1 && s > 0 ? static_cast<double>(images.size() - 1) / s : kLookedPerSecond;
          try {
            out->eyes[k] = suggest(images, with.eyes[k].camera, std::clamp(per_second, 1.0, 10'000.0), with.eyes[k].find, with.eyes[k].judge);
          } catch (const std::exception& e) {
            out->eyes[k].why = e.what();
          }
        }
        coming = out;
        thought = true;
      });
      look.reset();
      return;
    }
    if (thinking.joinable() && thought) {
      thinking.join();
      if (std::exchange(in_vain, false)) {
        coming.reset();
        return;
      }
      newest_look = std::move(*coming);
      coming.reset();
      newest_look->id = ++looks;
      fresh_look = true;
      automatic_next = real_clock().now() + std::llround(parts.automatic_every_s * 1e9);
    }
  }
  bool looking() const { return look != nullptr || thinking.joinable(); }

  /// What every answer about a look begins with.
  Json stage() const {
    if (look) return {{"stage", "collecting"}, {"seconds_left", rounded(look_left_s(), 1)}};
    if (thinking.joinable() && !in_vain) return {{"stage", "thinking"}, {"seconds_left", 0}};
    if (newest_look) return {{"stage", "ready"}, {"seconds_left", 0}};
    return {{"stage", "none"}, {"seconds_left", 0}};
  }

  std::map<Place, Waiting> settings_of(const Looked& one, const std::string& who) const {
    std::map<Place, Waiting> out;
    for (std::size_t k = 0; k < 2; ++k) {
      for (const SuggestedSetting& setting : one.eyes[k].settings) out[{k, setting.name}] = {setting.is, who};
    }
    return out;
  }

  Json said_look(const Looked& one) const {
    Json out{{"id", one.id}, {"back", one.back}, {"why", one.why}};
    for (std::size_t k = 0; k < 2; ++k) {
      const Suggestion& eye = one.eyes[k];
      Json settings = Json::array();
      for (const SuggestedSetting& s : eye.settings) settings.push_back({{"setting", s.name}, {"was", list(s.was)}, {"is", list(s.is)}, {"why", s.why}});
      out[kEyes[k]] = {{"why", eye.why}, {"good_percent_now", rounded(eye.now.good_percent, 1)}, {"good_percent_then", rounded(eye.good_percent, 1)}, {"settings", settings}};
    }
    return out;
  }

  /// After a change: if twice as many samples are lost as before it, the settings from before are offered. Only offered.
  void watch_the_change() {
    if (!changed) return;
    const std::int64_t now = real_clock().now();
    if (!changed->counts) {
      if (tracker->settled()) changed->counts = tracker->counts(), changed->at_ns = now;  // it holds from here
      return;
    }
    if (now - changed->at_ns < std::llround(parts.window_s * 1e9)) return;
    const Changed was = std::move(*changed);
    changed.reset();
    const Tracker::Counts counts = tracker->counts();
    Looked offer;
    for (std::size_t k = 0; k < 2; ++k) {
      const double lost = std::max(lost_percent(*was.counts, counts, k, true), lost_percent(*was.counts, counts, k, false));
      if (!(lost >= 2 * was.lost[k] && lost >= was.lost[k] + kWorsePercent)) continue;
      offer.why += (offer.why.empty() ? "" : " ") + std::string("The ") + kEyes[k] + " eye loses " + short_(std::round(lost * 10) / 10) +
                   "% of its samples since the settings changed, and lost " + short_(std::round(was.lost[k] * 10) / 10) + "% before.";
    }
    if (offer.why.empty()) return;
    offer.back = true;
    for (std::size_t k = 0; k < 2; ++k) {
      for (const SettingFact& fact : kSettingFacts) {
        const std::string name(fact.name);
        const std::vector<double> before = value(was.setup.eyes[k].find, was.setup.eyes[k].judge, name),
                                  is = value(setup.eyes[k].find, setup.eyes[k].judge, name);
        if (before != is) offer.eyes[k].settings.push_back({name, is, before, "as it was before the last change"});
      }
      offer.eyes[k].why = offer.eyes[k].settings.empty() ? "nothing to change back" : "the settings from before the last change";
    }
    offer.id = ++looks;
    newest_look = std::move(offer);
    // A look that is under way was at eyes measured with the worse settings. It must not take the offer's place.
    if (look) preview->collect_no_more(), look.reset();
    in_vain = thinking.joinable();
    if (recording) recording->recorder->event({.event = "worse_since_change", .why = std::string_view(newest_look->why).substr(0, 400)});
  }

  // Now and then -----------------------------------------------------------------------------------------------------

  static std::uint32_t port_of(const std::string& address) { return static_cast<std::uint32_t>(std::stoul(address.substr(address.rfind(':') + 1))); }

  void tick() {
    if (parts.kept) {
      Kept::Signs& signs = parts.kept->signs();
      if (console) signs.port = port_of(console->address());
      if (preview) signs.pictures = port_of(preview->address());
      signs.alive_ns = real_clock().now();
    }
    const int gone = cameras_gone();
    if (snapshot()) {
      learn_the_usual_p1();
      learn_the_usual_look();
      tell_what_is_wrong();
    } else if (std::exchange(told_gone, gone) != gone) {
      tell_what_is_wrong();  // at once
    }
    try_to_go_on();
    go_on_closing();
    go_on_looking();
    watch_the_change();
    const bool person_asked = newest_look && newest_look->back;  // to decide whether to go back: nothing new until then
    if (automatic && preview && !looking() && !person_asked && real_clock().now() >= automatic_next) begin_look(parts.look_s);
  }

  // The commands -----------------------------------------------------------------------------------------------------

  using Answer = Json (Work::*)(Asked&);
  static const std::vector<std::pair<std::string_view, Answer>>& commands() {
    static const std::vector<std::pair<std::string_view, Answer>> all{
        {"facts", &Work::do_facts},     {"open", &Work::do_open},       {"close", &Work::do_close},         {"speed", &Work::do_speed},
        {"lamp", &Work::do_lamp},       {"video", &Work::do_video},     {"suggest", &Work::do_suggest},     {"accept", &Work::do_accept},
        {"set", &Work::do_set},         {"automatic", &Work::do_automatic}, {"apply", &Work::do_apply},     {"check", &Work::do_check},
        {"move", &Work::do_move},       {"state", &Work::do_state},     {"restart", &Work::do_restart},     {"warn", &Work::do_warn}};
    return all;
  }

  Json do_facts(Asked& asked) {
    asked.nothing_else();
    Json out{{"program", {{"name", "wl-xeyes"}, {"version", version()}}}};
    Json names = Json::array();
    for (const auto& [name, how] : commands()) names.push_back(name);
    out["commands"] = names;
    out["cameras"] = Json::object();
    for (std::size_t k = 0; k < 2; ++k) {
      const CameraFacts& c = setup.eyes[k].camera;
      out["cameras"][kEyes[k]] = {{"name", c.name}, {"width", c.width}, {"height", c.height}, {"um_per_px", c.um_per_px},
                                  {"rate_hz", c.rate_hz}, {"exposure_ms", c.exposure_ms}};
    }
    out["setup"] = setup.setup;
    out["speeds_hz"] = kSpeeds;
    out["lamp"] = {{"levels_w_m2", kLampLevels}, {"first_w_m2", kFirstLampLevel}, {"absent", lamp.absent()}};
    out["motors"] = {{"slides", {"focus left", "focus right", "sideways"}}, {"farthest_um", kFarthestMoveUm}, {"absent", motors.absent()}};
    const auto said_fact = [](const SettingFact& fact, const std::vector<double>& usual) {
      return Json{{"setting", fact.name}, {"label", fact.label}, {"means", fact.means}, {"unit", fact.unit}, {"low", fact.low}, {"high", fact.high},
                  {"step", fact.step}, {"whole", fact.whole}, {"numbers", usual.size()}, {"usual", list(usual)}};
    };
    Json settings = Json::array();
    for (const SettingFact& fact : kSettingFacts) settings.push_back(said_fact(fact, value({}, {}, std::string(fact.name))));
    out["settings"] = settings;
    out["warn"] = Json::array({said_fact(kLampDimBandFact, {Setup{}.lamp_dim_band})});
    out["marks"] = kMarkWords;
    const std::string at = preview ? preview->address() : "";
    out["pictures"] = {{"port", at.empty() ? Json(nullptr) : Json(port_of(at))}, {"per_second", parts.pictures_per_second}, {"topics", Preview::kTopics}};
    out["storage"] = {{"name", parts.storage_name.empty() ? Json(nullptr) : Json(parts.storage_name)}};
    if (!parts.back_ends.empty()) {
      out["back_ends"] = Json::array();
      for (const auto& [name, commit] : parts.back_ends) out["back_ends"].push_back({{"name", name}, {"commit", commit}});
    }
    return out;
  }

  /// What the cameras, the eye box and this PC say of themselves, for a recording that begins now.
  Hardware hardware_now() const {
    Hardware out;
    for (std::size_t k = 0; k < 2; ++k) {
      out.cameras[k] = tracker->report(k == 0 ? Eye::left : Eye::right);
      if (!parts.read_by[k].empty()) out.cameras[k].read += " (" + parts.read_by[k] + ")";
    }
    out.heat = [gate = heat_gate](Eye eye) { return gate->heat(eye); };
    out.box = parts.box;
    out.moved = moved;
    return out;
  }

  Json do_open(Asked& asked) {
    Places places;
    const std::string who = asked.who();
    const Json* const session = asked.maybe("session");
    if (!session) throw No("session is missing: the session's id, so that its files can be told from another's");
    places.session_id = Asked::text(*session, "session", 64);
    places.animal = asked.text("animal");
    places.session = asked.text("folder", 1000);
    if (const Json* const under = asked.maybe("under")) places.storage_path = Asked::text(*under, "under", 400);
    else places.storage_path = places.session_id;
    if (const Json* const viewing = asked.maybe("viewing")) {
      places.viewing = Asked::text(*viewing, "viewing", 10);
      if (places.viewing != "both" && places.viewing != "left" && places.viewing != "right") {
        throw No("viewing is \"both\", \"left\" or \"right\": the eyes that see the screen, not " + in_quotes(places.viewing));
      }
    }
    const Json* const video = asked.maybe("video");
    const Keep keep = video ? kept(*video) : Keep::condensed;  // real sessions record condensed video (PI, 2026-12-13)
    asked.nothing_else();
    const fs::path folder(places.session);
    if (!folder.is_absolute()) throw No("folder is the session's xeyes folder, from the disk's root on");
    // Looking for folders, and making them, would wait for a drive that stands still, and with it every later answer.
    if (drive && !recording && !drive->answers(1s)) throw No("the drive that video goes to does not answer");
    std::error_code error;
    if (!fs::is_directory(folder.parent_path(), error)) throw No("the session's own folder is not there: " + in_quotes(folder.parent_path().string()));
    if (parts.storage_root.empty()) throw No("this program was not told where video goes, and records nothing");
    places.storage_name = parts.storage_name, places.storage_root = parts.storage_root;
    const std::uint64_t from = open(places, keep);
    owed.reset();
    watch_anew();
    recording->recorder->event({.event = "opened_by", .who = who});
    return {{"recording", recording->places.number}, {"from", from}};
  }

  Json do_close(Asked& asked) {
    const std::string who = asked.who();
    const Json* const over = asked.maybe("over");
    if (over && !over->is_boolean()) throw No("over is not true or false");
    const bool session_over = over && over->get<bool>();
    asked.nothing_else();
    if (!recording && owed) {  // not recorded since the restart, and now it need not be
      // No recording takes wl-xcon's word now: the session's folder does, where the copy tool looks for it too.
      if (const std::string why = session_over ? write_session_over(owed->places.session, who, "xeyes-track, the session not recorded since a restart") : "";
          !why.empty()) {
        throw No("wl-xcon's word that the session is over could not be written, and the session is still open: " + why);
      }
      write_owed_warn(owed->places.session);
      owed.reset();
      return {{"recording", nullptr}, {"until", nullptr}};
    }
    tell_what_is_wrong();
    const std::uint64_t until = close();
    recording->recorder->event({.event = "closed_by", .who = who});  // refused, it is counted in could_not_write
    // wl-xcon's word that nothing more of this session will be recorded: what the copy tool waits for before it writes DONE. If the
    // recorder has no room for it, the session's folder takes it.
    if (session_over && !recording->recorder->event({.event = "session_over", .who = who})) {
      if (const std::string why = write_session_over(recording->places.session, who, "xeyes-track, its recorder had no room for it"); !why.empty()) {
        throw No("the session is closed, and wl-xcon's word that it is over could not be written, so it gets no DONE: " + why);
      }
    }
    return {{"recording", recording->places.number}, {"until", until}};
  }

  static Keep kept(const Json& given) {
    const std::string text = Asked::text(given, "video", 20);
    if (text != "full" && text != "condensed") throw No("video is \"full\" or \"condensed\", not " + in_quotes(text));
    return text == "full" ? Keep::full : Keep::condensed;
  }

  Json do_video(Asked& asked) {
    const std::string who = asked.who();
    const Keep keep = kept(asked.must("video"));
    asked.nothing_else();
    if (!recording || recording->stage != Recording::Stage::open) throw No("no session is open: say it when one is opened");
    const std::string now = recording->video();
    if (keep == Keep::full && now != "full") recording->recorder->keep_all(who);
    if (now == "stopped") throw No("no video is kept any more: the drive had no room for it");
    if (keep == Keep::full && now == "condensed") throw No("condensed video does not become full again: what was let go is gone");
    if (keep == Keep::condensed && now == "full") {
      if (!recording->recorder->condense(who)) throw No("the recorder had no room for it just now: ask again");
      recording->condensed = true;
    }
    return {{"video", recording->video()}};
  }

  Json do_speed(Asked& asked) {
    asked.who();
    const std::int64_t hz = asked.whole("rate_hz");
    asked.nothing_else();
    if (std::find(kSpeeds.begin(), kSpeeds.end(), hz) == kSpeeds.end()) throw No("a speed is 500 or 1000 images a second, not " + std::to_string(hz));
    if (recording) throw No("the speed is set between sessions, and a session is being recorded");
    if (owed) throw No("the speed is set between sessions, and " + not_recorded_yet());
    if (looking()) throw No("the eyes are being looked at for a suggestion: ask again in a few seconds");
    if (static_cast<double>(hz) == rate_hz()) return {{"rate_hz", hz}};
    Setup next = setup;
    for (Setup::OneEye& eye : next.eyes) {
      eye.camera.rate_hz = static_cast<double>(hz);
      if (eye.camera.exposure_ms >= 1000.0 / eye.camera.rate_hz) throw No("the exposure is longer than one image may take at that speed");
    }
    std::unique_ptr<Tracker> other;
    try {
      other = made(next);  // nothing is opened yet, so a camera that cannot do it says so while the old ones go on
    } catch (const std::exception& e) {
      throw No(e.what());
    }
    heat_gate->to(nullptr);
    tracker.reset();  // a real camera has one owner at a time
    if (parts.kept) parts.kept->signs().sent_ns = 0;  // and until its first sample, the next is not silent
    std::string why;
    try {
      tracker = std::move(other);
      tracker->start();
    } catch (const std::exception& e) {
      why = e.what();
      tracker = made(setup);
      tracker->start();
    }
    heat_gate->to(tracker.get());
    past.clear(), changed.reset(), wrong.clear(), dim_said = {}, p1_usual = {kNotFound, kNotFound}, watch_anew();
    snapshot();
    if (!why.empty()) throw No("the cameras did not start at that speed, and go on at the old one: " + why);
    setup = std::move(next);
    return {{"rate_hz", hz}};
  }

  Json do_lamp(Asked& asked) {
    asked.who();
    const std::int64_t level = asked.whole("level_w_m2");
    asked.nothing_else();
    // Welfare item 2: a session that is open and not recorded again since a restart is a session all the same.
    if (owed && !recording) throw No("the lamp's level is set between sessions, and " + not_recorded_yet());
    lamp_asked = true;  // killed between here and the answer, nobody knows its level
    keep();
    const std::string why = set_lamp(lamp, level, recording.has_value() || owed.has_value());
    lamp_asked = false;
    if (!why.empty()) throw No(why);
    if (!lamp_said.empty()) std::erase(not_taken_up, std::exchange(lamp_said, {}));  // a person has set a level: what a restart left is over
    past.clear(), changed.reset(), wrong.clear(), dim_said = {}, p1_usual = {kNotFound, kNotFound};  // as bright as it is now is what is usual from here on
    snapshot();
    return {{"level_w_m2", *lamp.level()}};
  }

  Json do_move(Asked& asked) {
    const std::string who = asked.who();
    const std::string slide = asked.text("slide", 20);
    const std::int64_t um = asked.whole("um");
    const Json* const there = asked.maybe("person_at_rig");
    if (there && !there->is_boolean()) throw No("person_at_rig is not true or false");
    asked.nothing_else();
    const std::map<std::string, Slide> slides{{"focus left", Slide::focus_left}, {"focus right", Slide::focus_right}, {"sideways", Slide::sideways}};
    if (!slides.contains(slide)) throw No("no slide is called " + in_quotes(slide));
    const auto far = static_cast<std::int32_t>(std::clamp<std::int64_t>(um, -kFarthestMoveUm - 1, kFarthestMoveUm + 1));
    // Welfare item 4: as while a session is recorded, nothing moves while one is open and not recorded again since a restart.
    if (owed && !recording) throw No("nothing moves while a session is open: " + not_recorded_yet());
    if (const std::string why = ask_to_move(motors, {slides.at(slide), far}, recording.has_value() || owed.has_value(), there && there->get<bool>());
        !why.empty()) {
      throw No(why);
    }
    watch_anew();
    moved.push_back({slide, um, who, lab_time(clock)(clock.now()).ns});  // for the next recording's first lines
    return {{"slide", slide}, {"um", um}};
  }

  Json do_suggest(Asked& asked) {
    const auto [again, seconds] = how_to_look(asked);
    asked.nothing_else();
    need_pictures();
    if (!looking() && (!newest_look || again)) begin_look(seconds);
    Json out = stage();
    if (out["stage"] == "ready") out["suggestion"] = said_look(*newest_look);
    return out;
  }
  std::pair<bool, double> how_to_look(Asked& asked) const {
    const bool again = asked.maybe("again") && asked.yes("again");
    const Json* const given = asked.maybe("seconds");
    const double seconds = given ? Asked::number(*given, "seconds") : parts.look_s;
    if (!(seconds >= 1 && seconds <= 10)) throw No("seconds is 1 to 10, of images to look at, not " + short_(seconds));
    return {again, seconds};
  }
  void need_pictures() const {
    if (!preview) throw No("this program gives no pictures, and so has none to look at");
  }

  /// Whether a session of so many hours fits, before it is opened.
  Json check_storage(Asked& asked) {
    const double planned = Asked::number(asked.must("hours"), "hours");
    asked.nothing_else();
    if (!(planned > 0 && planned <= kLongestSessionH)) throw No("hours is how long the session is planned for, above 0 to " + short_(kLongestSessionH) + ", not " + short_(planned));
    if (!drive) throw No("this program was not told where video goes, and records nothing");
    const Storage there = storage();
    if (!there.trouble.empty()) throw No(there.trouble);
    if (!there.space) return {{"stage", "collecting"}, {"seconds_left", rounded(setup.space.look_s, 1)}};
    const double full = there.space->hours_left(Keep::full), condensed = there.space->hours_left(Keep::condensed);
    Json warnings = Json::array();
    const std::string plan = ", and " + short_(planned) + " h are planned";
    // Sessions keep condensed video: whether full fits for so long is in `fits`, and is no warning (full is for short bursts).
    if (condensed < planned && full < planned) {
      warnings.push_back("video fits for only " + hours(std::max(full, condensed)) + " even if condensed" + plan + that_wait(there) + ". When video stops, measurements go on");
    }
    return {{"stage", "ready"}, {"seconds_left", 0}, {"hours", planned}, {"fits", {{"full", full >= planned}, {"condensed", condensed >= planned}}},
            {"hours_left", hours_left(*there.space)}, {"waiting_for_nas", there.waiting ? Json(*there.waiting) : Json(nullptr)}, {"warnings", warnings}};
  }

  Json do_check(Asked& asked) {
    const std::string what = asked.text("what", 20);
    if (what == "storage") return check_storage(asked);
    const auto [again, seconds] = how_to_look(asked);
    asked.nothing_else();
    if (what == "model eye") throw No("no motor turns a model eye yet");
    if (what != "animal") throw No("a check is of the \"animal\", of the \"model eye\" or of the \"storage\", not " + in_quotes(what));
    need_pictures();
    if (!looking() && (!newest_look || newest_look->back || again)) begin_look(seconds);
    Json out = stage();
    if (out["stage"] != "ready") return out;
    for (std::size_t k = 0; k < 2; ++k) {
      const EyeNumbers& n = newest_look->eyes[k].now;
      out[kEyes[k]] = {{"images", n.images}, {"open", n.open},
                       {"noise_dn", rounded(n.noise_dn, 2)}, {"p1_dn", rounded(n.p1_dn, 1)}, {"p4_dn", rounded(n.p4_dn, 1)},
                       {"p4_snr", rounded(n.p4_snr, 1)}, {"p4_width_um", rounded(n.p4_width_um, 1)}, {"pupil_mm", rounded(n.pupil_mm, 2)},
                       {"precise_lost_percent", rounded(newest_look->lost_fine[k], 2)}, {"coarse_lost_percent", rounded(newest_look->lost_coarse[k], 2)}};
    }
    return out;
  }

  Json do_set(Asked& asked) {
    const std::string who = asked.who();
    const std::string eye = asked.text("eye", 10);
    const Json& settings = asked.must("settings");
    asked.nothing_else();
    if (eye != "left" && eye != "right" && eye != "both") throw No("eye is \"left\", \"right\" or \"both\", not " + in_quotes(eye));
    if (!settings.is_object() || settings.empty()) throw No("settings is a map of names and numbers, with one at least");
    std::map<Place, Waiting> more;
    for (const auto& [name, given] : settings.items()) {
      const std::vector<double> is = allowed(name, given);
      for (std::size_t k = 0; k < 2; ++k) {
        if (eye == "both" || eye == kEyes[k]) more[{k, name}] = {is, who};
      }
    }
    put_aside(more);
    return {{"waiting", said_waiting()}};
  }

  Json do_accept(Asked& asked) {
    const std::string who = asked.who();
    const std::int64_t id = asked.whole("suggestion");
    asked.nothing_else();
    if (!newest_look) throw No("nothing has been suggested yet");
    if (id != static_cast<std::int64_t>(newest_look->id)) {
      throw No("suggestion " + std::to_string(id) + " is not the newest, which is " + std::to_string(newest_look->id) + ": look at that one first");
    }
    const auto all = settings_of(*newest_look, who);
    if (all.empty()) throw No("that suggestion changes nothing");
    put_aside(all);
    fresh_look = false;
    if (newest_look->back) newest_look.reset();
    return {{"waiting", said_waiting()}};
  }

  Json do_automatic(Asked& asked) {
    const std::string who = asked.who();
    const bool on = asked.yes("on");
    asked.nothing_else();
    if (on) need_pictures();
    if (on != automatic && recording) {
      if (!recording->recorder->event({.event = "automatic", .value = on ? 1.0 : 0.0, .who = who})) throw No("the recorder had no room for it just now: ask again");
    }
    if (on && !automatic) automatic_next = real_clock().now(), fresh_look = false;
    automatic = on;
    return {{"on", automatic}};
  }

  /// How the warnings hold: today the lamp's (welfare item 2, the warning only; XY-072). At once, in a session too: it changes no sample
  /// and nothing of the lamp, only when `lamp_dim` begins and ends from the next look or `state` on.
  Json do_warn(Asked& asked) {
    const std::string who = asked.who();
    const double band = Asked::number(asked.must("lamp_dim_band"), "lamp_dim_band");
    asked.nothing_else();
    const SettingFact& fact = kLampDimBandFact;
    if (!(band >= fact.low && band <= fact.high)) {
      throw No("lamp_dim_band (" + std::string(fact.label) + ") is " + short_(fact.low) + " to " + short_(fact.high) + ", not " + short_(band));
    }
    if (const std::string why = lamp_dim_band_refused(band, setup.lamp_dim_part); !why.empty()) throw No(why);
    if (band != setup.lamp_dim_band && recording && recording->stage == Recording::Stage::open) {
      if (!recording->recorder->event({.event = "lamp_dim_band", .value = band, .who = who})) throw No("the recorder had no room for it just now: ask again");
    } else if (band != setup.lamp_dim_band && owed && !recording) {  // in the session's next recording, or beside its recordings (`went_on`, `do_close`)
      // Only the last is kept, with how many it stands for: a slider's every step is not a line kept, nor a file written (XY-064, XY-069).
      const std::int64_t now = lab_time(clock)(clock.now()).ns;
      const bool before = owed_warn.is_object();
      owed_warn = {{"value", band}, {"who", who}, {"asks", (before ? owed_warn["asks"].get<std::uint64_t>() : 0) + 1},
                   {"first_lab_ns", before ? owed_warn["first_lab_ns"] : Json(now)}, {"last_lab_ns", now}};
    }
    setup.lamp_dim_band = band;
    return said_warn();
  }
  Json said_warn() const { return {{"lamp_dim_band", setup.lamp_dim_band}}; }
  /// The last `warn` of a session not recorded since a restart, if no recording took it: beside its recordings, where `session_over.json` goes.
  /// Not written is said, and refuses nothing.
  void write_owed_warn(const std::string& folder) {
    if (!owed_warn.is_object()) return;
    const Json change = std::exchange(owed_warn, nullptr);
    if (const std::string why = write_unrecorded_warn(folder, change.dump()); !why.empty()) note("a change of the lamp warning's band was not recorded: " + why);
  }

  Json do_apply(Asked& asked) {
    const Json* const pulse = asked.maybe("pulse");
    const auto newest = tracker->counts().now.pulse;
    std::optional<std::uint64_t> after;
    if (pulse) {
      if (!pulse->is_number_unsigned() && !(pulse->is_number_integer() && pulse->get<std::int64_t>() >= 0)) throw No("pulse is not a pulse count");
      after = pulse->get<std::uint64_t>();
      const auto ahead = static_cast<std::uint64_t>(std::llround(kAheadS * rate_hz()));
      if (*after > newest && *after - newest > ahead) {
        throw No("pulse " + std::to_string(*after) + " is more than " + short_(kAheadS) + " s away: the newest is " + std::to_string(newest));
      }
    }
    asked.nothing_else();

    std::map<Place, Waiting> all;
    // The offer to go back is not taken up by itself: something is wrong, and a person should look.
    const bool take_up = automatic && fresh_look && newest_look && !newest_look->back;
    if (take_up) {
      all = settings_of(*newest_look, "automatic");
      std::erase_if(all, [&](const auto& one) {
        const Setup::OneEye& eye = setup.eyes[one.first.first];
        return value(eye.find, eye.judge, one.first.second) == one.second.is;
      });
    }
    for (const auto& [place, one] : waiting) all[place] = one;  // a person's word goes first
    if (all.empty()) {
      if (take_up) fresh_look = false;
      return {{"changed", Json::array()}, {"number", setup.number}, {"from", nullptr}};
    }
    Setup next = with(all);
    next.number = setup.number == std::numeric_limits<std::uint32_t>::max() ? 1 : setup.number + 1;
    const Tracker::Counts before = tracker->counts();
    const auto from = tracker->change({{next.eyes[0].find, next.eyes[1].find}, {next.eyes[0].judge, next.eyes[1].judge}, next.number}, after);
    if (!from) throw No("the change before this one still waits for its pulse: ask again");

    Json said = Json::array();
    for (const auto& [place, one] : all) {
      said.push_back(change_of(place, one));
      if (recording && recording->stage == Recording::Stage::open) {
        const Json& line = said.back();
        recording->recorder->setting(place.second, place.first == 0 ? Eye::left : Eye::right, line["was"].dump(), line["is"].dump(), one.who, *from, next.number);
      }
    }
    changed = Changed{setup, 0, std::nullopt, {}};
    for (std::size_t k = 0; k < 2; ++k) {
      const double lost = std::max(lost_percent(past.front().counts, before, k, true), lost_percent(past.front().counts, before, k, false));
      changed->lost[k] = std::isfinite(lost) ? lost : 0;
    }
    setup = std::move(next);
    waiting.clear();
    if (take_up) fresh_look = false;
    last_changes = said;
    return {{"changed", said}, {"number", setup.number}, {"from", *from}};
  }

  Json do_restart(Asked& asked) {
    asked.who();
    asked.nothing_else();
    throw No("this program was started by itself, and nothing is there to start it again: xgaze-run does that");
  }

  Json do_state(Asked& asked) {
    asked.nothing_else();
    const Tracker::Counts now = tracker->counts();
    const Tracker::Counts& then = past.front().counts;
    Json warnings = Json::array();
    const bool trusted = (now.now.flags & live::kClockTrusted) != 0;
    const Kept::Start start = parts.kept ? parts.kept->start() : Kept::Start{};
    came_back = came_back || now.now.sent_pc_ns != 0;
    Json out{{"running", start.restarts > 0 && !came_back ? "restarting" : "running"},
             {"reason", start.why},
             {"restarts", start.restarts},
             {"run", now.now.run},
             {"rate_hz", rate_hz()},
             {"newest_pulse", now.now.pulse},
             {"newest_age_ms", now.now.sent_pc_ns == 0 ? Json(nullptr) : rounded(static_cast<double>(clock.now() - now.now.sent_pc_ns) / 1e6, 3)}};
    out["clock"] = {{"trusted", trusted},
                    {"error_us", now.now.error_ns == live::kErrorUnknown ? Json(nullptr) : Json(static_cast<double>(now.now.error_ns) / 1000)},
                    {"arrival_time", (now.now.flags & live::kArrivalTime) != 0},
                    {"cameras_apart", now.apart}};
    if (now.now.sent_pc_ns == 0) warnings.push_back("no sample has come yet");
    if (!trusted && now.now.sent_pc_ns != 0) {
      warnings.push_back(!parts.rig ? "the rig's clock is not asked for: every sample carries this PC's time of arrival"
                         : parts.rig->counts().answered == 0 ? "the rig's clock does not answer: times are not to be trusted"
                                                             : "the rig's clock is not trusted yet, or not any more");
    }
    const std::vector<Wrong> shown = all_wrong(then, now);
    for (const Wrong& one : shown) warnings.push_back(one.words);
    judged(shown);
    tell(shown);  // shown, so recorded: also what comes and goes between two looks
    for (const std::string& one : not_taken_up) warnings.push_back(one);
    const Tracker::Counts& since = recording ? recording->at_start : zero;
    out["eyes"] = Json::object();
    for (std::size_t k = 0; k < 2; ++k) {
      const Tracker::EyeCounts& c = now.eyes[k];
      const double fine = lost_percent(then, now, k, true), coarse = lost_percent(then, now, k, false), dropped = dropped_percent(then, now, k);
      Json by = Json::object();
      for (const bool is_fine : {true, false}) {
        Json& reasons = by[is_fine ? "precise" : "coarse"] = Json::object();
        for (std::size_t mark = 1; mark < kMarks; ++mark) {
          reasons[kMarkWords[mark]] = is_fine ? c.fine[mark] - since.eyes[k].fine[mark] : c.coarse[mark] - since.eyes[k].coarse[mark];
        }
      }
      const auto over = tracker->over(k == 0 ? Eye::left : Eye::right);
      out["eyes"][kEyes[k]] = {
          {"camera", over ? Json(*over) : Json("running")},
          {"images", c.images},
          {"signal", !std::isfinite(fine) ? "none" : fine < 50 ? "precise" : coarse < 50 ? "coarse" : "none"},
          {"precise_lost_percent", rounded(fine, 2)},
          {"coarse_lost_percent", rounded(coarse, 2)},
          {"dropped_percent", rounded(dropped, 2)},
          {"p1_percent", rounded(100 * p1_part(then, now, k), 1)},
          {"lost", by},
          {"images_late", c.late - since.eyes[k].late},
          {"images_incomplete", c.incomplete - since.eyes[k].incomplete}};
    }
    out["pulses_without_sample"] = now.without_sample - since.without_sample;
    out["settings"] = said_settings();
    out["waiting"] = said_waiting();
    out["last_changes"] = last_changes;
    out["automatic"] = automatic;
    out["look"] = stage();
    out["look"]["suggestion"] = newest_look ? Json(newest_look->id) : Json(nullptr);
    out["look"]["back"] = newest_look && newest_look->back;
    if (newest_look && newest_look->back) warnings.push_back(newest_look->why + " The settings from before are offered.");
    if (recording) {
      out["recording"] = said(*recording);
      out["recording"]["closing"] = recording->stage != Recording::Stage::open;
      const std::string trouble = recording->recorder->trouble();
      if (!trouble.empty()) warnings.push_back("cannot write: " + trouble);
      if (const auto lost = out["recording"]["could_not_write"].get<std::uint64_t>(); lost > 0) warnings.push_back(std::to_string(lost) + " things could not be written; the files say which");
    } else {
      out["recording"] = nullptr;
      if (owed) warnings.push_back("session " + owed->places.session_id + " IS NOT RECORDED since the restart: " + owed->why + ". It is tried again");
    }
    if (trouble_kept) warnings.push_back("what a restart goes on with could not be kept: too long");
    out["last_recording"] = last;
    const Storage there = storage();
    out["storage"] = {{"free_gb", there.space ? rounded(there.space->storage_bytes / 1e9, 1) : Json(nullptr)},
                      {"hours_left", there.space ? hours_left(*there.space) : Json(nullptr)},
                      {"step", there.space ? Json(kSteps[static_cast<std::size_t>(there.space->state)]) : Json(nullptr)},
                      {"waiting_for_nas", there.waiting ? Json(*there.waiting) : Json(nullptr)}};
    warn_of(there, warnings);
    out["lamp_w_m2"] = lamp.level() ? Json(*lamp.level()) : Json(nullptr);
    out["warn"] = said_warn();
    out["warnings"] = warnings;
    return out;
  }

  // Requests and answers -----------------------------------------------------------------------------------------------

  Json reply(std::span<const std::uint8_t> bytes) {
    Json out = answer_to_nobody();
    try {
      const Json asked = request_in(bytes, out);
      const std::string& name = asked["do"].get_ref<const std::string&>();
      const auto found = std::find_if(commands().begin(), commands().end(), [&](const auto& one) { return one.first == name; });
      if (found == commands().end()) throw No("no command is called " + in_quotes(name));
      Asked values(asked);
      Json more = (this->*found->second)(values);
      out["ok"] = true;
      out.update(more);
    } catch (const No& no) {
      out["why"] = no.what();
    } catch (const RecordError& e) {
      out["why"] = e.what();
    } catch (const std::exception& e) {
      out["why"] = std::string("this program could not do it: ") + e.what();
    }
    keep();  // whatever it changed
    return out;
  }

  Parts parts;
  Setup setup;  // as it is now, or will be from the pulse the last change waits for
  NoLamp no_lamp;
  NoMotors no_motors;
  Lamp& lamp;
  Motors& motors;
  Clock& clock;

  std::unique_ptr<StorageWatch> drive;
  std::unique_ptr<Preview> preview;  // before the tracker, whose threads call it
  zmq::context_t context{1};
  std::optional<ConsoleSocket> console;

  std::optional<Recording> recording;  // before the tracker, whose threads write to it
  std::unique_ptr<Tracker> tracker;
  /// Whom a recorder's thread asks how warm the cameras are: the tracker of the moment, or nobody while there is none.
  struct HeatGate {
    std::mutex mutex;  // between the console's thread and a recorder's, never the path's
    const Tracker* tracker = nullptr;
    void to(const Tracker* now) {
      const std::lock_guard hold(mutex);
      tracker = now;
    }
    std::optional<CameraHeat> heat(Eye eye) {
      const std::lock_guard hold(mutex);
      return tracker ? tracker->heat(eye) : std::nullopt;
    }
  };
  const std::shared_ptr<HeatGate> heat_gate = std::make_shared<HeatGate>();
  std::vector<Hardware::Moved> moved;  // since the last recording began
  Json last = nullptr;
  std::uint64_t begun = 0;
  bool whole = true;  // every recording so far ended in order

  std::deque<Then> past;
  const Tracker::Counts zero{};
  std::vector<Wrong> wrong, told;  // by the last look; and what the recording has been told
  std::uint64_t told_in = 0;       // which recording
  std::int64_t heard_ns = 0;       // when the console's thread was last at its socket, by the real clock; 0: never yet
  std::uint64_t heard_pulse = 0;   // the newest pulse then
  int told_gone = 0;               // which cameras were
  std::array<double, 2> p1_usual{kNotFound, kNotFound};
  std::array<Watched, 2> watched_usual;  // of the first seconds since `watched_from_ns`
  std::int64_t watched_from_ns = 0;
  std::array<bool, 2> dim_said{};  // each eye's `lamp_dim`, as last judged: it holds within its band (XY-072)
  Json owed_warn;  // the last `warn` while the session is not recorded since a restart, until a recording takes it: one, however many asks

  // After a restart.
  struct Owed {
    Places places;
    Keep keep;
    std::string why;
    std::int64_t next_ns;
  };
  Json before;                  // what the one before kept
  std::optional<Owed> owed;     // the session that was open, until it is recorded again
  std::vector<std::string> not_taken_up;
  std::string lamp_said;  // why the lamp is not at the level it had, of `not_taken_up`: until a person sets one
  bool came_back = false, trouble_kept = false;
  bool lamp_asked = false;

  std::map<Place, Waiting> waiting;
  Json last_changes = Json::array();
  struct Changed {
    Setup setup;  // before it
    std::int64_t at_ns;
    std::optional<Tracker::Counts> counts;  // as it took hold
    std::array<double, 2> lost;
  };
  std::optional<Changed> changed;

  std::shared_ptr<Look> look;  // while images are collected
  double look_s = 0;
  std::int64_t look_began = 0;
  Tracker::Counts look_at_start;
  std::shared_ptr<Looked> coming;
  std::atomic<bool> thought{false};
  std::thread thinking;
  bool in_vain = false;  // what it thinks about is not wanted any more
  std::optional<Looked> newest_look;
  std::uint64_t looks = 0;
  bool fresh_look = false;  // made since the last one that was taken up
  bool automatic = false;
  std::int64_t automatic_next = 0;

  std::mutex rig_mutex;
  Recorder* rig_recorder = nullptr;
};

Control::Control(Parts parts) : work_(std::make_unique<Work>(std::move(parts))) {}
Control::~Control() = default;

void Control::serve(std::chrono::milliseconds longest) {
  Work& w = *work_;
  const std::int64_t until = real_clock().now() + std::chrono::nanoseconds(longest).count();
  while (true) {
    w.tick();
    w.heard();  // what came between this and the last turn, it was not there to answer
    const std::int64_t left = until - real_clock().now();
    if (left <= 0) return;
    const auto wait = std::min<std::chrono::milliseconds>(20ms, std::chrono::milliseconds(left / 1'000'000 + 1));
    if (!w.console) {
      std::this_thread::sleep_for(wait);
      continue;
    }
    try {
      zmq::pollitem_t in{w.console->socket(), 0, ZMQ_POLLIN, 0};
      if (zmq::poll(&in, 1, wait) == 0) continue;
      ConsoleSocket::Request request;
      if (w.console->take(request)) w.console->answer(request.who, answer(request.bytes));
    } catch (const zmq::error_t& e) {
      if (e.num() != EINTR && e.num() != EAGAIN) std::this_thread::sleep_for(wait);  // never a loop that eats a core
      else if (e.num() == EINTR) return;  // a signal: the caller may want to end
    }
  }
}

std::vector<std::uint8_t> Control::answer(std::span<const std::uint8_t> request) noexcept {
  try {
    return packed(work_->reply(request));
  } catch (...) {
    return packed(answer_to_nobody());
  }
}

Tracker& Control::tracker() noexcept { return *work_->tracker; }
const Recorder* Control::recorder() const noexcept { return work_->recording ? work_->recording->recorder.get() : nullptr; }
std::uint64_t Control::recordings() const noexcept { return work_->begun; }
void Control::exchange(const TimeExchange& exchange) noexcept {
  const std::lock_guard hold(work_->rig_mutex);
  if (work_->rig_recorder) work_->rig_recorder->exchange(exchange);
}

bool Control::end() {
  Work& w = *work_;
  w.tracker->stop();
  while (!w.tracker->wait(1s)) {
  }
  if (!w.recording) return w.whole;
  w.rig_to(nullptr);
  w.recording->recorder->close();
  while (!w.recording->recorder->wait(1s)) {
  }
  return w.recording->recorder->closed() && w.whole;
}

std::string Control::address() const { return work_->console ? work_->console->address() : ""; }

}  // namespace xgaze
