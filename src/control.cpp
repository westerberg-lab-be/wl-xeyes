#include "xeyes/control.hpp"

#include <nlohmann/json.hpp>
#include <zmq.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <filesystem>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>

#include "control_shape.hpp"
#include "setting_facts.hpp"
#include "setting_names.hpp"
#include "storage_watch.hpp"
#include "xeyes/preview.hpp"
#include "xeyes/suggest.hpp"
#include "xeyes/version.hpp"

namespace xeyes {
namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using Json = nlohmann::ordered_json;

constexpr std::array kEyes{"left", "right"};
constexpr std::array kMarkWords{"good", "blink", "P1 lost", "P4 lost", "pupil lost", "late", "not believable", "no image"};
constexpr std::array<int, 2> kSpeeds{500, 1000};  // the design's
constexpr double kLookedPerSecond = 25;           // images of each eye, while somebody collects
constexpr double kAheadS = 10;                    // the farthest a change may wait for its pulse
constexpr double kDroppedPercent = 1;             // the design's warning (§7)
constexpr std::size_t kMostParts = 8;             // of one message: who asks, and the request
constexpr std::array kSteps{"enough", "low", "condensed", "no video", "no patches"};  // `SpaceState`
constexpr double kLongestSessionH = 24;
constexpr double kWorsePercent = 1;               // lost samples that doubled, but stay under this, are chance

/// A "no", and why, in plain words.
struct No : std::runtime_error {
  using std::runtime_error::runtime_error;
};

std::string short_(double value) {
  std::array<char, 32> text;
  std::snprintf(text.data(), text.size(), "%.6g", value);
  return text.data();
}

/// Somebody else's words, safe to say again: cut short, and nothing in it but plain letters.
std::string in_quotes(std::string_view text) {
  std::string out = "\"";
  for (const char c : text.substr(0, 40)) out += c >= ' ' && c <= '~' && c != '"' ? c : '?';
  return out + (text.size() > 40 ? "...\"" : "\"");
}

bool valid_utf8(const std::string& text) {
  try {
    (void)Json(text).dump();
    return true;
  } catch (const Json::exception&) {
    return false;
  }
}

/// A request's values, asked for by name. What nobody asked for is a mistake, and is named.
class Asked {
 public:
  explicit Asked(const Json& all) : all_(all) {}

  const Json* maybe(const char* name) {
    known_.insert(name);
    const auto at = all_.find(name);
    return at == all_.end() || at->is_null() ? nullptr : &*at;
  }
  const Json& must(const char* name) {
    const Json* const value = maybe(name);
    if (!value) throw No(std::string(name) + " is missing");
    return *value;
  }
  static std::string text(const Json& value, const std::string& name, std::size_t longest) {
    if (!value.is_string()) throw No(name + " is not text");
    const std::string& is = value.get_ref<const std::string&>();
    if (is.empty()) throw No(name + " is empty");
    if (is.size() > longest) throw No(name + " is longer than " + std::to_string(longest) + " bytes");
    if (!valid_utf8(is) || std::any_of(is.begin(), is.end(), [](char c) { return static_cast<unsigned char>(c) < ' ' || c == 127; })) {
      throw No(name + " holds what is not text");
    }
    return is;
  }
  std::string text(const char* name, std::size_t longest = 64) { return text(must(name), name, longest); }
  /// Whoever did it, for the files. A console that asks by itself says so.
  std::string who() {
    const std::string is = text("who");
    if (is == "automatic") throw No("who is a person, or the program that asks; \"automatic\" is this program's own word");
    return is;
  }
  bool yes(const char* name) {
    const Json& value = must(name);
    if (!value.is_boolean()) throw No(std::string(name) + " is not true or false");
    return value.get<bool>();
  }
  /// A whole number, sent as one: 40.0 is not.
  std::int64_t whole(const char* name) {
    const Json& value = must(name);
    if (!value.is_number_integer()) throw No(std::string(name) + " is not a whole number");
    if (value.is_number_unsigned() && value.get<std::uint64_t>() > std::uint64_t{std::numeric_limits<std::int64_t>::max()}) {
      throw No(std::string(name) + " is too large");
    }
    return value.get<std::int64_t>();
  }
  static double number(const Json& value, const std::string& name) {
    if (!value.is_number()) throw No(name + " is not a number");
    const double is = value.get<double>();
    if (!std::isfinite(is)) throw No(name + " is not a finite number");
    return is;
  }
  /// After everything was asked for, and before anything is done.
  void nothing_else() const {
    for (const auto& [name, value] : all_.items()) {
      if (!known_.contains(name)) throw No("unknown: " + in_quotes(name));
    }
  }

 private:
  const Json& all_;
  std::set<std::string, std::less<>> known_{"v", "id", "do"};
};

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
    if (!parts.address.empty()) {
      Preview::Options pictures;
      pictures.address = parts.pictures, pictures.per_second = parts.pictures_per_second;
      pictures.at_thread_start = parts.limits.at_thread_start;
      pictures.clock = &clock;
      preview = std::make_unique<Preview>(setup.eyes[0].camera, pictures);
    }
    if (!parts.address.empty()) {
      try {
        socket.emplace(context, zmq::socket_type::router);
        socket->set(zmq::sockopt::maxmsgsize, std::int64_t{1} << 20);  // what is longer than a request may be is told so; this ends the connection
        socket->set(zmq::sockopt::rcvhwm, 100);
        socket->set(zmq::sockopt::sndhwm, 2000);
        socket->set(zmq::sockopt::linger, 0);
        socket->set(zmq::sockopt::sndtimeo, 0);
        socket->bind(parts.address);
        bound = socket->get(zmq::sockopt::last_endpoint);
      } catch (const zmq::error_t& e) {
        throw std::invalid_argument(parts.address + ": " + e.what());
      }
    }
    if (!parts.storage_root.empty()) {
      drive = std::make_unique<StorageWatch>(
          StorageWatch::Options{parts.storage_root, setup.space.look_s, parts.limits.free_bytes, parts.limits.at_thread_start});
    }
    if (parts.record) {
      Recording made = begin(*parts.record, parts.keep);
      rig_to(made.recorder.get());
      recording = std::move(made);
    }
    tracker = made(setup);
    tracker->start();
    snapshot();
  }
  ~Work() {
    if (thinking.joinable()) thinking.join();
    if (preview) preview->collect_no_more();
  }

  // The tracker -------------------------------------------------------------------------------------------------

  std::unique_ptr<Tracker> made(const Setup& with) {
    Tracker::Options options = parts.options;
    options.recorder = recording ? recording->recorder.get() : nullptr;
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
  void snapshot() {
    const std::int64_t now = real_clock().now();
    if (!past.empty() && now - past.back().at_ns < 1'000'000'000) return;
    past.push_back({now, tracker->counts()});
    // The oldest kept is the window's start; before a change, longer, to compare with.
    while (past.size() > 2 && now - past[1].at_ns >= std::llround(parts.window_s * 1e9)) past.pop_front();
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
      made.recorder = std::make_unique<Recorder>(made.places, setup, keep, parts.limits, clock);
    } catch (...) {
      if (drive) drive->recording_to("");
      throw;
    }
    ++begun;
    made.condensed = keep == Keep::condensed;
    if (lamp.level()) made.recorder->event({.event = "lamp_level", .value = static_cast<double>(*lamp.level())});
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
    } else if (seen.free_bytes) {  // for a session opened now, full
      const auto free = static_cast<double>(*seen.free_bytes);
      out.space = Space{.needs = needs_of(setup, parts.limits), .limits = setup.space, .storage_bytes = free, .session_bytes = free};
      out.space->state = out.space->calls_for(Keep::full);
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
    const bool only_condensed = recording && std::string_view(recording->video()) == "condensed";
    if (recording && std::string_view(recording->video()) == "stopped") return;
    if (of.space->calls_for(only_condensed ? Keep::condensed : Keep::full) == SpaceState::enough) return;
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

  void tick() {
    snapshot();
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
        {"move", &Work::do_move},       {"state", &Work::do_state}};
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
    out["lamp"] = {{"levels_w_m2", kLampLevels}, {"absent", lamp.absent()}};
    out["motors"] = {{"slides", {"focus left", "focus right", "sideways"}}, {"farthest_um", kFarthestMoveUm}, {"absent", motors.absent()}};
    Json settings = Json::array();
    for (const SettingFact& fact : kSettingFacts) {
      settings.push_back({{"setting", fact.name}, {"label", fact.label}, {"means", fact.means}, {"unit", fact.unit}, {"low", fact.low},
                          {"high", fact.high}, {"step", fact.step}, {"whole", fact.whole}, {"numbers", value({}, {}, std::string(fact.name)).size()},
                          {"usual", list(value({}, {}, std::string(fact.name)))}});
    }
    out["settings"] = settings;
    out["marks"] = kMarkWords;
    const std::string at = preview ? preview->address() : "";
    out["pictures"] = {{"port", at.empty() ? Json(nullptr) : Json(std::stoi(at.substr(at.rfind(':') + 1)))}, {"per_second", parts.pictures_per_second}, {"topics", Preview::kTopics}};
    out["storage"] = {{"name", parts.storage_name.empty() ? Json(nullptr) : Json(parts.storage_name)}};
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
    const Json* const video = asked.maybe("video");
    const Keep keep = video ? kept(*video) : Keep::full;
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
    recording->recorder->event({.event = "opened_by", .who = who});
    return {{"recording", recording->places.number}, {"from", from}};
  }

  Json do_close(Asked& asked) {
    const std::string who = asked.who();
    asked.nothing_else();
    const std::uint64_t until = close();
    recording->recorder->event({.event = "closed_by", .who = who});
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
    tracker.reset();  // a real camera has one owner at a time
    std::string why;
    try {
      tracker = std::move(other);
      tracker->start();
    } catch (const std::exception& e) {
      why = e.what();
      tracker = made(setup);
      tracker->start();
    }
    past.clear(), changed.reset();
    snapshot();
    if (!why.empty()) throw No("the cameras did not start at that speed, and go on at the old one: " + why);
    setup = std::move(next);
    return {{"rate_hz", hz}};
  }

  Json do_lamp(Asked& asked) {
    asked.who();
    const std::int64_t level = asked.whole("level_w_m2");
    asked.nothing_else();
    if (const std::string why = set_lamp(lamp, level, recording.has_value()); !why.empty()) throw No(why);
    return {{"level_w_m2", *lamp.level()}};
  }

  Json do_move(Asked& asked) {
    asked.who();
    const std::string slide = asked.text("slide", 20);
    const std::int64_t um = asked.whole("um");
    const Json* const there = asked.maybe("person_at_rig");
    if (there && !there->is_boolean()) throw No("person_at_rig is not true or false");
    asked.nothing_else();
    const std::map<std::string, Slide> slides{{"focus left", Slide::focus_left}, {"focus right", Slide::focus_right}, {"sideways", Slide::sideways}};
    if (!slides.contains(slide)) throw No("no slide is called " + in_quotes(slide));
    const auto far = static_cast<std::int32_t>(std::clamp<std::int64_t>(um, -kFarthestMoveUm - 1, kFarthestMoveUm + 1));
    if (const std::string why = ask_to_move(motors, {slides.at(slide), far}, recording.has_value(), there && there->get<bool>()); !why.empty()) throw No(why);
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
    if (condensed < planned && full < planned) {
      warnings.push_back("video fits for only " + hours(std::max(full, condensed)) + " even if condensed" + plan + that_wait(there) + ". When video stops, measurements go on");
    } else if (full < planned) {
      warnings.push_back("full video fits for only " + hours(full) + plan + ". Condensed fits for " + hours(condensed) + that_wait(there));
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

  Json do_state(Asked& asked) {
    asked.nothing_else();
    const Tracker::Counts now = tracker->counts();
    const Tracker::Counts& then = past.front().counts;
    Json warnings = Json::array();
    const bool trusted = (now.now.flags & live::kClockTrusted) != 0;
    Json out{{"running", "running"},
             {"run", now.now.run},
             {"rate_hz", rate_hz()},
             {"newest_pulse", now.now.pulse},
             {"newest_age_ms", now.now.sent_pc_ns == 0 ? Json(nullptr) : rounded(static_cast<double>(clock.now() - now.now.sent_pc_ns) / 1e6, 3)}};
    out["clock"] = {{"trusted", trusted},
                    {"error_us", now.now.error_ns == live::kErrorUnknown ? Json(nullptr) : Json(static_cast<double>(now.now.error_ns) / 1000)},
                    {"arrival_time", (now.now.flags & live::kArrivalTime) != 0},
                    {"cameras_apart", now.apart}};
    if (!trusted && now.now.sent_pc_ns != 0) {
      warnings.push_back(!parts.rig ? "the rig's clock is not asked for: every sample carries this PC's time of arrival"
                         : parts.rig->counts().answered == 0 ? "the rig's clock does not answer: times are not to be trusted"
                                                             : "the rig's clock is not trusted yet, or not any more");
    }
    if (now.apart > then.apart) warnings.push_back("the two cameras put one exposure at two times: one camera's file is wrong, or they are out of step");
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
          {"lost", by},
          {"images_late", c.late - since.eyes[k].late}};
      const std::string eye = std::string("the ") + kEyes[k] + " eye";
      if (over) warnings.push_back(eye + "'s camera gives no more images: " + *over);
      else if (dropped > kDroppedPercent) warnings.push_back(eye + ": " + short_(std::round(dropped * 10) / 10) + "% of its images did not come, or came too late");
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
    }
    out["last_recording"] = last;
    const Storage there = storage();
    out["storage"] = {{"free_gb", there.space ? rounded(there.space->storage_bytes / 1e9, 1) : Json(nullptr)},
                      {"hours_left", there.space ? hours_left(*there.space) : Json(nullptr)},
                      {"step", there.space ? Json(kSteps[static_cast<std::size_t>(there.space->state)]) : Json(nullptr)},
                      {"waiting_for_nas", there.waiting ? Json(*there.waiting) : Json(nullptr)}};
    warn_of(there, warnings);
    out["lamp_w_m2"] = lamp.level() ? Json(*lamp.level()) : Json(nullptr);
    out["warnings"] = warnings;
    return out;
  }

  // Requests and answers -----------------------------------------------------------------------------------------------

  Json reply(std::span<const std::uint8_t> bytes) {
    Json out{{"v", 1}, {"id", 0}, {"ok", false}, {"why", ""}};
    try {
      if (bytes.size() > kLongestRequest) throw No("longer than " + std::to_string(kLongestRequest) + " bytes");
      if (!one_msgpack_value(bytes)) throw No("not one whole msgpack value");
      const Json asked = Json::from_msgpack(bytes, true, false);
      if (!asked.is_object()) throw No("not a map with text for its names");
      const auto id = asked.find("id");
      if (id != asked.end() && id->is_number_integer()) out["id"] = *id;
      const auto format = asked.find("v");
      if (format == asked.end() || !format->is_number_integer() || *format != 1) throw No("v is not 1, the version of these messages that this program speaks");
      if (id == asked.end() || !id->is_number_integer()) throw No("id is not a whole number");
      const auto what = asked.find("do");
      if (what == asked.end() || !what->is_string()) throw No("do is not text: which command is this?");
      const std::string& name = what->get_ref<const std::string&>();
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
  std::optional<zmq::socket_t> socket;
  std::string bound;

  std::optional<Recording> recording;  // before the tracker, whose threads write to it
  std::unique_ptr<Tracker> tracker;
  Json last = nullptr;
  std::uint64_t begun = 0;
  bool whole = true;  // every recording so far ended in order

  std::deque<Then> past;
  const Tracker::Counts zero{};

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
    const std::int64_t left = until - real_clock().now();
    if (left <= 0) return;
    const auto wait = std::min<std::chrono::milliseconds>(20ms, std::chrono::milliseconds(left / 1'000'000 + 1));
    if (!w.socket) {
      std::this_thread::sleep_for(wait);
      continue;
    }
    try {
      zmq::pollitem_t in{*w.socket, 0, ZMQ_POLLIN, 0};
      if (zmq::poll(&in, 1, wait) == 0) continue;
      // Who asks, in as many parts as their kind of socket puts there, and the request last.
      std::vector<zmq::message_t> parts(1);
      bool too_many = false;
      while (w.socket->recv(parts.back(), zmq::recv_flags::dontwait) && parts.back().more()) {
        if (parts.size() < kMostParts) parts.emplace_back();
        else too_many = true;
      }
      if (parts.size() < 2) continue;
      const zmq::message_t asked = std::move(parts.back());
      parts.pop_back();
      const std::vector<std::uint8_t> said = too_many ? answer({}) : answer({asked.data<std::uint8_t>(), asked.size()});
      for (zmq::message_t& part : parts) w.socket->send(part, zmq::send_flags::sndmore | zmq::send_flags::dontwait);
      w.socket->send(zmq::buffer(said), zmq::send_flags::dontwait);  // to one who has gone: nowhere
    } catch (const zmq::error_t& e) {
      if (e.num() != EINTR && e.num() != EAGAIN) std::this_thread::sleep_for(wait);  // never a loop that eats a core
      else if (e.num() == EINTR) return;  // a signal: the caller may want to end
    }
  }
}

std::vector<std::uint8_t> Control::answer(std::span<const std::uint8_t> request) noexcept {
  try {
    return Json::to_msgpack(work_->reply(request));
  } catch (...) {  // no memory, or words that are no text: still an answer
    static constexpr std::string_view kWhy = "this program could not answer";
    std::vector<std::uint8_t> out{0x84, 0xA1, 'v', 1, 0xA2, 'i', 'd', 0, 0xA2, 'o', 'k', 0xC2, 0xA3, 'w', 'h', 'y',
                                  static_cast<std::uint8_t>(0xA0 | kWhy.size())};
    out.insert(out.end(), kWhy.begin(), kWhy.end());
    return out;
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

std::string Control::address() const { return work_->bound; }

}  // namespace xeyes
