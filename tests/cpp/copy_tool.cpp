// Stands between xgaze-copy and the system for tests/test_copy.py: each call that changes a drive is counted and noted,
// and at the one the test names something goes wrong. xgaze-copy itself is built in unchanged.
//
//   XGAZE_TRACE=FILE  a line for each call: its number, its name, and the file
//   XGAZE_AT=N        the call before which it happens; XGAZE_DO says what:
//     kill                  the program is gone
//     half                  half of what is being written is, and the program is gone
//     flip                  one bit of what is being written is another by the time it lies there
//     full                  from here on no write has room
//     swap                  XGAZE_ONE is taken away, and XGAZE_OTHER comes in under its name (a storage that went and came back)
//     touch                 one byte of XGAZE_ONE is changed, and its times are set back
//     misread               the first time XGAZE_ONE is read, one bit comes wrong; at no call in particular
//     unread                XGAZE_ONE cannot be read, as when a network storage stumbles; at no call in particular
//     lock                  the folder XGAZE_ONE is being recorded to from now on
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#ifndef __THROW
#define __THROW
#endif

namespace {

std::string word(const char* name) {
  const char* const is = std::getenv(name);
  return is ? is : "";
}

template <class F>
F real(const char* name) {
  return reinterpret_cast<F>(dlsym(RTLD_NEXT, name));
}
using Write = ssize_t (*)(int, const void*, size_t);

std::string path_of(int fd) {
  std::string path(PATH_MAX, '\0');
#ifdef __linux__
  const ssize_t size = readlink(("/proc/self/fd/" + std::to_string(fd)).c_str(), path.data(), path.size());
  path.resize(size > 0 ? static_cast<std::size_t>(size) : 0);
#else
  if (fcntl(fd, F_GETPATH, path.data()) != 0) return "";
  path.resize(path.find('\0'));
#endif
  return path;
}

bool full = false;

/// Whether this call is the one, and it is to go wrong in a way of its own; the rest is done here.
bool now(const char* call, const std::string& file, const char* own = "") {
  static int count = 0;
  static const std::string trace = word("XGAZE_TRACE"), todo = word("XGAZE_DO"), one = word("XGAZE_ONE"), other = word("XGAZE_OTHER");
  static const int at = std::atoi(word("XGAZE_AT").c_str());
  ++count;
  if (!trace.empty()) {
    const int fd = open(trace.c_str(), O_CREAT | O_APPEND | O_WRONLY, 0644);
    const std::string line = std::to_string(count) + " " + call + " " + file + "\n";
    real<Write>("write")(fd, line.data(), line.size());
    close(fd);
  }
  if (count != at) return false;
  if (todo == "kill") std::raise(SIGKILL);
  if (todo == "full") full = true;
  if (todo == "swap" && (std::rename(one.c_str(), (one + ".gone").c_str()) != 0 || std::rename(other.c_str(), one.c_str()) != 0)) std::abort();
  if (todo == "touch") {
    struct stat is;
    const int fd = open(one.c_str(), O_RDWR);
    if (fd >= 0 && fstat(fd, &is) == 0) {
      char byte = 0;
      if (pread(fd, &byte, 1, is.st_size - 1) != 1) std::abort();
      byte = static_cast<char>(byte ^ 1);
      if (pwrite(fd, &byte, 1, is.st_size - 1) != 1) std::abort();
#ifdef __linux__
      const timespec times[2] = {is.st_atim, is.st_mtim};
#else
      const timespec times[2] = {is.st_atimespec, is.st_mtimespec};
#endif
      futimens(fd, times);
      close(fd);
    }
  }
  if (todo == "lock" && flock(open(one.c_str(), O_RDONLY), LOCK_SH | LOCK_NB) != 0) std::abort();
  return todo == own;
}

}  // namespace

extern "C" {

ssize_t write(int fd, const void* data, size_t size) {
  struct stat is;
  if (fstat(fd, &is) != 0 || !S_ISREG(is.st_mode) || fd <= 2) return real<Write>("write")(fd, data, size);
  const std::string todo = word("XGAZE_DO"), path = path_of(fd);
  if (now("write", path, todo == "half" ? "half" : "flip")) {
    if (todo == "half") {
      real<Write>("write")(fd, data, size / 2);
      std::raise(SIGKILL);
    }
    std::vector<char> other(static_cast<const char*>(data), static_cast<const char*>(data) + size);
    other[size / 2] = static_cast<char>(other[size / 2] ^ 4);
    return real<Write>("write")(fd, other.data(), size);
  }
  if (full) {
    errno = ENOSPC;
    return -1;
  }
  return real<Write>("write")(fd, data, size);
}

ssize_t read(int fd, void* data, size_t size) {
  static const bool unread = word("XGAZE_DO") == "unread";
  if (unread && path_of(fd) == word("XGAZE_ONE")) {
    errno = EIO;
    return -1;
  }
  const ssize_t got = real<ssize_t (*)(int, void*, size_t)>("read")(fd, data, size);
  static bool done = word("XGAZE_DO") != "misread";
  if (!done && got > 0 && path_of(fd) == word("XGAZE_ONE")) {
    done = true;
    static_cast<char*>(data)[got / 2] = static_cast<char>(static_cast<char*>(data)[got / 2] ^ 4);
  }
  return got;
}

int fsync(int fd) {
  now("fsync", path_of(fd));
  return real<int (*)(int)>("fsync")(fd);
}

int mkdirat(int fd, const char* name, mode_t mode) __THROW {
  now("mkdirat", path_of(fd) + "/" + name);
  return real<int (*)(int, const char*, mode_t)>("mkdirat")(fd, name, mode);
}

int renameat(int fd, const char* from, int to_fd, const char* to) __THROW {
  now("renameat", path_of(to_fd) + "/" + to);
  return real<int (*)(int, const char*, int, const char*)>("renameat")(fd, from, to_fd, to);
}

int unlinkat(int fd, const char* name, int flags) __THROW {
  now("unlinkat", path_of(fd) + "/" + name);
  return real<int (*)(int, const char*, int)>("unlinkat")(fd, name, flags);
}
}
