#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include "xgaze/camera.hpp"
#include "xgaze/clock.hpp"
#include "xgaze/finder.hpp"
#include "xgaze/live.hpp"
#include "xgaze/record.hpp"
#include "xgaze/send.hpp"
#include "xgaze/validity.hpp"

/// The path from two cameras to the cable: `xgaze-track` without its command line.
namespace xgaze {

inline constexpr std::size_t kMarks = 8;  ///< `live::Mark` has so many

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
///
/// **What can change while it runs:** the settings (`change`) and the recording (`record`), each at one pulse, the same
/// for both eyes, the samples and the files. Nothing waits for it: the new things are built by the thread that asks,
/// and each thread of the path goes over to them at that pulse.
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
    /// And once that image is found and judged. For measuring (`xgaze-measure`).
    std::function<void(const ImageHeader&)> after_finding = nullptr;
    /// Called by a finding thread once an image's measurement is handed on, with the image as the finder saw it, 8 bits a
    /// pixel: for whoever wants a picture now and then (`Preview`). Both eyes' threads call it. It may not wait or allocate.
    std::function<void(const ImageHeader&, std::span<const std::uint8_t> pixels, const Found&, const live::EyeSample&)> look = nullptr;
    /// Where the session is written, from the first image on. It must outlive the tracker or `record`'s end of it, and is
    /// closed after that. None: nothing is, until `record`.
    Recorder* recorder = nullptr;
    /// Where each sample's moment goes as it is made, on `real_clock()`, and its pulse: for whoever watches that they come, from
    /// another program too. One that the cable did not take counts.
    std::atomic<std::int64_t>* sent_at = nullptr;
    std::atomic<std::uint64_t>* sent_pulse = nullptr;
    /// A camera that cannot be opened or started is lost from the start, and the other eye goes on. Else `start` throws.
    bool one_camera_will_do = false;
  };
  struct EyeCounts {
    std::uint64_t images = 0;
    std::uint64_t late = 0;      ///< images that were in no sample: passed over, or measured too late
    std::uint64_t repeated = 0;  ///< images left out because their pulse was the last one's
    /// Images that came and were not whole (`Broken`). **In none of the counts above**: `images` are the whole ones.
    std::uint64_t incomplete = 0;
    std::array<std::uint64_t, kMarks> fine{}, coarse{};  ///< samples by the mark they said
    std::uint64_t p1_seen = 0;   ///< images in which P1 was found,
    double p1_sum = 0;           ///< and the sum of its brightness in them (`Found::p1_height`)
    std::uint64_t p1_two = 0;    ///< images without P1, because two spots could each be it (`Found::p1_two`)
    std::uint64_t p1_too_dim = 0;  ///< images without P1, because the spot that would be it is too dim beside what P1 was (`Found::p1_too_dim`)
    /// Sums over the images outside blinks, um at the eye, for the watch on focus and on the head (src/watch.hpp): how wide P1 and P4 were
    /// (at rest), each in the images that show it; and where the eye was in the image, gaze taken out, where the coarse signal was good.
    std::uint64_t p1_wide_seen = 0, p4_wide_seen = 0, place_seen = 0;
    double p1_wide_um = 0, p4_wide_um = 0, place_x_um = 0, place_y_um = 0;
    std::uint64_t p1_dim = 0;    ///< images in which P1 was found and had no full pixels to be told by (`Found::p1_dim`)
  };
  /// The newest sample. Each number is true by itself; two may be of samples next to each other.
  struct Now {
    std::uint64_t pulse = 0;
    std::int64_t sent_pc_ns = 0;  ///< on the program's clock; 0: none yet
    std::uint32_t error_ns = live::kErrorUnknown;
    std::uint32_t run = 0;
    std::uint8_t flags = 0;
  };
  struct Counts {
    std::array<EyeCounts, 2> eyes;  ///< left, right
    Sender::Counts send;
    std::uint64_t new_runs = 0;  ///< times the pulse count started over
    std::uint64_t new_times = 0;  ///< times the rig's clock turned out to be another: a new run as well
    std::uint64_t untrusted = 0;  ///< samples sent whose time is no promise
    std::uint64_t apart = 0;      ///< samples whose two cameras put one exposure at two times: an `image_delay` is wrong, or a count started on different triggers
    std::uint64_t without_sample = 0;  ///< pulses that had none, as the samples' `gap` says
    Now now;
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

  /// For both eyes. `number` is what the samples and the files call them.
  struct Change {
    std::array<Settings, 2> find;
    std::array<Limits, 2> judge;
    std::uint32_t number = 0;
  };
  // From one thread, the one that starts and stops it.
  /// Other settings, for every image after the one of pulse `after`, or from the next image on if a later one has come
  /// already. **Gives the first pulse they hold for.** The samples say so from that pulse on, both eyes at once; if the
  /// pulse count starts over before it, from that start. Nothing, and nothing is changed, while the last change is not
  /// `settled`. Throws `std::invalid_argument` for settings that cannot be used.
  std::optional<std::uint64_t> change(const Change& to, std::optional<std::uint64_t> after = std::nullopt);
  /// Records there from the next image on, or no more. Gives the first pulse that is (or is not). Nothing while the last
  /// such change is not settled. The recorder before may be closed once this one is.
  std::optional<std::uint64_t> record(Recorder* to) noexcept;
  /// Whether the pulse count still has room for a change: a recording begun without would be one of nothing.
  bool has_room() const noexcept;
  /// Whether every thread has gone over to the last change, of the settings or of the recording. A camera that gives
  /// no images holds neither up for more than a few tenths of a second.
  bool settled() noexcept;

  // From any thread.
  Counts counts() const noexcept;
  /// Why that eye's images ended; nothing while they come.
  std::optional<std::string> over(Eye eye) const;
  /// Whether that eye's camera was lost, rather than at its end.
  bool lost(Eye eye) const noexcept;
  /// Before `start` only: records there from the first image on, as `Options::recorder` does. For a recording begun with the program,
  /// which is told what the cameras are before they are opened.
  void record_from_start(Recorder* to) noexcept;
  /// What that eye's camera says of itself, for the files: as it was made, and once `start` has returned, as it was opened.
  CameraReport report(Eye eye) const;
  /// How warm it is now, if it says (`Camera::heat`). Never from the path's threads.
  std::optional<CameraHeat> heat(Eye eye) const noexcept;

 private:
  struct Path;
  std::unique_ptr<Path> path_;
};

}  // namespace xgaze
