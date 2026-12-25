#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "xcore/camera.hpp"

/// One time for two PCs. `docs/contracts/time-messages.md` has the messages, the method, and **what the stated
/// error promises and on what**. Times are whole ns; "ours" is this PC's monotonic clock, "the rig's" the
/// clock wl-xcon passes to its tracker's `poll(at)`.
namespace xcore {

/// An error, ± ns, that nobody can give.
inline constexpr std::int64_t kNoError = std::numeric_limits<std::int64_t>::max();
/// No clock says this or more, 73 years; so the difference of two times always fits. A camera's no more than ours (`knows_time`).
inline constexpr std::int64_t kNoClock = kNoCameraTimeFrom;

// The messages ---------------------------------------------------------------------------------------

/// A question, with `received` and `answered` 0, or the answer to it: the same with both filled in.
struct TimeMessage {
  static constexpr std::size_t kBytes = 32;
  std::uint32_t sequence = 0;
  std::int64_t sent = 0;      ///< ours, as the question left
  std::int64_t received = 0;  ///< the rig's, as it came in there
  std::int64_t answered = 0;  ///< the rig's, as the answer left

  bool operator==(const TimeMessage&) const = default;
};
std::array<std::byte, TimeMessage::kBytes> pack(const TimeMessage& message) noexcept;
/// Nothing if `data` is not one.
std::optional<TimeMessage> unpack_time(std::span<const std::byte> data) noexcept;

// The rig's clock ------------------------------------------------------------------------------------

struct RigTime {
  std::int64_t ns = 0;              ///< on the rig's clock; ours while nothing is known of it
  std::int64_t error_ns = kNoError;  ///< ±. A promise only while `trusted`
  bool trusted = false;
};

/// Our time to the rig's, as the last exchanges have it. Plain numbers: copy it to whoever needs it.
class TimeMap {
 public:
  RigTime at(std::int64_t ours) const noexcept;
  /// Whether the rig has ever answered.
  bool known() const noexcept { return known_; }

 private:
  friend class ClockPair;
  bool known_ = false;
  bool enough_ = false;         // answers that agree, to be trusted
  std::int64_t newest_ = 0;     // when the last answer came, ours
  std::int64_t apart_ = 0;      // the rig's clock less ours, to within what the doubles below say
  std::int64_t middle_at_ = 0;  // the best guess: `middle_` at that time, and changing by `rate_`
  double middle_ = 0, rate_ = 0;
  // One exchange that cannot lie: at the first time the clocks were no more than `most_` apart, at the second
  // no less than `least_`; and the rate at which that changes is between the last two.
  std::int64_t most_at_ = 0, least_at_ = 0;
  double most_ = 0, least_ = 0;
  double slowest_ = 0, fastest_ = 0;
};

/// **The rig's clock by question and answer.** Offset and rate are fitted to the quickest of the exchanges in the
/// last `keep_s`. The error reaches both ends of what one exchange of the last second proves by itself, whatever each
/// direction took, so it is never less than half the quickest round trip. Answers that cannot all be true
/// mean that a clock was set or ran off: all that came before is dropped, and nothing is trusted until enough
/// agree again. One thread at a time; nothing allocates once built.
class ClockPair {
 public:
  /// Silent for longer than this, the rig's clock is not trusted.
  static constexpr std::int64_t kSilentNs = 2'000'000'000;
  /// Answers that agree, before any is trusted: a second of them at first, and three once some did not agree.
  static constexpr std::size_t kEnough = 10, kEnoughAgain = 30;
  /// The exchange the error reaches around is no older than this when the last came.
  static constexpr std::int64_t kRecentNs = 1'000'000'000;
  /// The two clocks' rates differ by no more than this: past it, one is no clock. 500 parts per million.
  static constexpr double kFastest = 500e-6;
  /// The difference changes by no more than this in 10 s. 20 parts per million.
  static constexpr double kWander = 20e-6;

  explicit ClockPair(double keep_s = 10, double best = 0.1);

  enum class Offer : std::uint8_t {
    taken,
    refused,    ///< four times that no exchange can have
    disagrees,  ///< taken, and all before it dropped
  };
  /// One exchange: sent and come back on our clock (`t0`, `t3`), received and answered on the rig's.
  Offer offer(std::int64_t t0, std::int64_t t1, std::int64_t t2, std::int64_t t3) noexcept;

  RigTime rig_time(std::int64_t ours) const noexcept { return map_.at(ours); }
  const TimeMap& map() const noexcept { return map_; }

 private:
  struct Exchange {
    std::int64_t t0, t3;
    double most, least;  // the rig's clock less ours, less `apart_`: no more at t0, no less at t3
    double took() const noexcept { return most - least; }
  };
  bool rates() noexcept;  // sets slowest_ and fastest_; false if no pair of clocks could give these answers
  void fit() noexcept;

  const std::int64_t keep_ns_;
  const double best_;
  std::vector<Exchange> kept_;     // oldest first
  std::vector<std::size_t> quick_;  // room to sort them in
  double slowest_ = -kFastest, fastest_ = kFastest;
  std::size_t enough_ = kEnough;
  TimeMap map_;
};

/// An answer to one of our questions, with what was made of it: all there is to find the rig's clock by, then or years
/// later.
struct TimeExchange {
  std::uint32_t sequence = 0;
  std::int64_t sent = 0, received = 0, answered = 0, came = 0;  ///< ours, the rig's, the rig's, ours
  ClockPair::Offer offer = ClockPair::Offer::taken;
};

/// The questions out, and which answers are to be believed. No socket, clock or thread of its own.
class TimeAsker {
 public:
  /// `first`: the first question's number, drawn at random, so that a program before us is not heard.
  explicit TimeAsker(std::uint32_t first) noexcept : next_(first) {}

  struct Counts {
    std::uint64_t asked = 0;
    std::uint64_t answered = 0;
    std::uint64_t refused = 0;    ///< no answer to a question of ours not yet answered, or one that cannot be
    std::uint64_t disagreed = 0;  ///< answers that showed a clock to have been set
  };

  std::array<std::byte, TimeMessage::kBytes> ask(std::int64_t now) noexcept;
  /// Whether it was taken. An answer is, once, and beside its own question's time, however many were asked since.
  bool answer(std::span<const std::byte> data, std::int64_t now) noexcept;

  /// What the last `answer` was given, if it answered a question of ours.
  const std::optional<TimeExchange>& exchange() const noexcept { return exchange_; }

  const ClockPair& clocks() const noexcept { return clocks_; }
  const Counts& counts() const noexcept { return counts_; }

 private:
  struct Question {
    std::uint32_t sequence = 0;
    std::int64_t sent = 0;
    bool open = false;
  };
  std::uint32_t next_;
  std::array<Question, 64> asked_{};  // 6 s of them
  ClockPair clocks_;
  Counts counts_;
  std::optional<TimeExchange> exchange_;
};

/// The newest map, from the thread that keeps it to one other that reads it. Neither waits for the other.
class NewestMap {
 public:
  void give(const TimeMap& map) noexcept;
  /// Good until the next call. One that knows nothing, before the first.
  const TimeMap& take() noexcept;

 private:
  static constexpr std::uint8_t kFresh = 4, kWhich = 3;
  std::array<TimeMap, 3> maps_{};
  std::uint8_t giving_ = 0, reading_ = 1;
  std::atomic<std::uint8_t> between_{2};
};

/// **Asks the rig the time, ten times a second, on a thread of its own.** Nothing waits for it.
class RigClock {
 public:
  /// Of whoever answers at `address`, "HOST:PORT", by UDP. Throws `std::invalid_argument` for one it cannot use.
  /// `each` is given every exchange as it ends, on the asking thread: for the files (`Recorder::exchange`). It may not
  /// wait.
  explicit RigClock(const std::string& address, std::function<void(const TimeExchange&)> each = nullptr);
  ~RigClock();
  RigClock(const RigClock&) = delete;
  RigClock& operator=(const RigClock&) = delete;

  void start();
  /// Within a tenth of a second.
  void stop() noexcept;

  /// For one reader: `Tracker::Options::rig_time`.
  NewestMap& map() noexcept;
  /// From any thread.
  TimeAsker::Counts counts() const noexcept;

 private:
  struct Asking;
  std::unique_ptr<Asking> asking_;
};

// A camera's clock -----------------------------------------------------------------------------------

/// The middle of an exposure that began then and lasted so long.
constexpr std::int64_t middle_of(std::int64_t start_ns, std::uint32_t exposure_ns) noexcept {
  return start_ns + exposure_ns / 2;
}

/// **A camera's clock to this PC's, by the quickest arrivals.** An image's way here takes a time the arrivals
/// cannot show by themselves: how long the quickest takes must be measured on the bench and stated
/// (`CameraFacts::image_delay`). With none, or before half a second of images, it gives nothing. One thread at a
/// time; nothing allocates.
class CameraClock {
 public:
  explicit CameraClock(std::optional<ImageDelay> delay) noexcept : delay_(delay) {}

  /// Why it forgot what it knew of the camera's clock, at one image.
  enum class Forgot : std::uint8_t {
    nothing,    ///< it did not
    went_back,  ///< the camera's time ran backward
    silent,     ///< no image for longer than `ClockPair::kSilentNs` by the camera's clock, so its rate is anyone's guess
    early,      ///< the image came sooner than any image can: the camera's clock was set
    late,       ///< its images came later than its clock allows, for half a second together: it was set, or ran off
  };
  /// An image that came, measured or not, in order. Whether this image made it forget, and why (`camera_clock_set` in the files).
  Forgot image(std::int64_t camera_ns, std::uint32_t exposure_ns, std::int64_t arrived_ns) noexcept;

  struct Middle {
    std::int64_t ns;        ///< ours
    std::int64_t error_ns;  ///< ±
  };
  std::optional<Middle> middle(std::int64_t camera_ns, std::uint32_t exposure_ns) const noexcept;

  /// Times the camera's clock was found set, or its images late for half a second together.
  std::uint64_t started_over() const noexcept { return started_over_; }

 private:
  static constexpr std::int64_t kGroupNs = 100'000'000;
  static constexpr std::size_t kGroups = 100, kWindow = 5;  // 10 s kept; the quickest is looked for in 0.5 s
  struct Group {
    std::int64_t from = 0, at = 0;  // the camera's time at its first image, and at its quickest
    double late = 0;                // our arrival less the end of that exposure by the camera, less `apart_`
  };
  struct Line {
    std::int64_t at = 0, from = 0;  // the quickest image of a window, and the window's start
    double late = 0;                // the quickest's, at `at`
  };
  const Group& group(std::size_t age) const noexcept { return groups_[(end_ - 1 - age) % kGroups]; }
  Line quickest(std::size_t newest, double rate) const noexcept;
  void close() noexcept;
  void forget(Forgot why) noexcept;
  Middle offset(std::int64_t camera_ns) const noexcept;  // our clock less the camera's, less `apart_`

  const std::optional<ImageDelay> delay_;
  std::array<Group, kGroups> groups_{};
  std::size_t end_ = 0, count_ = 0;
  std::optional<Group> open_;
  std::int64_t apart_ = 0, last_ = 0;
  double rate_ = 0, rate_error_ = ClockPair::kFastest;
  Line line_;
  bool known_ = false;
  Forgot forgot_ = Forgot::nothing;  // at the image being taken
  std::uint64_t started_over_ = 0;
};

// What goes on the cable -----------------------------------------------------------------------------

/// **Keeps the times sent going forward, each at least 1 ns after the one before** (joining refuses a time that repeats). A map
/// that is corrected back is followed by going at half speed until the true time has caught up, with the lead added to the
/// error. A change of more than half a second either way is another time altogether, and starts a new run.
class Onward {
 public:
  /// Where joining's rules take a clock for set anew, too (`wl_xgaze/join.py`, `CLOCK_SET_S`).
  static constexpr std::int64_t kAnotherNs = 500'000'000;
  struct Given {
    std::int64_t ns;
    std::int64_t ahead_ns;  ///< of the time that was asked for
    bool another;           ///< nothing before it is on this time
  };
  /// `wanted` at our time `ours`, on one clock of ours only.
  Given next(std::int64_t ours, std::int64_t wanted) noexcept { return next(ours, wanted, ours, false); }
  /// `wanted` for a pulse at `ours`: its exposure's middle where that is known (`exposed`), or else the moment it `arrived`, which
  /// is given always. **A middle and an arrival are not comparable**: an image comes half its exposure and the camera's delay after
  /// its middle, 1.7 ms at 1000/s with a delay of 1.2 ms. So the time from one pulse to the next is counted on `ours` while two
  /// pulses are of one kind, and on their arrivals where the kind changes.
  Given next(std::int64_t ours, std::int64_t wanted, std::int64_t arrived, bool exposed) noexcept;

 private:
  std::optional<std::int64_t> ours_;
  std::int64_t arrived_ = 0, given_ = 0;
  bool exposed_ = false;
};

}  // namespace xcore
