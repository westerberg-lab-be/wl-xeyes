#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "xgaze/clock.hpp"
#include "xgaze/eye_box.hpp"
#include "xgaze/lamp.hpp"
#include "xgaze/motors.hpp"
#include "xgaze/record.hpp"
#include "xgaze/setup.hpp"
#include "xgaze/track.hpp"

/// The console's commands and their answers, by `docs/contracts/control.md`.
namespace xgaze {

class Kept;

/// **Runs the tracker and answers the console.** All of it on the one thread that calls it: it owns the tracker, the
/// recording and the settings, and nothing else touches them. Between it and the path's threads are only `Tracker`'s own
/// calls, which wait for nobody, so **no command, good or bad, can make a sample late.**
///
/// Every request has an answer, and a "no" has its reason in words. What is refused has changed nothing.
class Control {
 public:
  struct Parts {
    /// The cameras, and the settings they start with.
    Setup setup = {};
    /// Makes a tracker, not started yet, for a setup: called at the start and whenever the speed changes. What it
    /// throws is the answer. The options are ready: the recorder and `look` in them are `Control`'s.
    std::function<std::unique_ptr<Tracker>(const Setup&, Tracker::Options)> make = nullptr;
    Tracker::Options options = {};
    RigClock* rig = nullptr;  ///< started and stopped by the caller; must outlive this
    Lamp* lamp = nullptr;     ///< none: `NoLamp`
    Motors* motors = nullptr;
    EyeBox* box = nullptr;    ///< none: nothing is known of it. Must outlive this, and every recording
    std::string storage_name = {}, storage_root = {};  ///< where video goes (`Places`); empty: no session can be opened
    /// Where it listens and publishes, "tcp://HOST:PORT"; port 0 takes one that is free. Empty: no port is opened, and
    /// requests come through `answer` alone.
    std::string address = {}, pictures = "tcp://127.0.0.1:0";
    double pictures_per_second = 5;
    RecordLimits limits = {};
    /// Recorded from the first image on, as if opened then: for a session asked for on the command line.
    std::optional<Places> record = std::nullopt;
    Keep keep = Keep::full;
    double look_s = 5;          ///< of images, for a suggestion or a check
    double automatic_every_s = 60;  ///< from one automatic look to the next
    double window_s = 10;       ///< over which lost samples are counted
    /// Shared with `xgaze-run`, if that started this program: here it says that it lives, keeps what a restart goes on with, and
    /// finds what the one before kept. Must outlive this. None: nothing is kept, and nothing taken up.
    Kept* kept = nullptr;
    /// The camera back ends from elsewhere that this program was built with, each its name and its commit: `facts` says them, if any.
    std::vector<std::pair<std::string, std::string>> back_ends = {};
    /// By which of them each eye's camera is read, the left's first, in words: added to what a recording says of how it was asked
    /// (`CameraReport::read`). Empty: by none.
    std::array<std::string, 2> read_by = {};
    double drive_s = 5;         ///< for which the drive that video goes to may owe an answer before that is said
  };

  /// Starts the tracker. Throws `CameraError`, `RecordError` or `std::invalid_argument`.
  explicit Control(Parts parts);
  /// Ends the recording, if there is one, and the tracker.
  ~Control();
  Control(const Control&) = delete;
  Control& operator=(const Control&) = delete;

  /// Answers what comes, for so long.
  void serve(std::chrono::milliseconds longest);
  /// One request's answer, both msgpack. Never throws, whatever the bytes.
  std::vector<std::uint8_t> answer(std::span<const std::uint8_t> request) noexcept;

  Tracker& tracker() noexcept;
  /// The recording now open, if any.
  const Recorder* recorder() const noexcept;
  /// How many recordings have been begun, to tell one from the next.
  std::uint64_t recordings() const noexcept;
  /// Stops the tracker and closes the recording, and waits for both. False if a recording did not end in order.
  bool end();

  /// An exchange of times, for the recording now open if there is one. From the thread that asks the rig: what
  /// `RigClock` calls.
  void exchange(const TimeExchange& exchange) noexcept;

  /// Where it listens, with the port it has.
  std::string address() const;

 private:
  struct Work;
  std::unique_ptr<Work> work_;
};

}  // namespace xgaze
