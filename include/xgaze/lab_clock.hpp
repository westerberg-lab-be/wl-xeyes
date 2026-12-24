#pragma once

#include <cstdint>
#include <functional>
#include <optional>

#include "xgaze/clock.hpp"
#include "xgaze/live.hpp"

/// This PC's calendar clock, by which a session finds its place among other recordings.
namespace xgaze {

/// A moment on the lab's clock: ns since 1970, UTC. 0: not known.
struct LabTime {
  std::int64_t ns = 0;
  std::uint32_t error_ns = live::kErrorUnknown;
};
/// The lab's time of a moment on the program's clock.
using LabClock = std::function<LabTime(std::int64_t)>;
/// By this PC's own calendar clock, whose error nobody states yet. For a clock a test
/// moves: as if it had started at the calendar's time of this call.
LabClock lab_time(const Clock& clock);

/// How that clock stands, in the words of whoever keeps it. **What nobody can tell is "unknown", and never fine.**
struct LabClockState {
  enum class Is : std::uint8_t { unknown, synchronized, not_synchronized } is = Is::unknown;
  std::optional<std::int64_t> offset_ns = std::nullopt;  ///< what it still has to be moved by, forward positive
  std::optional<std::int64_t> error_ns = std::nullopt;   ///< how far off it may be: an estimate
  std::optional<std::int64_t> most_ns = std::nullopt;    ///< and at most
};
/// As the system has it now. On Linux by the kernel's own count, which the time service keeps (adjtimex(2)); elsewhere unknown.
/// It asks no other program, and never waits.
LabClockState lab_clock_state() noexcept;

}  // namespace xgaze
