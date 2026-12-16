#pragma once

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

#include "xeyes/record.hpp"

/// Who is at a recording now. **A lock that the system holds for a program, and lets go when the program is gone,
/// however it went**: a killed recorder leaves none behind, which no word in a file could promise.
///
/// A recorder shares the lock of its recording's storage folder, and of the storage root, from before the recording's
/// first file until after its last. Whoever copies a recording has its folder's lock alone.
namespace xeyes {

enum class Held { nobody, recorder, copier };

/// One try: whether the lock was had.
inline bool try_lock(int fd, int how) {
  while (flock(fd, how | LOCK_NB) != 0) {
    if (errno == EINTR) continue;
    if (errno == EWOULDBLOCK) return false;
    throw RecordError(std::string("this drive has no locks, so nobody can tell whether it is being recorded to: ") + std::strerror(errno));
  }
  return true;
}

/// Whoever asks holds the lock for a moment, and two may ask at once: so a recorder is believed only when it stays.
inline Held holder_of(int fd) {
  for (int k = 0; k < 4; ++k) {
    if (k > 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if (try_lock(fd, LOCK_EX)) {
      flock(fd, LOCK_UN);
      return Held::nobody;
    }
    if (!try_lock(fd, LOCK_SH)) return Held::copier;
    flock(fd, LOCK_UN);
  }
  return Held::recorder;
}

/// The recorder's. It waits for somebody who only asks, which is a moment.
inline Descriptor held_by_recorder(const std::filesystem::path& folder) {
  Descriptor out(::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!out) throw RecordError(folder.string() + ": " + std::strerror(errno));
  for (int k = 0; !try_lock(out.get(), LOCK_SH); ++k) {
    if (k == 200) throw RecordError(folder.string() + ": another program has it for itself");
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return Descriptor(out.release());
}

}  // namespace xeyes
