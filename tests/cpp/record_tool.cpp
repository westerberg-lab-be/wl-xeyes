// The recorder for tests/test_files.py and tools/make_golden_session.py: driven line by line, or through the
// whole path with the video stopped early.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "feed.hpp"
#include "xeyes/record.hpp"
#include "xeyes/track.hpp"

namespace {

using namespace std::chrono_literals;
using namespace xeyes;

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

/// feed SESSION NAME ROOT UNDER full|condensed RATE WIDE HIGH [MINUTE_S]: a line of input is a pulse, "PULSE LEFT RIGHT"
/// with a letter for each eye (feed.hpp), or a word for the recorder.
int feed(const std::vector<std::string>& a) {
  const double rate = std::stod(a[5]);
  RecordLimits limits;
  if (a.size() > 8) limits.minute_s = std::stod(a[8]);
  SteppedClock clock(1'000'000'000);
  Recorder recorder({a[0], a[1], a[2], a[3]}, plain_setup(rate, std::stoi(a[6]), std::stoi(a[7])),
                    a[4] == "condensed" ? Keep::condensed : Keep::full, limits, clock);
  Feed to(recorder, clock, rate, std::stoi(a[6]), std::stoi(a[7]));
  std::string line;
  while (std::getline(std::cin, line)) {
    while (recorder.behind()) std::this_thread::sleep_for(1ms);
    std::istringstream in(line);
    std::string word, left, right, third;
    in >> word >> left >> right;
    if (word == "run") to.run = static_cast<std::uint32_t>(std::stoul(left));
    else if (word == "stray") to.stray(left == "right" ? Eye::right : Eye::left, std::stoull(right));
    else if (word == "settled") to.settled(a[0]);
    else if (word == "condense") recorder.condense("a test");
    else if (word == "keep_all") recorder.keep_all("a test");
    else if (word == "stop_video") recorder.stop_video("a test");
    else if (word == "stop_patches") recorder.stop_patches("a test");
    else if (word == "setting") recorder.setting(left, Eye::right, right, "[1.5, 2]", "a test", 7);
    else if (word == "event") recorder.event({.event = left, .why = right, .value = 2.5, .eye = Eye::left, .pulse = 9});
    else to.pulse(std::stoull(word), left[0], right[0]);
  }
  return ended(recorder);
}

/// path LEFT RIGHT SETTINGS SESSION NAME ROOT UNDER VIDEO PATCHES: two videos in step through the tracker, as their
/// records say, with video kept of the first VIDEO pulses and patches of the first PATCHES.
int path(const std::vector<std::string>& a) {
  const Setup setup = load_setup(a[2]);
  SteppedClock clock(1'000'000'000);
  Recorder recorder({a[3], a[4], a[5], a[6]}, setup, Keep::full, {}, clock);
  const std::uint64_t video = std::stoull(a[7]), patches = std::stoull(a[8]);
  std::array<TrackedEye, 2> eyes;
  for (std::size_t k = 0; k < 2; ++k) {
    const auto& one = setup.eyes[k];
    eyes[k] = {std::make_unique<FileCamera>(a[k], false, one.camera, clock), one.find, one.judge};
  }
  live::Message header;
  header.setup = setup.setup, header.settings = setup.number;
  std::uint64_t first = 0;
  const auto before = [&](Eye eye, std::uint64_t pulse) {
    if (eye == Eye::right) return;
    if (first == 0) first = pulse;
    if (pulse != first + video && pulse != first + patches) return;
    if (pulse == first + video) recorder.stop_video("shortened, to keep the example small");
    if (pulse == first + patches) recorder.stop_patches("shortened, to keep the example small");
    // The next image comes when this one is found, so nothing runs ahead while the word gets there.
    const char* const name = pulse == first + video ? "video_stopped" : "patches_stopped";
    for (std::string text; text.find(name) == std::string::npos;) {
      std::this_thread::sleep_for(1ms);
      std::ifstream in(a[3] + "/events.jsonl");
      text.assign(std::istreambuf_iterator<char>(in), {});
    }
  };
  // Nobody listens at the port of nothing: what is sent is of no interest here.
  Tracker tracker(std::move(eyes[0]), std::move(eyes[1]), std::make_unique<Sender>("127.0.0.1:9", header), 1,
                  {.in_step = true, .clock = clock, .before_finding = before, .recorder = &recorder});
  tracker.start();
  while (!tracker.wait(1s)) {
  }
  return ended(recorder);
}

}  // namespace

int main(int argc, char** argv) {
  const std::vector<std::string> args(argv + 1, argv + argc);
  try {
    if (args.size() >= 9 && args[0] == "feed") return feed({args.begin() + 1, args.end()});
    if (args.size() == 10 && args[0] == "path") return path({args.begin() + 1, args.end()});
  } catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
  }
  return 2;
}
