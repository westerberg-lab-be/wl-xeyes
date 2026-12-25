// The recorder for tests/test_files.py and tools/make_golden_session.py: driven line by line, or through the
// whole path with the video stopped early.
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "feed.hpp"
#include "roomy.hpp"
#include "xgaze/record.hpp"
#include "xgaze/track.hpp"

namespace {

using namespace std::chrono_literals;
using namespace xgaze;

int ended(Recorder& recorder) {
  recorder.close();
  while (!recorder.wait(1s)) {
  }
  const auto c = recorder.counts();
  std::printf("rows %llu lost %llu images %llu %llu lost %llu %llu\n", static_cast<unsigned long long>(c.rows),
              static_cast<unsigned long long>(c.rows_lost), static_cast<unsigned long long>(c.eyes[0].images),
              static_cast<unsigned long long>(c.eyes[1].images), static_cast<unsigned long long>(c.eyes[0].lost),
              static_cast<unsigned long long>(c.eyes[1].lost));
  return recorder.closed() ? 0 : 1;
}

/// The folder of the recording that this one is.
std::string own(const std::string& session, const Recorder& recorder) { return session + "/" + std::to_string(recorder.number()); }

/// feed SESSION NAME ROOT UNDER full|condensed RATE WIDE HIGH [MINUTE_S] [NAME=VALUE]...: a line of input is a pulse, "PULSE LEFT RIGHT"
/// with a letter for each eye (feed.hpp), or a word for the recorder. NAME is `start_s`, `end_s`, `around_s` or `for_now_s` of the limits,
/// `every_ms`, `audit_s` or `audit_every_s` of what condensed keeps, `pixel_format` (and `bits`) of both cameras, or `lab_s`: the lab's clock
/// so many seconds after 1970 at the first pulse, and so on in step, rather than this PC's calendar.
int feed(const std::vector<std::string>& a) {
  const double rate = std::stod(a[5]);
  RecordLimits limits = roomy();
  Setup setup = plain_setup(rate, std::stoi(a[6]), std::stoi(a[7]));
  LabClock lab = nullptr;
  for (std::size_t k = 8; k < a.size(); ++k) {
    const std::size_t is = a[k].find('=');
    if (is == std::string::npos) {
      limits.minute_s = std::stod(a[k]);
      continue;
    }
    const std::string name = a[k].substr(0, is), value = a[k].substr(is + 1);
    if (name == "pixel_format") {
      for (auto& eye : setup.eyes) eye.camera.pixel_format = *pixel_format_named(value);
      continue;
    }
    const double number = std::stod(value);
    if (name == "bits") for (auto& eye : setup.eyes) eye.camera.bits = static_cast<int>(number);
    else if (name == "start_s") limits.start_s = number;
    else if (name == "end_s") limits.end_s = number;
    else if (name == "around_s") limits.around_s = number;
    else if (name == "for_now_s") limits.for_now_s = number;
    else if (name == "every_ms") setup.condensed.every_ms = number;
    else if (name == "audit_s") setup.condensed.audit_s = number;
    else if (name == "audit_every_s") setup.condensed.audit_every_s = number;
    else if (name == "lab_s") {
      lab = [at = std::llround(number * 1e9)](std::int64_t ns) { return LabTime{ns - 2'000'000'000 + at, 1000}; };  // the first pulse at 2 s (feed.hpp)
    }
    else throw std::invalid_argument(a[k] + ": no such setting");
  }
  SteppedClock clock(1'000'000'000);
  // A PC that says nothing of its warmth, so that no line depends on the machine the test runs on (a Linux one says).
  Recorder recorder({a[0], a[1], a[2], a[3]}, setup, a[4] == "condensed" ? Keep::condensed : Keep::full, limits, clock, lab,
                    Hardware{.pc = [] { return PcHeat{}; }});
  Feed to(recorder, clock, rate, std::stoi(a[6]), std::stoi(a[7]), setup.eyes[0].camera.pixel_format, setup.eyes[0].camera.bits);
  std::string line;
  while (std::getline(std::cin, line)) {
    while (recorder.behind()) std::this_thread::sleep_for(1ms);
    std::istringstream in(line);
    std::string word, left, right, third;
    in >> word >> left >> right;
    if (word == "run") to.start_over(static_cast<std::uint32_t>(std::stoul(left)));
    else if (word == "clock") to.another_clock(static_cast<std::uint32_t>(std::stoul(left)));
    else if (word == "exchange") recorder.exchange({.sequence = static_cast<std::uint32_t>(std::stoul(left)), .sent = 1, .received = 2, .answered = 3, .came = 4});
    else if (word == "stray") to.stray(left == "right" ? Eye::right : Eye::left, std::stoull(right));
    else if (word == "settled") to.settled(own(a[0], recorder));
    else if (word == "condense") recorder.condense("a test");
    else if (word == "keep_all") recorder.keep_all("a test");
    else if (word == "stop_video") recorder.stop_video("a test");
    else if (word == "stop_patches") recorder.stop_patches("a test");
    else if (word == "setting") recorder.setting(left, Eye::right, right, "[1.5, 2]", "a test", 7);
    else if (word == "over") recorder.event({.event = "session_over", .who = left});  // as `close` with `over` writes it (control.cpp)
    else if (word == "event") recorder.event({.event = left, .why = right, .value = 2.5, .eye = Eye::left, .pulse = 9});
    else to.pulse(std::stoull(word), left[0], right[0]);
  }
  return ended(recorder);
}

/// fill SESSION NAME ROOT UNDER: records to a small drive until even the measurements no longer fit. The same steps as on a real one,
/// with minutes in place of hours: 64 x 64 pixels 1000 times a second, 8.3 MB/s of video.
int fill(const std::vector<std::string>& a) {
  Setup setup = plain_setup(1000, 64, 64);
  setup.space = {.warn_hours = 4 / 3600.0, .condense_minutes = 2 / 60.0, .patches_hours = 3 / 3600.0, .rows_hours = 10 / 3600.0, .condensed_part = 0.21, .look_s = 0.001};
  RecordLimits limits;
  limits.minute_s = 0.5, limits.start_s = 0.2, limits.end_s = 0.4, limits.for_now_s = 0.1, limits.retry_s = 0.01;
  SteppedClock clock(1'000'000'000);
  Recorder recorder({a[0], a[1], a[2], a[3]}, setup, Keep::full, limits, clock);
  Feed to(recorder, clock, 1000, 64, 64);
  std::uint64_t pulse = 0, room = 0;  // what is free as the first row is refused: at its end the recorder lets go of some
  for (int more = 2; more > 0 && pulse < 10'000'000;) {
    for (int k = 0; k < 100; ++k) to.pulse(pulse++, 'g', 'g');
    // Not for good: on a full drive what waits may never go, and once rows are refused the end has come all the same.
    while (recorder.behind() && recorder.trouble().find("live.bin") == std::string::npos) std::this_thread::sleep_for(1ms);
    std::this_thread::sleep_for(3ms);  // stepped time would outrun the looks at the drive
    if (recorder.trouble().find("live.bin") == std::string::npos) continue;
    if (more-- == 2) room = room_in(a[0]).value();
  }
  std::printf("pulses %llu, room %llu\n", static_cast<unsigned long long>(pulse), static_cast<unsigned long long>(room));
  return ended(recorder);
}

/// A rig that answers in step, 37 s ahead, by a clock that is set now and then.
class SimRig {
 public:
  /// ASK_MS FROM_MS [AT_MS BY_MS]...: asked so often, answering from then on, and set by so much at each moment; all from the
  /// first image.
  SimRig(const std::vector<std::string>& a, std::int64_t start, Recorder& recorder)
      : every_(ms(a[0])), next_(start + ms(a[1])), recorder_(recorder) {
    for (std::size_t k = 2; k + 1 < a.size(); k += 2) sets_.push_back({start + ms(a[k]), ms(a[k + 1])});
  }
  void at(std::int64_t now) {
    if (now < next_) return;
    next_ += every_;
    auto question = *unpack_time(asker_.ask(now - 200'000));
    question.received = time(now - 100'000), question.answered = time(now - 90'000);
    if (asker_.answer(pack(question), now)) map.give(asker_.clocks().map());
    recorder_.exchange(*asker_.exchange());
  }
  NewestMap map;

 private:
  static std::int64_t ms(const std::string& text) { return std::stoll(text) * 1'000'000; }
  std::int64_t time(std::int64_t ours) const {
    std::int64_t out = ours + 37'000'000'000;
    for (const auto& [at, by] : sets_) out += ours >= at ? by : 0;
    return out;
  }
  const std::int64_t every_;
  std::int64_t next_;
  std::vector<std::pair<std::int64_t, std::int64_t>> sets_;
  Recorder& recorder_;
  TimeAsker asker_{1};
};

/// Every message that comes to a socket, to a file: its length in 4 bytes, and it.
class Listener {
 public:
  explicit Listener(const std::string& file) : out_(file, std::ios::binary) {
    if (socketpair(AF_UNIX, SOCK_DGRAM, 0, ends_.data()) != 0) throw std::runtime_error("no sockets");
    thread_ = std::thread([this] {
      std::array<char, 4096> bytes;
      for (;;) {
        const bool last = over_;
        const ssize_t got = recv(ends_[1], bytes.data(), bytes.size(), MSG_DONTWAIT);
        if (got < 0 && last) return;
        if (got < 0) {
          std::this_thread::sleep_for(20us);
          continue;
        }
        const auto size = static_cast<std::uint32_t>(got);
        out_.write(reinterpret_cast<const char*>(&size), 4).write(bytes.data(), got);
        ++read;
      }
    });
  }
  ~Listener() {
    over_ = true;
    thread_.join();
    close(ends_[1]);
  }
  int give() const { return ends_[0]; }
  std::atomic<std::uint64_t> read{0};

 private:
  std::array<int, 2> ends_{};
  std::ofstream out_;
  std::atomic<bool> over_{false};
  std::thread thread_;
};

/// Another camera's images, one in so many of them incomplete: that whose pulse is `place` in each `every`. Its count is then nonsense, as
/// nobody may rely on it.
class Breaking final : public Camera {
 public:
  Breaking(std::unique_ptr<Camera> of, std::uint64_t every, std::uint64_t place) : Camera(of->facts()), of_(std::move(of)), every_(every), place_(place) {}

 private:
  void do_open() override { of_->open(); }
  void do_arm() override { of_->arm(); }
  void do_stop() noexcept override { of_->stop(); }
  Next do_next(std::chrono::nanoseconds wait) noexcept override {
    const Next next = of_->next(wait);
    const auto* image = std::get_if<Image>(&next);
    if (!image || image->header.pulse % every_ != place_) return next;
    ImageHeader header = image->header;
    header.pulse = header.frame = 123456789, header.camera_ns = kCameraTimeUnknown;
    return Broken{header, "incomplete, as asked"};
  }

  const std::unique_ptr<Camera> of_;
  const std::uint64_t every_, place_;
};

/// path LEFT RIGHT SETTINGS SESSION NAME ROOT UNDER VIDEO PATCHES MESSAGES LAB KILL RESTARTS [box=none] [over=WHO] [broken=EVERY] RIG...: two videos in
/// step through the tracker, as their records say, with video kept of the first VIDEO pulses and patches of the first PATCHES. What
/// was sent goes to the file MESSAGES; this PC's calendar clock is synchronized until LAB ms, or unknown if that is 0; KILL pulses after
/// the first this program is killed, or never if that is 0; RESTARTS above 0 begins the recording as one after that many restarts;
/// `box=none` records with no eye box, as a rig has none until one is built (XY-003); `over=WHO` ends the recording as wl-xcon's `close`
/// with `over` does, with `session_over`; `broken=EVERY`: one image in so many comes incomplete, the left's where its pulse divides by that,
/// and the right's at the one after; RIG is `SimRig`'s. The lab's time of the moment 5 s is always the same.
int path(const std::vector<std::string>& given) {
  std::vector<std::string> a;
  bool no_box = false;
  std::string over;
  std::uint64_t broken_every = 0;
  for (std::size_t k = 0; k < given.size(); ++k) {
    if (k >= 13 && given[k] == "box=none") no_box = true;
    else if (k >= 13 && given[k].starts_with("over=")) over = given[k].substr(5);
    else if (k >= 13 && given[k].starts_with("broken=")) broken_every = std::stoull(given[k].substr(7));
    else a.push_back(given[k]);
  }
  Setup setup = load_setup(a[2]);
  for (auto& eye : setup.eyes) eye.camera.image_delay = ImageDelay{0, 0};  // as `xgaze-track` has a file's images: at the exposure's end
  constexpr std::int64_t kStart = 5'000'000'000;  // the first image's arrival, in `tests/sessions.py`'s videos
  constexpr std::int64_t kLab = 1'797'000'000'000'000'000;
  std::int64_t start = 0;  // and in this one
  std::ifstream(a[0], std::ios::binary).seekg(40).read(reinterpret_cast<char*>(&start), sizeof(start));
  SteppedClock clock(start);
  Listener listener(a[9]);
  RecordLimits limits = roomy();
  limits.lab_clock = [&clock, until = std::stoll(a[10]) * 1'000'000]() -> LabClockState {
    if (until == 0) return {};
    if (clock.now() - kStart < until) return {LabClockState::Is::synchronized, -1'500, 40'000, 900'000};
    return {LabClockState::Is::not_synchronized, 0, 16'000'000'000, 16'000'000'000};
  };
  const std::uint64_t kill_at = std::stoull(a[11]);
  const std::uint32_t restarts = static_cast<std::uint32_t>(std::stoul(a[12]));
  // The videos were drawn by the simulation: so its cameras, its eye box, and a PC that says nothing of its warmth.
  SimEyeBox box;
  Hardware hardware{.cameras = {simulated_report(setup.eyes[0].camera), simulated_report(setup.eyes[1].camera)},
                    .heat = [&clock, start](Eye) { return std::optional(simulated_heat(static_cast<double>(clock.now() - start) / 1e9)); },
                    .pc = [] { return PcHeat{}; },
                    .box = no_box ? nullptr : &box};
  Recorder recorder({a[3], a[4], a[5], a[6], "example-" + a[6], "simulated", "both"}, setup, Keep::full, limits, clock,
                    [](std::int64_t ns) { return LabTime{kLab - kStart + ns}; }, std::move(hardware));
  if (restarts > 0) {  // as `xgaze-track` begins a recording that goes on with a session after its program stopped
    recorder.event({.event = "restarted", .why = "it was killed (signal 9)", .value = static_cast<double>(restarts)});
  }
  const std::string session = own(a[3], recorder);
  const std::uint64_t video = std::stoull(a[7]), patches = std::stoull(a[8]);
  std::array<TrackedEye, 2> eyes;
  for (std::size_t k = 0; k < 2; ++k) {
    const auto& one = setup.eyes[k];
    std::unique_ptr<Camera> camera = std::make_unique<FileCamera>(a[k], false, one.camera, clock);
    if (broken_every != 0) camera = std::make_unique<Breaking>(std::move(camera), broken_every, k);
    eyes[k] = {std::move(camera), one.find, one.judge};
  }
  live::Message header;
  header.setup = setup.setup, header.settings = setup.number, header.optical_setup = optical_setup(setup);
  SimRig rig({a.begin() + 13, a.end()}, kStart, recorder);
  std::optional<std::uint64_t> last;
  std::int64_t shift = 0;  // a pulse's place from the first image, less the pulse: by the clock again where the count started over
  std::atomic<const Tracker*> running{nullptr};
  const auto before = [&](Eye eye, std::uint64_t pulse) {
    if (eye == Eye::right) return;
    const Tracker* const sends = running;
    while (sends && sends->counts().send.sent > listener.read + 3) std::this_thread::sleep_for(20us);  // few fit a socket
    if (!last) shift = -static_cast<std::int64_t>(pulse);
    if (last && pulse < *last) {
      shift = std::llround(static_cast<double>(clock.now() - start) * setup.eyes[0].camera.rate_hz / 1e9) - static_cast<std::int64_t>(pulse);
    }
    last = pulse;
    const auto place = static_cast<std::uint64_t>(static_cast<std::int64_t>(pulse) + shift);
    if (kill_at != 0 && place == kill_at) {
      while (std::filesystem::file_size(session + "/live.bin") < (kill_at - 310) * 440) std::this_thread::sleep_for(1ms);  // 256 pulses and a blink's pads are held back
      std::raise(SIGKILL);
    }
    rig.at(start + std::llround(static_cast<double>(place) * 1e9 / setup.eyes[0].camera.rate_hz));
    if (place != video && place != patches) return;
    if (place == video) recorder.stop_video("shortened, to keep the example small");
    if (place == patches) recorder.stop_patches("shortened, to keep the example small");
    // The next image comes when this one is found, so nothing runs ahead while the word gets there.
    const char* const name = place == video ? "video_stopped" : "patches_stopped";
    for (std::string text; text.find(name) == std::string::npos;) {
      std::this_thread::sleep_for(1ms);
      std::ifstream in(session + "/events.jsonl");
      text.assign(std::istreambuf_iterator<char>(in), {});
    }
  };
  Tracker tracker(std::move(eyes[0]), std::move(eyes[1]), std::make_unique<Sender>(listener.give(), header), recorder.number(),
                  {.in_step = true, .clock = clock, .rig_time = &rig.map, .before_finding = before, .recorder = &recorder});
  running = &tracker;
  tracker.start();
  while (!tracker.wait(1s)) {
  }
  if (!over.empty()) recorder.event({.event = "session_over", .who = over});  // as `close` with `over` writes it (control.cpp)
  return ended(recorder);
}

}  // namespace

int main(int argc, char** argv) {
  const std::vector<std::string> args(argv + 1, argv + argc);
  try {
    if (args.size() >= 9 && args[0] == "feed") return feed({args.begin() + 1, args.end()});
    if (args.size() == 5 && args[0] == "fill") return fill({args.begin() + 1, args.end()});
    if (args.size() >= 16 && args[0] == "path") return path({args.begin() + 1, args.end()});
  } catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
  }
  return 2;
}
