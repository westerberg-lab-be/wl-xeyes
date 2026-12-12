#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "path.hpp"

namespace xeyes {

/// **The drive that video goes to, whether a session is recorded or not**: what still fits there, and how many files wait to be
/// copied from it. A thread of its own looks. A drive that stands still keeps that thread, and nobody who asks here.
class StorageWatch {
 public:
  struct Options {
    std::string root;
    double look_s = 1;  ///< how often; the files are counted every tenth time, and when a recording begins or ends
    std::function<std::optional<std::uint64_t>(const std::string&)> free_bytes = nullptr;  ///< `room_in`, unless a test says
    std::function<void()> at_thread_start = nullptr;
  };
  struct Seen {
    bool looked = false;                     ///< once at least
    std::optional<std::uint64_t> free_bytes;  ///< nothing, though it was looked for: the folder is not there
    std::optional<std::uint64_t> waiting;     ///< files (`waiting_to_be_copied`)
    double quiet_s = 0;                       ///< how long the drive has owed an answer
  };

  explicit StorageWatch(Options options);
  /// Waits for the look under way, however long the drive takes.
  ~StorageWatch();

  /// As it was last seen. Never waits for the drive.
  Seen seen() const;
  /// Whether the drive answers now, or within this time.
  bool answers(std::chrono::milliseconds longest);
  /// The folder under the root that is recorded to from now on, whose files do not wait yet. Empty: none.
  void recording_to(const std::string& folder);

 private:
  struct Over {};
  void run();
  void look();
  void count();

  const Options options_;
  mutable std::mutex mutex_;  // never held while the drive is asked
  Seen seen_;
  std::string recorded_;
  std::uint64_t changes_ = 0;  // of `recorded_`
  std::uint64_t counted_ = ~std::uint64_t{0};  // the change that the last count knew of
  int looks_since_ = 0;

  std::atomic<std::int64_t> asked_at_ns_{0};  // since when the drive owes an answer; 0: it owes none
  std::atomic<std::uint64_t> looks_{0};
  std::atomic<bool> hurry_{false}, over_{false};
  Wake wake_;
  std::thread thread_;
};

}  // namespace xeyes
