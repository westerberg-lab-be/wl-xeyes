#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace xeyes {

/// **What outlives a tracker that was killed**: memory that `xeyes-run` makes and each `xeyes-track` it starts shares with it.
/// No drive has a part in it, for a drive that stands still may be why the tracker had to go.
///
/// The tracker says in it that it lives and when its last sample went, and keeps there what the next one goes on with.
/// Nothing in it makes either program wait for the other.
class Kept {
 public:
  static constexpr std::size_t kMost = 64 * 1024;  ///< bytes of what is kept

  /// New and empty: `xeyes-run`'s. Throws `std::runtime_error`.
  static Kept made();
  /// The same one, in the tracker, by the descriptor it was given. Takes the descriptor over. Throws `std::runtime_error`.
  static Kept at(int fd);
  ~Kept();
  Kept(Kept&& other) noexcept;
  Kept(const Kept&) = delete;
  Kept& operator=(const Kept&) = delete;
  Kept& operator=(Kept&&) = delete;

  /// For the tracker that is started: it is closed in every other program.
  int fd() const noexcept { return fd_; }

  /// The tracker's to write, `xeyes-run`'s to read. Times are on `real_clock()`, which both programs share. 0: none yet.
  struct Signs {
    std::atomic<std::int64_t> alive_ns{0};  ///< its console's thread went round
    std::atomic<std::int64_t> sent_ns{0};   ///< its last sample was made, whether the cable took it or not
    std::atomic<std::uint64_t> pulse{0};    ///< that sample's
    std::atomic<std::uint32_t> port{0};     ///< where it answers, on this machine
    std::atomic<std::uint32_t> pictures{0};  ///< where its pictures come from
  };
  Signs& signs() const noexcept;

  /// `xeyes-run`'s to write while no tracker is there.
  struct Start {
    std::uint32_t restarts = 0;  ///< how many there were before this start
    std::string why = {};        ///< the last one's reason
    std::string who = {};        ///< who asked for it; empty: nobody did
    std::int64_t by = 0;         ///< `xeyes-run`'s process
  };
  /// Also clears `signs`, all but the pictures' port, which the next tracker takes again if it can.
  void starting(const Start& start) noexcept;
  Start start() const;

  /// Keeps this for the next tracker in place of what was kept. False, and nothing changed, if it is too long. **Killed in the
  /// middle of it, the one before is still there.** From one thread.
  bool keep(std::string_view text) noexcept;
  /// What was kept last; nothing if nothing was.
  std::optional<std::string> text() const;

  /// Why the tracker ends, if it can say so itself.
  void last_words(std::string_view words) noexcept;
  std::string last_words() const;

 private:
  struct Block;
  Kept(int fd, bool empty);
  int fd_;
  Block* block_;
};

}  // namespace xeyes
