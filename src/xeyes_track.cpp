// xeyes-track: the eye tracker. Two cameras in, one sample a pulse out, to wl-xcon.
#include <csignal>
#include <cstdio>
#include <exception>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "xeyes/record.hpp"
#include "xeyes/setup.hpp"
#include "xeyes/track.hpp"
#include "xeyes/version.hpp"

namespace {

using namespace std::chrono_literals;
using xeyes::Eye;

constexpr const char* kUsage =
    "xeyes-track --left CAM --right CAM --settings FILE --to HOST:PORT [--clock real|stepped]\n"
    "            [--record FOLDER --storage NAME=ROOT --under PATH [--video full|condensed]]\n"
    "\n"
    "CAM          sim:FILE     goes round and round a raw video, at the camera's rate\n"
    "             file:PATH    plays a raw video once, by the times on it\n"
    "             push:SOCKET  takes each image from a program that connects to SOCKET\n"
    "             (docs/contracts/raw-video.md; whose eye the images say they are is not asked)\n"
    "--settings   the cameras' files, and each eye's settings (include/xeyes/setup.hpp)\n"
    "--to         where the samples go, by UDP (docs/contracts/live-sample.md)\n"
    "--clock      stepped: in step, for simulation. The next image is asked for once the sample before it has\n"
    "             been sent, and time is only what the images say\n"
    "\n"
    "--record     the session's xeyes/ folder: measurements, changes and events (docs/contracts/xeyes-files.md).\n"
    "             Left out, nothing is written. A folder that holds a session is refused\n"
    "--storage    where video and patches go: ROOT is a folder that is there, NAME is what the files call it\n"
    "--under      this session's own folder in ROOT, outside the session's folder\n"
    "--video      how much video is kept; full if left out\n"
    "\n"
    "It runs until both cameras end, or until SIGINT or SIGTERM, and then says on stderr what it counted.\n";

volatile std::sig_atomic_t asked_to_stop = 0;

std::vector<std::vector<std::uint8_t>> all_images(const std::string& path, const xeyes::CameraFacts& facts) {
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

std::unique_ptr<xeyes::Camera> camera(const std::string& given, const xeyes::CameraFacts& facts, xeyes::Clock& clock) {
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
               "%llu, %llu; events and settings lost %llu; not noted %llu\n",
               n(counts.rows), n(counts.rows_lost), n(counts.patches), n(counts.patches_lost), n(left.images),
               n(right.images), n(left.lost), n(right.lost), n(counts.notes_lost), n(counts.not_noted));
  const std::string trouble = recorder.trouble();
  if (!trouble.empty()) std::fprintf(stderr, "xeyes-track: cannot write %s\n", trouble.c_str());
}

std::uint64_t troubles(const xeyes::Recorder* recorder) {
  if (!recorder) return 0;
  const auto counts = recorder->counts();
  return counts.rows_lost + counts.patches_lost + counts.eyes[0].lost + counts.eyes[1].lost + counts.notes_lost +
         counts.not_noted + (recorder->trouble().empty() ? 0 : 1);
}

/// Everything counted that should be 0.
std::uint64_t troubles(const xeyes::Tracker::Counts& counts) {
  std::uint64_t sum = counts.send.refused + counts.send.full + counts.send.failed + counts.new_runs;
  for (const auto& eye : counts.eyes) sum += eye.late + eye.repeated;
  return sum;
}

/// Where to record, if that was asked; all three places, or none.
std::optional<xeyes::Places> places(const std::map<std::string, std::string>& given) {
  const auto is = [&](const char* name) { return given.contains(name) ? given.at(name) : std::string(); };
  const std::string storage = is("--storage");
  const std::size_t equals = storage.find('=');
  if (!given.contains("--record")) {
    if (given.contains("--storage") || given.contains("--under") || given.contains("--video")) {
      throw std::invalid_argument("--storage, --under and --video are for --record");
    }
    return std::nullopt;
  }
  if (!storage.empty() && equals == std::string::npos) throw std::invalid_argument(storage + ": not NAME=ROOT");
  const bool two = equals != std::string::npos;
  return xeyes::Places{is("--record"), two ? storage.substr(0, equals) : "", two ? storage.substr(equals + 1) : "", is("--under")};
}

int run(std::span<char*> args) {
  std::map<std::string, std::string> given{{"--clock", "real"}};
  const std::set<std::string> names{"--left", "--right", "--settings", "--to", "--clock", "--record", "--storage", "--under", "--video"};
  for (std::size_t k = 1; k < args.size(); k += 2) {
    const std::string name = args[k];
    if (!names.contains(name) || k + 1 == args.size()) {
      std::fputs(kUsage, stderr);
      return 2;
    }
    given[name] = args[k + 1];
  }
  const bool enough = given.contains("--left") && given.contains("--right") && given.contains("--settings") && given.contains("--to");
  const bool condensed = given.contains("--video") && given["--video"] == "condensed";
  if (!enough || (given["--clock"] != "real" && given["--clock"] != "stepped") ||
      (given.contains("--video") && given["--video"] != "full" && !condensed)) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  const bool in_step = given["--clock"] == "stepped";
  const xeyes::Setup setup = xeyes::load_setup(given["--settings"]);
  xeyes::SteppedClock stepped(1'000'000'000);  // not 0, which in a record means "not known"
  xeyes::Clock& clock = in_step ? static_cast<xeyes::Clock&>(stepped) : xeyes::real_clock();

  xeyes::live::Message header;
  header.version = version();
  header.setup = setup.setup;
  header.settings = setup.number;
  const double rate_hz = setup.eyes[0].camera.rate_hz;
  header.rate_hz = rate_hz <= 0xFFFF ? static_cast<std::uint16_t>(std::lround(rate_hz)) : 0;
  std::array<xeyes::TrackedEye, 2> eyes;
  for (std::size_t k = 0; k < 2; ++k) {
    const xeyes::Setup::OneEye& one = setup.eyes[k];
    header.um_per_px[k] = static_cast<float>(one.camera.um_per_px);
    eyes[k] = {camera(given[k == 0 ? "--left" : "--right"], one.camera, clock), one.find, one.judge};
  }
  std::optional<xeyes::Recorder> recorder;  // before the tracker, so that it ends after it
  if (const auto where = places(given)) {
    recorder.emplace(*where, setup, condensed ? xeyes::Keep::condensed : xeyes::Keep::full, xeyes::RecordLimits{}, clock);
  }
  std::random_device random;
  const std::uint32_t first_run = std::uniform_int_distribution<std::uint32_t>(1)(random);
  xeyes::Tracker tracker(std::move(eyes[0]), std::move(eyes[1]), std::make_unique<xeyes::Sender>(given["--to"], header),
                         first_run, {.in_step = in_step, .clock = clock, .recorder = recorder ? &*recorder : nullptr});

  std::signal(SIGINT, [](int) { asked_to_stop = 1; });
  std::signal(SIGTERM, [](int) { asked_to_stop = 1; });
  tracker.start();
  std::fprintf(stderr, "xeyes-track %s: run %u, samples to %s\n", std::string(xeyes::version()).c_str(), first_run,
               given["--to"].c_str());
  std::fprintf(stderr, "xeyes-track: %s\n", recorder ? "recording" : "nothing is recorded");
  const xeyes::Recorder* const written = recorder ? &*recorder : nullptr;
  std::uint64_t said = 0;
  for (bool over = false; !over;) {
    for (int tenth = 0; tenth < 10 && !over; ++tenth) {
      over = tracker.wait(100ms);
      if (asked_to_stop) tracker.stop();
    }
    const auto counts = tracker.counts();
    const std::uint64_t now = troubles(counts) + troubles(written);
    if (!over && now != said) {  // at most once a second, and only when there is more to say
      said = now;
      say(counts);
      if (written) say(*written);
    }
  }
  for (const auto& [eye, name] : {std::pair{Eye::left, "left"}, {Eye::right, "right"}}) {
    std::fprintf(stderr, "xeyes-track: %s eye: %s\n", name, tracker.over(eye).value_or("").c_str());
  }
  say(tracker.counts());
  bool whole = true;
  if (recorder) {
    recorder->close();
    while (!recorder->wait(1s)) {
    }
    say(*recorder);
    whole = recorder->closed();
    if (!whole) std::fprintf(stderr, "xeyes-track: the recording did not end in order\n");
  }
  return tracker.lost(Eye::left) || tracker.lost(Eye::right) || !whole ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(std::span(argv, static_cast<std::size_t>(argc)));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "xeyes-track: %s\n", e.what());
    return 1;
  }
}
