// xeyes-track: the eye tracker. Two cameras in, one sample a pulse out, to wl-xcon.
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "kept.hpp"
#include "xeyes/control.hpp"
#include "xeyes/copy.hpp"
#include "xeyes/lamp.hpp"
#include "xeyes/record.hpp"
#include "xeyes/setup.hpp"
#include "xeyes/track.hpp"
#include "xeyes/version.hpp"

namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using xeyes::Eye;

constexpr const char* kUsage =
    "xeyes-track --left CAM --right CAM --settings FILE --to HOST:PORT [--time HOST:PORT] [--clock real|stepped]\n"
    "            [--storage NAME=ROOT] [--record FOLDER --under PATH [--session ID] [--animal ID] [--viewing EYES]\n"
    "             [--video full|condensed]]\n"
    "            [--control HOST:PORT [--pictures HOST:PORT] [--lamp simulated]\n"
    "             [--lost-over SECONDS]]\n"
    "\n"
    "CAM          sim:FILE     goes round and round a raw video, at the camera's rate\n"
    "             file:PATH    plays a raw video once, by the times on it\n"
    "             push:SOCKET  takes each image from a program that connects to SOCKET\n"
    "             (docs/contracts/raw-video.md; whose eye the images say they are is not asked)\n"
    "--settings   the cameras' files, and each eye's settings (include/xeyes/setup.hpp)\n"
    "--to         where the samples go, by UDP (docs/contracts/live-sample.md)\n"
    "--time       where the rig answers time messages, by UDP (docs/contracts/time-messages.md). Without it every time\n"
    "             sent is this PC's, at arrival, and labeled so\n"
    "--clock      stepped: in step, for simulation. The next image is asked for once the sample before it has\n"
    "             been sent, and time is only what the images say. Not with --time\n"
    "\n"
    "--record     the session's xeyes/ folder: measurements, changes and events (docs/contracts/xeyes-files.md).\n"
    "             This recording gets a folder of its own in it, 1/, or the next number. Left out, nothing is written\n"
    "--storage    where video and patches go: ROOT is a folder that is there, NAME is what the files call it\n"
    "--under      this session's own folder in ROOT, outside the session's folder\n"
    "--session    whose files these are: the session's id as wl-xcon has it, and the animal's. Left out, the files say null\n"
    "--animal\n"
    "--viewing    both, left or right: the eyes that see the screen, where a filter covers the other. Left out, not stated\n"
    "--video      how much video is kept; condensed if left out (full is for short bursts in testing)\n"
    "\n"
    "--control    where it answers the console (docs/contracts/control.md), which can then open and close sessions itself,\n"
    "             under --storage. 127.0.0.1:PORT is for this machine alone; port 0 takes one that is free, and says which\n"
    "--pictures   where its small pictures of the eyes come from; 127.0.0.1 and a free port if left out\n"
    "--lamp       simulated: takes every level and lights nothing. Left out, there is no lamp, and every level is refused\n"
    "--lost-over  how many seconds lost samples are counted over, for the console and after a change; 10 if left out\n"
    "\n"
    "It runs until both cameras end, or until SIGINT or SIGTERM, and then says on stderr what it counted.\n"
    "xeyes-run starts it, watches it, and starts it again when it stopped; it alone gives --kept-by.\n"
    "\n"
    "xeyes-track --session-over FOLDER --who WHO\n"
    "             writes wl-xcon's word that the session whose xeyes/ folder this is is over, and ends: xeyes-run has it do so\n"
    "             for a close with over while no tracker runs (docs/contracts/xeyes-files.md, the session-over marker)\n";

volatile std::sig_atomic_t asked_to_stop = 0;

/// What `xeyes-run` shares with this program, if it started it.
std::optional<xeyes::Kept> kept;

/// **Never two trackers on one camera**: a lock on its name, which the system holds for this program and lets go when the program
/// is gone, however it went. Throws `CameraError`, with who has it.
class CameraLock {
 public:
  explicit CameraLock(const std::string& source) {
    const std::size_t colon = source.find(':') + 1;
    std::error_code error;
    const std::string name = source.substr(0, colon) + fs::weakly_canonical(source.substr(colon), error).string();
    std::uint64_t sum = 14695981039346656037ULL;  // FNV-1a: the same name, the same file
    for (const char c : name) sum = (sum ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
    std::array<char, 40> file;
    std::snprintf(file.data(), file.size(), "xeyes-camera-%016llx", static_cast<unsigned long long>(sum));
    const std::string path = (fs::temp_directory_path() / file.data()).string();
    fd_.reset(open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0666));
    if (!fd_) throw xeyes::CameraError(source + ": whether another tracker has this camera cannot be told: " + path + ": " + std::strerror(errno));
    if (flock(fd_.get(), LOCK_EX | LOCK_NB) != 0) {
      std::array<char, 20> who{};
      const ssize_t size = pread(fd_.get(), who.data(), who.size() - 1, 0);
      throw xeyes::CameraError(source + ": another tracker has this camera" + (size > 0 ? ", process " + std::string(who.data()) : ""));
    }
    const std::string own = std::to_string(getpid());
    if (ftruncate(fd_.get(), 0) != 0 || pwrite(fd_.get(), own.data(), own.size(), 0) < 0) {
      // The lock holds without the name.
    }
  }

 private:
  xeyes::Descriptor fd_;
};

/// A video's pictures, for a simulated camera to send. Drawn in 8 bits, they are sent as deep as the camera is set (`SimCamera`).
std::vector<std::vector<std::uint8_t>> all_images(const std::string& path, xeyes::CameraFacts facts) {
  std::ifstream first(path, std::ios::binary);
  std::array<std::byte, xeyes::kImageHeaderBytes> bytes{};
  first.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (const auto header = xeyes::unpack_image_header(std::span(bytes).first(static_cast<std::size_t>(first.gcount())))) {
    facts.pixel_format = header->format, facts.bits = header->bits;
  }
  xeyes::FileCamera file(path, false, facts);
  file.open();
  file.arm();
  std::vector<std::vector<std::uint8_t>> images;
  for (;;) {
    const xeyes::Next next = file.next(0ns);
    if (const auto* image = std::get_if<xeyes::Image>(&next)) {
      images.emplace_back(image->pixels.begin(), image->pixels.end());
      continue;
    }
    const auto* ended = std::get_if<xeyes::Ended>(&next);
    if (!ended || ended->why != "end of file") throw xeyes::CameraError(path + ": not whole");
    return images;
  }
}

/// The camera's numbers, with the way here that this source has.
xeyes::CameraFacts facts_of(const std::string& given, xeyes::CameraFacts facts) {
  // These two hand an image over the moment its exposure ends, whatever a real camera takes. Never sooner: an image cannot
  // come before its exposure is over, and a way here that said so would put every middle after its arrival (pitfall P46).
  if (given.starts_with("sim:") || given.starts_with("file:")) facts.image_delay = xeyes::ImageDelay{0, 0};
  return facts;
}

std::unique_ptr<xeyes::Camera> camera(const std::string& given, xeyes::CameraFacts facts, xeyes::Clock& clock) {
  const std::size_t colon = given.find(':');
  const std::string kind = given.substr(0, colon), where = colon == std::string::npos ? "" : given.substr(colon + 1);
  if (where.empty()) throw std::invalid_argument(given + ": not sim:FILE, file:PATH or push:SOCKET");
  if (kind == "sim") {
    return std::make_unique<xeyes::SimCamera>(facts, all_images(where, facts), facts.rate_hz, xeyes::Faults{}, clock);
  }
  if (kind == "file") return std::make_unique<xeyes::FileCamera>(where, true, facts, clock);
  if (kind == "push") return std::make_unique<xeyes::PushCamera>(where, facts);
  throw std::invalid_argument(given + ": not sim:FILE, file:PATH or push:SOCKET");
}

/// A camera whose images could not even be read: it says so when it is opened, as a real one does that is not there.
class NotThere final : public xeyes::Camera {
 public:
  NotThere(xeyes::CameraFacts facts, std::string why) : Camera(facts), why_(std::move(why)) {}

 private:
  void do_open() override { throw xeyes::CameraError(why_); }
  void do_arm() override {}
  xeyes::Next do_next(std::chrono::nanoseconds) noexcept override { return xeyes::Ended{"not there"}; }
  void do_stop() noexcept override {}
  const std::string why_;
};

std::unique_ptr<xeyes::Camera> camera_or_why_not(const std::string& given, const xeyes::CameraFacts& facts, xeyes::Clock& clock) {
  try {
    return camera(given, facts, clock);
  } catch (const xeyes::CameraError& e) {
    return std::make_unique<NotThere>(facts, e.what());
  }
}

/// "0.0.1" as its three numbers.
std::array<std::uint16_t, 3> version() {
  std::array<unsigned, 3> parts{};
  const std::string text(xeyes::version());
  if (std::sscanf(text.c_str(), "%u.%u.%u", &parts[0], &parts[1], &parts[2]) != 3) throw std::logic_error("version " + text);
  return {static_cast<std::uint16_t>(parts[0]), static_cast<std::uint16_t>(parts[1]), static_cast<std::uint16_t>(parts[2])};
}

unsigned long long n(std::uint64_t count) { return count; }

/// What was counted, on one line. "refused" above 0 is a fault in this program.
void say(const xeyes::Tracker::Counts& counts) {
  const auto& [left, right] = counts.eyes;
  std::fprintf(stderr,
               "xeyes-track: images %llu left, %llu right; late %llu, %llu; same pulse twice %llu, %llu; samples sent %llu, "
               "refused %llu, socket full %llu, failed %llu; new runs %llu\n",
               n(left.images), n(right.images), n(left.late), n(right.late), n(left.repeated), n(right.repeated),
               n(counts.send.sent), n(counts.send.refused), n(counts.send.full), n(counts.send.failed), n(counts.new_runs));
}

/// What the recorder wrote and what it could not, on one line.
void say(const xeyes::Recorder& recorder) {
  const auto counts = recorder.counts();
  const auto& [left, right] = counts.eyes;
  std::fprintf(stderr,
               "xeyes-track: recorded rows %llu, lost %llu; patches %llu, lost %llu; video images %llu left, %llu right, lost "
               "%llu, %llu; time exchanges %llu, lost %llu; events and settings lost %llu; not noted %llu\n",
               n(counts.rows), n(counts.rows_lost), n(counts.patches), n(counts.patches_lost), n(left.images),
               n(right.images), n(left.lost), n(right.lost), n(counts.exchanges), n(counts.exchanges_lost), n(counts.notes_lost),
               n(counts.not_noted));
  const std::string trouble = recorder.trouble();
  if (!trouble.empty()) std::fprintf(stderr, "xeyes-track: cannot write %s\n", trouble.c_str());
}

/// How long the drives last, and what that calls for.
void say(const xeyes::Space& space) {
  constexpr std::array kMeans{"", "WARNING: the drive is nearly full. ", "WARNING: the drive is nearly full: only condensed video is kept. ",
                              "WARNING: the drive is nearly full: no video is kept. ", "WARNING: the drive is full: only measurements are kept. "};
  std::fprintf(stderr, "xeyes-track: %sRoom for %.1f h of full video, or %.1f h of condensed\n", kMeans[static_cast<std::size_t>(space.state)],
               space.hours_left(xeyes::Keep::full), space.hours_left(xeyes::Keep::condensed));
}

std::uint64_t troubles(const xeyes::Recorder* recorder) {
  if (!recorder) return 0;
  const auto counts = recorder->counts();
  return counts.rows_lost + counts.patches_lost + counts.eyes[0].lost + counts.eyes[1].lost + counts.notes_lost +
         counts.exchanges_lost + counts.not_noted + (recorder->trouble().empty() ? 0 : 1);
}

/// Whether the rig's time is trusted, and what the rig has answered.
void say_time(bool trusted, const xeyes::TimeAsker::Counts& rig, const xeyes::Tracker::Counts& counts) {
  std::fprintf(stderr,
               "xeyes-track: the rig's time %s; asked %llu, answered %llu, refused %llu, clock set %llu; samples with no promised "
               "time %llu, with two cameras apart %llu\n",
               trusted ? "is trusted" : "is NOT trusted", n(rig.asked), n(rig.answered), n(rig.refused), n(rig.disagreed),
               n(counts.untrusted), n(counts.apart));
}

/// Everything counted that should be 0.
std::uint64_t troubles(const xeyes::Tracker::Counts& counts) {
  std::uint64_t sum = counts.send.refused + counts.send.full + counts.send.failed + counts.new_runs;
  for (const auto& eye : counts.eyes) sum += eye.late + eye.repeated;
  return sum;
}

/// --storage's name and root.
std::optional<std::pair<std::string, std::string>> storage(const std::map<std::string, std::string>& given) {
  if (!given.contains("--storage")) return std::nullopt;
  const std::string& text = given.at("--storage");
  const std::size_t equals = text.find('=');
  if (equals == std::string::npos) throw std::invalid_argument(text + ": not NAME=ROOT");
  return std::pair{text.substr(0, equals), text.substr(equals + 1)};
}

/// Where to record from the start, if that was asked; all three places, or none.
std::optional<xeyes::Places> places(const std::map<std::string, std::string>& given) {
  const auto is = [&](const char* name) { return given.contains(name) ? given.at(name) : std::string(); };
  if (!given.contains("--record")) {
    for (const char* const name : {"--under", "--video", "--session", "--animal", "--viewing"}) {
      if (given.contains(name)) throw std::invalid_argument(std::string(name) + " is for --record");
    }
    if (given.contains("--storage") && !given.contains("--control")) throw std::invalid_argument("--storage is for --record or --control");
    return std::nullopt;
  }
  const auto [name, root] = storage(given).value_or(std::pair<std::string, std::string>{});
  const std::string viewing = is("--viewing");
  if (!viewing.empty() && viewing != "both" && viewing != "left" && viewing != "right") throw std::invalid_argument("--viewing is both, left or right");
  return xeyes::Places{is("--record"), name, root, is("--under"), is("--session"), is("--animal"), viewing};
}

int run(std::span<char*> args) {
  if (args.size() > 1 && std::string_view(args[1]) == "--session-over") {
    if (args.size() != 5 || std::string_view(args[3]) != "--who" || std::string_view(args[4]).empty()) {
      std::fputs(kUsage, stderr);
      return 2;
    }
    const std::string why = xeyes::write_session_over(args[2], args[4], "xeyes-run, while no tracker ran");
    if (why.empty()) return 0;
    std::fprintf(stderr, "xeyes-track: wl-xcon's word that the session is over was not written: %s\n", why.c_str());
    return 1;
  }
  std::map<std::string, std::string> given{{"--clock", "real"}};
  const std::set<std::string> names{"--left", "--right", "--settings", "--to", "--time", "--clock", "--record", "--storage", "--under", "--video",
                                    "--session", "--animal", "--viewing", "--control", "--pictures", "--lamp", "--lost-over", "--kept-by"};
  for (std::size_t k = 1; k < args.size(); k += 2) {
    const std::string name = args[k];
    if (!names.contains(name) || k + 1 == args.size()) {
      std::fputs(kUsage, stderr);
      return 2;
    }
    given[name] = args[k + 1];
  }
  const bool enough = given.contains("--left") && given.contains("--right") && given.contains("--settings") && given.contains("--to");
  const bool full = given.contains("--video") && given["--video"] == "full";
  const bool timed = given.contains("--time");
  const bool no_console = !given.contains("--control") && (given.contains("--pictures") || given.contains("--lamp") || given.contains("--lost-over"));
  if (!enough || no_console || (given.contains("--lamp") && given["--lamp"] != "simulated") || (given["--clock"] != "real" && given["--clock"] != "stepped") ||
      (given.contains("--video") && given["--video"] != "condensed" && !full)) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  std::signal(SIGPIPE, SIG_IGN);  // who read what this says may be gone; the samples go on
  std::vector<std::unique_ptr<CameraLock>> locks;
  if (given.contains("--kept-by")) {
    kept.emplace(xeyes::Kept::at(std::atoi(given["--kept-by"].c_str())));
    for (const std::string& source : std::set{given["--left"], given["--right"]}) locks.push_back(std::make_unique<CameraLock>(source));
  }
  const bool in_step = given["--clock"] == "stepped";
  if (timed && in_step) throw std::invalid_argument("--time needs --clock real: in step there is no time to ask about");
  xeyes::Setup setup = xeyes::load_setup(given["--settings"]);
  xeyes::SteppedClock stepped(1'000'000'000);  // not 0, which in a record means "not known"
  xeyes::Clock& clock = in_step ? static_cast<xeyes::Clock&>(stepped) : xeyes::real_clock();

  std::random_device random;
  std::unique_ptr<xeyes::SimLamp> lamp;
  if (given.contains("--lamp")) lamp = std::make_unique<xeyes::SimLamp>();

  // The rig's answers go to the recording that is open when they come. It asks only while the control is there.
  std::unique_ptr<xeyes::Control> control;
  std::unique_ptr<xeyes::RigClock> rig;
  if (timed) {
    rig = std::make_unique<xeyes::RigClock>(given["--time"], [&control](const xeyes::TimeExchange& one) { control->exchange(one); });
  }

  xeyes::Control::Parts parts{.options = {.in_step = in_step, .clock = clock, .rig_time = rig ? &rig->map() : nullptr}};
  for (std::size_t k = 0; k < 2; ++k) {  // with the way here that each camera has, for the files
    setup.eyes[k].camera = facts_of(given[k == 0 ? "--left" : "--right"], setup.eyes[k].camera);
  }
  const double first_rate = setup.eyes[0].camera.rate_hz;
  std::uint32_t run = 0;
  parts.setup = setup;
  parts.make = [&](const xeyes::Setup& with, xeyes::Tracker::Options options) {
    const double rate_hz = with.eyes[0].camera.rate_hz;
    xeyes::live::Message header;
    header.version = version();
    header.setup = with.setup;
    header.settings = with.number;
    header.optical_setup = xeyes::optical_setup(with);
    header.rate_hz = rate_hz <= 0xFFFF ? static_cast<std::uint16_t>(std::lround(rate_hz)) : 0;
    std::array<xeyes::TrackedEye, 2> eyes;
    for (std::size_t k = 0; k < 2; ++k) {
      const xeyes::Setup::OneEye& one = with.eyes[k];
      const std::string& source = given[k == 0 ? "--left" : "--right"];
      if (rate_hz != first_rate && !source.starts_with("sim:")) {
        throw xeyes::CameraError(source + " sends images at its own speed, which nothing here can change");
      }
      header.um_per_px[k] = static_cast<float>(one.camera.um_per_px);
      eyes[k] = {camera_or_why_not(source, one.camera, clock), one.find, one.judge};
    }
    run = std::uniform_int_distribution<std::uint32_t>(1)(random);
    return std::make_unique<xeyes::Tracker>(std::move(eyes[0]), std::move(eyes[1]),
                                            std::make_unique<xeyes::Sender>(given["--to"], header), run, std::move(options));
  };
  parts.kept = kept ? &*kept : nullptr;
  parts.rig = rig.get();
  parts.lamp = lamp.get();
  // Simulated cameras are triggered by a simulated eye box; of any other, nothing is known here.
  std::unique_ptr<xeyes::EyeBox> box;
  if (given["--left"].starts_with("sim:") && given["--right"].starts_with("sim:")) box = std::make_unique<xeyes::SimEyeBox>();
  parts.box = box.get();
  parts.record = places(given);
  parts.keep = full ? xeyes::Keep::full : xeyes::Keep::condensed;
  if (const auto where = storage(given)) std::tie(parts.storage_name, parts.storage_root) = *where;
  if (given.contains("--control")) parts.address = "tcp://" + given["--control"];
  if (given.contains("--lost-over")) {
    parts.window_s = std::strtod(given["--lost-over"].c_str(), nullptr);
    if (!(parts.window_s >= 1 && parts.window_s <= 600)) throw std::invalid_argument("--lost-over is 1 to 600 seconds");
  }
  if (given.contains("--pictures")) parts.pictures = "tcp://" + given["--pictures"];

  std::signal(SIGINT, [](int) { asked_to_stop = 1; });
  std::signal(SIGTERM, [](int) { asked_to_stop = 1; });
  control = std::make_unique<xeyes::Control>(std::move(parts));
  struct Last {  // whatever happens, the rig's thread ends before what it calls, which ends before the map it reads
    std::unique_ptr<xeyes::Control>& control;
    xeyes::RigClock* rig;
    ~Last() {
      if (rig) rig->stop();
      control.reset();
    }
  } last{control, rig.get()};
  if (rig) rig->start();
  std::fprintf(stderr, "xeyes-track %s: run %u, samples to %s\n", std::string(xeyes::version()).c_str(), run, given["--to"].c_str());
  std::fprintf(stderr, "xeyes-track: %s\n", control->recorder() ? "recording" : "nothing is recorded");
  if (given.contains("--control") && !kept) std::fprintf(stderr, "xeyes-track: answers at %s\n", control->address().c_str());
  if (!rig) std::fprintf(stderr, "xeyes-track: no --time: every sample says when its image came, on this PC's clock\n");
  std::uint64_t said = 0, untrusted = 0, sent = 0, recordings = 0;
  xeyes::SpaceState room = xeyes::SpaceState::enough;
  const auto say_room = [&] {  // of each recording as it begins, and again when it gives something up
    const xeyes::Recorder* const written = control->recorder();
    if (!written) return;
    const xeyes::Space space = written->space();
    if (control->recordings() == recordings && space.state <= room) return;
    recordings = control->recordings(), room = space.state;
    say(space);
  };
  say_room();
  bool trusted = false;
  for (bool over = false; !over;) {
    for (int tenth = 0; tenth < 10 && !over; ++tenth) {
      control->serve(100ms);
      if (kept && !asked_to_stop && getppid() != kept->start().by) {  // nobody could ask it anything, or end it, any more
        std::fprintf(stderr, "xeyes-track: the xeyes-run that started this is gone\n");
        asked_to_stop = 1;
      }
      if (asked_to_stop) control->tracker().stop();
      // Someone who can be answered is still told that both cameras have ended.
      over = control->tracker().wait(0ms) && (asked_to_stop || !given.contains("--control"));
    }
    const auto counts = control->tracker().counts();
    const xeyes::Recorder* const written = control->recorder();
    say_room();
    if (rig && counts.send.sent != sent && (counts.untrusted == untrusted) != trusted) {
      trusted = !trusted;
      say_time(trusted, rig->counts(), counts);
    }
    untrusted = counts.untrusted;
    sent = counts.send.sent;
    const std::uint64_t now = troubles(counts) + troubles(written);
    if (!over && now != said) {  // at most once a second, and only when there is more to say
      said = now;
      say(counts);
      if (written) say(*written);
    }
  }
  for (const auto& [eye, name] : {std::pair{Eye::left, "left"}, {Eye::right, "right"}}) {
    std::fprintf(stderr, "xeyes-track: %s eye: %s\n", name, control->tracker().over(eye).value_or("").c_str());
  }
  const xeyes::Tracker& tracker = control->tracker();
  say(tracker.counts());
  if (rig) {
    say_time(trusted, rig->counts(), tracker.counts());
    rig->stop();  // before the files are closed: its last answers belong in them
  }
  const bool whole = control->end();
  if (const xeyes::Recorder* const written = control->recorder()) say(*written);
  if (!whole) std::fprintf(stderr, "xeyes-track: the recording did not end in order\n");
  return tracker.lost(Eye::left) || tracker.lost(Eye::right) || !whole ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(std::span(argv, static_cast<std::size_t>(argc)));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "xeyes-track: %s\n", e.what());
    if (kept) kept->last_words(e.what());
    return 1;
  }
}
