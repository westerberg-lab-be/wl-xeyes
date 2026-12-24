// xgaze-retrack: a recording read again after it ended, by the same finder, with its own settings or better ones.
#include <csignal>
#include <cstdio>
#include <exception>
#include <span>
#include <string>
#include <vector>

#include "xgaze/record_again.hpp"

namespace {

constexpr const char* kUsage =
    "xgaze-retrack SESSION STORAGE [--settings FILE]\n"
    "\n"
    "SESSION     one recording's folder of measurements\n"
    "STORAGE     the same recording's folder of video and patches: here, or its copy on the lab's storage\n"
    "--settings  a settings file, as xgaze-track takes it. Left out: the settings the recording was made with\n"
    "\n"
    "Every image is read again from the video, and from the pixels kept around P1 and P4 where no video was. The result goes to\n"
    "STORAGE/improved/1/, or 2, 3, ...: each time a new one. Nothing that was recorded is ever changed:\n"
    "docs/contracts/improved.md.\n"
    "\n"
    "It ends with 0 once the result is whole. Otherwise it says why, and leaves at most a folder named N.part, which is no result.\n";

int run(std::span<char*> args) {
  xgaze::RetrackOptions options;
  std::vector<std::string> folders;
  for (std::size_t k = 1; k < args.size(); ++k) {
    const std::string one = args[k];
    if (one == "--settings" && k + 1 < args.size() && options.settings.empty()) {
      options.settings = args[++k];
    } else if (one.empty() || one[0] == '-') {
      folders.clear();
      break;
    } else {
      folders.push_back(one);
    }
  }
  if (folders.size() != 2) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  options.session = folders[0], options.storage = folders[1];
  options.say = [](const std::string& line) {
    std::printf("%s\n", line.c_str());
    std::fflush(stdout);
  };
  std::signal(SIGXFSZ, SIG_IGN);  // a file that may grow no further is a drive that is full, and said so
  const xgaze::RetrackCounts c = xgaze::read_again(options);
  for (std::size_t k = 0; k < 2; ++k) {
    const auto& eye = c.eyes[k];
    std::printf("%s eye: of %llu images, %llu read from video, %llu from patches, %llu not kept; %llu images of the video belong to no row\n",
                k == 0 ? "left" : "right", static_cast<unsigned long long>(eye.came), static_cast<unsigned long long>(eye.video),
                static_cast<unsigned long long>(eye.patches), static_cast<unsigned long long>(eye.nothing),
                static_cast<unsigned long long>(eye.no_row));
  }
  std::printf("%llu rows in %s\n", static_cast<unsigned long long>(c.rows), c.folder.c_str());
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(std::span(argv, static_cast<std::size_t>(argc)));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "xgaze-retrack: no result: %s\n", e.what());
    return 1;
  }
}
