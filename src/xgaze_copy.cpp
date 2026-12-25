// xgaze-copy: after a session, its video to the lab's storage, and from here only once the copy was checked there.
#include <csignal>
#include <cstdio>
#include <exception>
#include <map>
#include <span>
#include <string>

#include "xgaze/copy.hpp"

namespace {

constexpr const char* kUsage =
    "xgaze-copy --from FOLDER --to FOLDER [--keep] [--threads N] [--session FOLDER]\n"
    "xgaze-copy --mark FOLDER\n"
    "\n"
    "--from     a recording's storage folder on this PC, or a session's, with its recordings in it: 1, 2, ...\n"
    "--to       its place on the lab's storage, made if it is not there\n"
    "--keep     copy and check, and remove nothing\n"
    "--threads  that pack and unpack; left out, half of what this PC has, 8 at most\n"
    "--session  the session's xeyes/ folder: DONE is written there once wl-xcon has said the session is over and every\n"
    "           recording of it is whole on the lab's storage, with the BLAKE3 sum of each file. Never written twice\n"
    "--mark     says, once, that this folder is the lab's storage. Do it while the storage is mounted: a drive that is not\n"
    "           mounted is an empty folder with the right name, and has no mark\n"
    "\n"
    "Each file is made smaller without loss and copied, read back from there, unpacked, and compared with the sum that was\n"
    "taken while it was recorded. Only then is the original removed. It may be stopped or killed at any time, and run again:\n"
    "docs/contracts/xeyes-files.md. While a session is being recorded on the same drive it does nothing.\n"
    "\n"
    "If one file of the session is of another version of the files, or damaged, or a folder or file of it cannot be read, here\n"
    "or on the lab's storage, nothing of the session is copied or removed, and it says which and what to do. So it is if\n"
    "--session is another session's folder. Without --session nobody looks at live.json.\n"
    "\n"
    "It ends with 0 if everything is on the lab's storage, checked (and, with --session, DONE is there); with 1 if anything\n"
    "stayed, or DONE could not be written yet, and it says why.\n";

double gb(std::uint64_t bytes) { return static_cast<double>(bytes) / 1e9; }
double seconds(std::int64_t ns) { return static_cast<double>(ns) / 1e9; }

int run(std::span<char*> args) {
  std::map<std::string, std::string> given;
  xgaze::CopyOptions options;
  for (std::size_t k = 1; k < args.size(); ++k) {
    const std::string name = args[k];
    if (name == "--keep") {
      options.keep = true;
    } else if ((name == "--from" || name == "--to" || name == "--mark" || name == "--threads" || name == "--session") && k + 1 < args.size()) {
      given[name] = args[++k];
    } else {
      std::fputs(kUsage, stderr);
      return 2;
    }
  }
  if (given.contains("--mark") && given.size() == 1 && !options.keep) {
    xgaze::mark_lab_storage(given["--mark"]);
    std::printf("%s is marked as the lab's storage\n", given["--mark"].c_str());
    return 0;
  }
  if (!given.contains("--from") || !given.contains("--to") || given.contains("--mark")) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  options.from = given["--from"], options.to = given["--to"];
  if (given.contains("--threads")) options.threads = std::stoi(given["--threads"]);
  if (given.contains("--session")) options.session = given["--session"];
  options.say = [](const std::string& line) {
    std::printf("%s\n", line.c_str());
    std::fflush(stdout);
  };
  std::signal(SIGXFSZ, SIG_IGN);  // a file that may grow no further is a storage that is full, and said so
  const xgaze::CopyCounts c = xgaze::copy_recordings(options);
  std::printf("checked %llu files, %.6f GB as %.6f GB; removed %llu here; kept %llu. Copying took %.3f s, checking %.3f s\n",
              static_cast<unsigned long long>(c.checked), gb(c.bytes), gb(c.stored_bytes), static_cast<unsigned long long>(c.removed),
              static_cast<unsigned long long>(c.kept), seconds(c.copying_ns), seconds(c.checking_ns));
  return c.kept > 0 || !c.stopped.empty() || !c.not_done.empty() ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(std::span(argv, static_cast<std::size_t>(argc)));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "xgaze-copy: nothing was copied and nothing removed: %s\n", e.what());
    return 1;
  }
}
