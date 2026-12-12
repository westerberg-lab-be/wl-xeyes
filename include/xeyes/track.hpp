#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "xeyes/camera.hpp"
#include "xeyes/clock.hpp"
#include "xeyes/finder.hpp"
#include "xeyes/live.hpp"
#include "xeyes/record.hpp"
#include "xeyes/send.hpp"
#include "xeyes/validity.hpp"

/// The path from two cameras to the cable: `xeyes-track` without its command line.
namespace xeyes {

/// One eye: where its images come from, and how it is found and judged.
struct TrackedEye {
  std::unique_ptr<Camera> camera;
  Settings find;
  Limits judge;
};

/// **Five threads** (the design, §4.2): each eye has one that receives and one that finds, and one pairs and
/// sends. A finder takes the **newest** image; one it passes over is counted late, and its pulse has no
/// measurement of that eye. Nothing allocates, locks or writes from the first image on: files are the recorder's,
/// which has threads of its own.
///
/// **A sample's time** is the middle of its exposure on the rig's clock, with its error, once the rig has answered
/// (`Options::rig_time`) and the camera's way here is stated (`CameraFacts::image_delay`); and is promised, flag bit 1,
/// only while both hold. Otherwise it is the time of arrival, labeled so: bit 2, error unknown. It never runs
/// backward within a run, and a clock that turns out to be another by more than half a second starts a new run.
/// `docs/contracts/time-messages.md` has the rules.
class Tracker {
 public:
  struct Options {
    /// **In step**, for simulation: an eye's next image is asked for only once the sample its last one
    /// belongs to has been sent. So no image is passed over, time is only what the images say, and the same
    /// images give the same samples however slow the machine. An eye whose camera neither sends nor ends is
    /// waited for.
    bool in_step = false;
    /// What cameras made by the caller also wait on.
    Clock& clock = real_clock();
    /// What is known of the rig's clock: `RigClock::map()`. The tracker is its one reader, and it outlives the
    /// tracker. Without it every time is this PC's, at arrival.
    NewestMap* rig_time = nullptr;
    /// Called by a finding thread before each image, with whose it is. For tests: to hold a finder, or to count.
    std::function<void(Eye, std::uint64_t pulse)> before_finding = nullptr;
    /// And once that image is found and judged. For measuring (`xeyes-measure`).
    std::function<void(const ImageHeader&)> after_finding = nullptr;
    /// Where the session is written. It must outlive the tracker, and is closed after it. None: nothing is.
    Recorder* recorder = nullptr;
  };
  struct EyeCounts {
    std::uint64_t images = 0;
    std::uint64_t late = 0;      ///< images that were in no sample: passed over, or measured too late
    std::uint64_t repeated = 0;  ///< images left out because their pulse was the last one's
  };
  struct Counts {
    std::array<EyeCounts, 2> eyes;  ///< left, right
    Sender::Counts send;
    std::uint64_t new_runs = 0;  ///< times the pulse count started over
    std::uint64_t new_times = 0;  ///< times the rig's clock turned out to be another: a new run as well
    std::uint64_t untrusted = 0;  ///< samples sent whose time is no promise
    std::uint64_t apart = 0;      ///< samples whose two cameras put one exposure at two times: an `image_delay` is wrong
  };

  /// `run` is the first run number; each time the pulse count starts over there is another. Throws
  /// `std::invalid_argument` for settings that cannot be used, or two cameras at different rates.
  Tracker(TrackedEye left, TrackedEye right, std::unique_ptr<Sender> sender, std::uint32_t run, Options options);
  /// Stops, and waits for the threads.
  ~Tracker();
  Tracker(const Tracker&) = delete;
  Tracker& operator=(const Tracker&) = delete;

  /// Opens and arms both cameras and starts the threads. Once. Throws `CameraError`.
  void start();
  /// Asks for the end. It comes within a tenth of a second.
  void stop() noexcept;
  /// Waits, at most so long, for both cameras' last samples to be sent. Whether they have been.
  bool wait(std::chrono::nanoseconds longest) noexcept;

  Counts counts() const noexcept;
  /// Why that eye's images ended; nothing while they come.
  std::optional<std::string> over(Eye eye) const;
  /// Whether that eye's camera was lost, rather than at its end.
  bool lost(Eye eye) const noexcept;

 private:
  struct Path;
  std::unique_ptr<Path> path_;
};

}  // namespace xeyes
