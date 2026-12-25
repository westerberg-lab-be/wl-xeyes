#include "xgaze/track.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

#include "at_one_pulse.hpp"
#include "trigger_match.hpp"
#include "path.hpp"
#include "xcore/only_camera_errors.hpp"
#include "xgaze/pair.hpp"

namespace xgaze {
namespace {

constexpr std::chrono::milliseconds kPatience(100);  // how long a camera is waited on before looking up

constexpr std::size_t kOnTheWay = 64;                // the most images between two threads

/// Two cameras on one trigger expose together, to within 5 us by the design (§3.3). Past this they do not.
constexpr std::int64_t kTogetherNs = 20'000;

/// **A trigger one camera missed at the start of a count** (XY-092): its count then starts a trigger later than the other's, and
/// every row of that count pairs two exposures a trigger apart. Each camera's quickest image over the first `kFirstImages` of a
/// count, from its exposure's start at its pulse's place to its arrival here, is that camera's way here plus where its count
/// started. Two cameras with the same file have the same way here, so quickest times a whole number of periods apart, within
/// `kWholeWithin` of one, are a count started on another trigger. Without the same file, or without a period, nothing is said.
/// Ours: 32 images, as `TriggerMatch`'s floor; a quarter of a period, as its `kWithin`.
constexpr std::uint32_t kFirstImages = 32;
constexpr double kWholeWithin = 0.25;

/// An image that came: what `pair` must know before it is measured, or if it never is.
struct Came {
  ImageHeader header;
  std::int64_t at_ns = 0;
  std::uint32_t start = 0;  // how many times that camera's pulse count had started over
  std::uint64_t place = Recorder::kNoPlace;  // in the video
  std::uint16_t recording = 0;               // which one it is for, if any
  std::optional<CameraClock::Middle> middle;  // of its exposure, ours, if it can be told
};

/// One eye's measurement.
struct Measured {
  std::uint64_t pulse = 0;
  std::int64_t mid_ns = 0;
  std::int64_t ready_ns = 0;
  std::uint32_t start = 0;
  live::Barcode barcode = live::Barcode::unknown;
  live::EyeSample sample;
  std::uint16_t settings = 0, recording = 0;  // which it was found with, and which it is for
  // For the files only: what the numbers above were made of.
  ImageHeader header;
  Found found;
  Patches patches;
};

/// Whether that change came before the one a thread has gone over to.
bool older(std::uint16_t change, const std::atomic<std::uint32_t>& at) {
  return static_cast<std::int16_t>(change - static_cast<std::uint16_t>(at.load(std::memory_order_relaxed))) < 0;
}

/// How far P1 moves for each part that the pupil gets ahead of it as the eye turns: 0.091 mm a degree against 0.180 - 0.091 (Wu et al. 2023,
/// people). P1 and this much of their difference stays where it is while the eye turns, and moves with the head.
constexpr double kGazeOut = 1.02;
/// A P4 this bright, in noises, says how wide P4 is.
constexpr double kWatchedP4Noises = 10;

/// Another run's number, never 0. The same one every time after the same one.
std::uint32_t next_run(std::uint32_t run) {
  run = run * 1664525U + 1013904223U;
  return run != 0 ? run : 1;
}

/// How far each thread has gone over, of the settings' changes and the recording's. Read by the thread that makes them.
struct GoneOver {
  static constexpr std::uint32_t kAll = 0xFFFFFFFF;  // it has ended
  std::atomic<std::uint32_t> settings{0}, recording{0};

  void end() noexcept {
    settings.store(kAll, std::memory_order_release);
    recording.store(kAll, std::memory_order_release);
  }
  static bool is(const std::atomic<std::uint32_t>& one, std::uint16_t change) noexcept {
    const std::uint32_t at = one.load(std::memory_order_acquire);
    return at == kAll || at == change;
  }
};

/// An image as its camera sends it, and as the finder sees it: 8 bits a pixel.
std::size_t bytes_of(const CameraFacts& facts) {
  return pixel_bytes(static_cast<std::uint16_t>(facts.width), static_cast<std::uint16_t>(facts.height), facts.pixel_format);
}
/// What a camera says of itself. That it cannot is no reason to go without its images.
CameraReport report_of(const Camera& camera) {
  try {
    return camera.report();
  } catch (...) {
    return {.read = "it could not be read: " + xcore::words_of_what_was_thrown()};
  }
}
std::size_t eight_of(const CameraFacts& facts) { return static_cast<std::size_t>(facts.width * facts.height); }

}  // namespace

struct Tracker::Path {
  struct Side {
    Side(Eye eye, TrackedEye tracked)
        : eye(eye),
          camera(std::move(tracked.camera)),
          um_per_px(camera->facts().um_per_px),
          finder(tracked.find, static_cast<int>(camera->facts().width), static_cast<int>(camera->facts().height),
                 static_cast<float>(um_per_px)),
          judge(tracked.judge, camera->facts().rate_hz),
          clock(camera->facts().image_delay),
          newest(bytes_of(camera->facts())),
          eight(camera->facts().pixel_format == PixelFormat::mono8 ? 0 : eight_of(camera->facts())) {}

    const Eye eye;
    const std::unique_ptr<Camera> camera;
    CameraReport report = report_of(*camera);  // what it says of itself: again once open, before any thread starts
    const double um_per_px;
    Finder finder;
    Judge judge;
    CameraClock clock;  // the receiving thread's
    GoneOver receiver_at, finder_at;

    // From the receiving thread to the finding one, and from both to the pairing one.
    Newest newest;
    std::vector<std::uint8_t> eight;  // the finding thread's: a deeper image as 8 bits a pixel. Empty for a camera of 8
    Queue<Came, kOnTheWay> came;
    Queue<Measured, kOnTheWay> measured;
    Wake for_finder, for_receiver;
    std::atomic<bool> received_all{false}, found_all{false};
    std::atomic<std::int64_t> quiet_until{0};  // in step: the camera had nothing by then
    std::atomic<std::int64_t> reached{0};      // in step: when its last answer came, an image or none: for the other eye's thread

    // In step: how many measurements the pairing thread has taken, and how many of those are done with.
    std::uint64_t taken = 0;
    std::atomic<std::uint64_t> done{0};

    // The pairing thread's to set: how far this count's starts are behind the shared one, and since how many images.
    std::atomic<std::uint32_t> ahead{0};
    std::size_t apart = 0;
    // And the middles of its last exposures, each at its pulse's place.
    struct Exposed {
      std::uint64_t pulse = 0;
      std::optional<CameraClock::Middle> middle;
    };
    std::array<Exposed, kOnTheWay> exposed{};
    // And this count's quickest image, from its exposure's start at its pulse's place to its arrival, and of how many (XY-092).
    std::int64_t quickest = 0;
    std::uint32_t timed = 0;

    std::atomic<std::uint64_t> images{0}, passed_over{0}, too_late{0}, repeated{0}, incomplete{0};
    std::array<std::atomic<std::uint64_t>, kMarks> fine{}, coarse{};
    std::atomic<std::uint64_t> p1_seen{0}, p1_dim{0}, p1_two{0}, p1_too_dim{0}, p1_sum{0};  // the sum in 1/256 of a level
    std::atomic<std::uint64_t> p1_wide_seen{0}, p4_wide_seen{0}, place_seen{0};
    std::atomic<std::int64_t> p1_wide{0}, p4_wide{0}, place_x{0}, place_y{0};  // sums in 1/256 of a um
    /// The finding thread's: one image more for the watch on focus and on the head (`EyeCounts`).
    void watch(const Found& found, const live::EyeSample& sample) noexcept {
      if (sample.coarse_mark == live::Mark::blink || sample.fine_mark == live::Mark::blink) return;
      const auto add = [this](std::atomic<std::int64_t>& to, double px) {
        to.fetch_add(static_cast<std::int64_t>(px * um_per_px * 256), std::memory_order_relaxed);
      };
      if (std::isfinite(found.p1[0])) {
        p1_wide_seen.fetch_add(1, std::memory_order_relaxed);
        add(p1_wide, width_at_rest(found.p1_sigma_px, found.p1_smear_px));
      }
      if (std::isfinite(found.p4[0]) && found.p4_height >= kWatchedP4Noises * found.noise_dn) {
        p4_wide_seen.fetch_add(1, std::memory_order_relaxed);
        add(p4_wide, width_at_rest(found.p4_sigma_px, found.p4_smear_px));
      }
      if (sample.coarse_mark == live::Mark::good) {
        place_seen.fetch_add(1, std::memory_order_relaxed);
        add(place_x, found.p1[0] + kGazeOut * (found.p1[0] - found.pupil[0]));
        add(place_y, found.p1[1] + kGazeOut * (found.p1[1] - found.pupil[1]));
      }
    }
    std::string not_opened;  // why, if it could not be, or not be started: set before `armed`, and read after it
    std::string_view why;  // set before `received_all`
    bool lost = false;
    std::thread receiving, finding;
  };

  Path(TrackedEye left, TrackedEye right, std::unique_ptr<Sender> to, std::uint32_t first_run, Options asked)
      : sides{Side(Eye::left, std::move(left)), Side(Eye::right, std::move(right))},
        sender(std::move(to)),
        run(first_run),
        options(std::move(asked)) {
    if (sides[0].camera->facts().rate_hz != sides[1].camera->facts().rate_hz) {
      throw std::invalid_argument("the two cameras are set to different rates, and share one pulse");
    }
    sender->new_run(run);
    said_run.store(run);
    numbers[0].store(sender->header().settings);
    recorders[0].store(options.recorder);
  }

  Side& side(Eye eye) noexcept { return sides[eye == Eye::right ? 1 : 0]; }
  Side& other(const Side& side) noexcept { return sides[side.eye == Eye::right ? 0 : 1]; }
  bool in_step() const noexcept { return options.in_step; }
  /// What an image, a measurement or a sample that comes after that change is written to.
  Recorder* recorder(std::uint16_t change) const noexcept { return recorders[change % 2].load(std::memory_order_acquire); }

  void receive(Side& side) noexcept;
  void find(Side& side) noexcept;
  void pair() noexcept;
  void go_over(Side& side, std::uint16_t change) noexcept;
  void without_images(Side& side) noexcept;
  void quiet(Side& side, std::int64_t until) noexcept;
  void at_time(Side& side, std::int64_t ns) noexcept;
  bool too_far_ahead(const Side& side, std::int64_t broken_at) noexcept;
  bool settings_settled() const noexcept;
  bool recording_settled() const noexcept;

  // The pairing thread's own.
  void take(Side& side, const Came& came) noexcept;
  void take(Side& side, const Measured& measured) noexcept;
  void start_over(std::uint32_t start) noexcept;
  void send(std::optional<live::Sample> sample) noexcept;
  std::optional<CameraClock::Middle> middle(std::uint64_t pulse, bool& together) noexcept;
  static constexpr std::int64_t kNotApart = -1;
  std::int64_t seen_apart = kNotApart;  // the sending thread's: how unsure the two times were at most, when seen apart
  void time_the_start(Side& side, const ImageHeader& header, std::int64_t at_ns) noexcept;
  bool started_apart = false;  // the pairing thread's: this count's two cameras started on different triggers (XY-092)
  void new_run() noexcept;
  void told(const live::Sample& sample, std::int64_t now) noexcept;

  std::array<Side, 2> sides;
  const std::unique_ptr<Sender> sender;
  std::uint32_t run;
  const Options options;
  Wake for_pair, for_owner;
  std::atomic<bool> armed{false}, stopping{false}, finished{false};
  std::atomic<std::uint64_t> new_runs{0}, new_times{0}, untrusted{0}, apart{0}, without_sample{0};
  std::atomic<std::uint64_t> said_pulse{0};
  std::atomic<std::int64_t> said_at{0};
  std::atomic<std::uint32_t> said_error{live::kErrorUnknown}, said_run{0};
  std::atomic<std::uint8_t> said_flags{0};

  // What changes while it runs. The thread that makes a change fills `coming` while nobody reads it, and then makes the
  // change; each finding thread trades its finder for the one there.
  AtOnePulse settings_change, recording_change;
  struct Coming {
    std::array<std::optional<Finder>, 2> finder;
    std::array<Limits, 2> judge;
  } coming;
  std::array<std::atomic<std::uint32_t>, 2> numbers{};  // of the settings, the newest and the one before
  std::array<std::atomic<Recorder*>, 2> recorders{};    // likewise
  GoneOver pairing_at;
  std::uint16_t sent_settings = 0;  // the pairing thread's: which change the last sample came after

  std::thread pairing;

  Pair pairs;
  std::uint32_t start = 0;  // the pulse count being paired
  std::int64_t now_ns = 0;
  Onward middles, sendings;  // the times on the cable
};

/// What the camera's clock said of images that the files must keep (`docs/contracts/xeyes-files.md`, the events): that it was found
/// set, that it gave no time, or that it could not say which trigger an image is. **One line for a run of like images of one eye**,
/// told when the run ends, so that a clock that cannot be read, or stands still, costs one line and not one an image. Into the
/// recorder's queue, which never waits or allocates.
struct ClockNotes {
  std::string_view event, why;  // the run's; no event: none
  std::uint64_t first = 0, count = 0;
  double largest = kNotFound;  // the largest step, in periods, of a `trigger_unsure`
  std::uint16_t recording = 0;
  std::int64_t at_ns = 0;  // the first image's
  std::uint32_t start = 0;  // the count of its pulses, as the recorder numbers them

  /// What, if anything, is said of this image.
  static std::pair<std::string_view, std::string_view> of(CameraClock::Forgot forgot, const TriggerMatch::Out& matched) noexcept {
    using F = CameraClock::Forgot;
    using S = TriggerMatch::Said;
    switch (matched.said) {
      case S::clock_set:
        switch (forgot) {
          case F::went_back: return {"camera_clock_set", "the camera's clock ran backward"};
          case F::early: return {"camera_clock_set", "an image came sooner than any image can: the camera's clock was set"};
          case F::late: return {"camera_clock_set", "its images came later than its clock allows, for half a second together: it was set, or ran off"};
          default: break;
        }
        if (matched.set == TriggerMatch::Set::forward)
          return {"camera_clock_set", "the clock said triggers the count did not see, and the image came half a period or more sooner after its "
                                      "exposure than this camera's recent quickest: the camera's clock was set forward"};
        return {"camera_clock_set", "the camera's clock ran backward or stood still while its count rose"};
      case S::no_clock: return {"camera_clock_set", "the camera gave no time of its own with these images: each took its back end's count"};
      case S::unsure:
        if (matched.by == TriggerMatch::Long::arrivals)
          return {"trigger_unsure", "after more than 250 periods without an image the count disagreed with the camera's clock: the whole "
                                    "periods between this PC's two arrivals were taken, which the clock agreed with"};
        if (matched.by == TriggerMatch::Long::clock)
          return {"trigger_unsure", "after more than 250 periods without an image the count disagreed with the camera's clock, and the "
                                    "arrivals could not say: the clock's place was taken, within 500 periods"};
        return {"trigger_unsure", "the camera's clock could not say which trigger these images are: each took its back end's count"};
      default: return {};
    }
  }
  void take(std::pair<std::string_view, std::string_view> said, const TriggerMatch::Out& matched, std::uint16_t in, std::int64_t now,
            std::uint32_t of) noexcept {
    if (count++ == 0) event = said.first, why = said.second, first = matched.pulse, largest = kNotFound, recording = in, at_ns = now, start = of;
    if (event == "trigger_unsure") largest = std::isnan(largest) ? matched.periods : std::max(largest, matched.periods);
  }
  bool same(std::pair<std::string_view, std::string_view> said, std::uint16_t in) const noexcept {
    return count > 0 && said.first == event && said.second == why && in == recording;
  }
  void tell(Recorder* to, Eye eye) noexcept {
    if (count > 0 && to)
      to->event({.event = event, .why = why, .value = largest, .eye = eye, .pulse = first, .count = count, .at_ns = at_ns, .start = start});
    count = 0;
  }
};

void Tracker::Path::receive(Side& side) noexcept {
  std::optional<std::uint64_t> last;  // the back end's count of the last image
  std::uint64_t pulse = 0;            // and its place by the camera's clock
  std::uint32_t starts = 0;
  std::uint64_t given = 0;
  while (!armed.load(std::memory_order_acquire) && !stopping.load(std::memory_order_relaxed)) side.for_receiver.wait();
  TriggerMatch match(side.camera->facts().rate_hz);
  ClockNotes notes;
  std::uint64_t unwrap = 0;  // added to the back end's count, for each time it went round a counter of 16 or 32 bits
  std::optional<std::int64_t> broken_since;     // the first of a run of broken images with nothing else between them
  std::int64_t broken_at = 0;                   // in step: when the last answer came, if that was one
  const auto without_a_whole_one = [&] {
    without_images(side);
    // A run of notes goes to its own recording, while that one's recorder is still there to take it.
    if (notes.count > 0 && notes.recording != static_cast<std::uint16_t>(side.receiver_at.recording.load(std::memory_order_relaxed)))
      notes.tell(recorder(notes.recording), side.eye);
  };
  if (!side.not_opened.empty()) side.why = side.not_opened, side.lost = true;
  while (side.not_opened.empty() && !stopping.load(std::memory_order_relaxed)) {
    if (in_step() && side.done.load(std::memory_order_acquire) < given) {
      side.for_receiver.wait();
      continue;
    }
    if (in_step() && too_far_ahead(side, broken_at)) {
      side.for_receiver.wait();
      continue;
    }
    Recorder* const behind = in_step() ? recorder(static_cast<std::uint16_t>(side.receiver_at.recording.load(std::memory_order_relaxed))) : nullptr;
    if (behind && behind->behind()) {  // a simulation can be faster than any disk
      side.for_receiver.wait(1'000'000);
      continue;
    }
    const std::int64_t asked = options.clock.now();
    const Next next = side.camera->next(kPatience);
    broken_at = 0;
    if (!std::holds_alternative<Broken>(next)) broken_since.reset();
    bool over = false;
    const Image* const image = std::visit(Answers{
        [](const Image& whole) { return &whole; },
        [&](const Waited&) -> const Image* {
          without_a_whole_one();
          if (in_step() && options.clock.now() != asked) quiet(side, options.clock.now());  // a simulated camera moves the clock by waiting
          return nullptr;
        },
        // Nothing of it goes any further, its count least of all: the next whole image finds its place by its own count and clock, and
        // this one's pulse has no image of this eye.
        [&](const Broken& broken) -> const Image* {
          side.incomplete.fetch_add(1, std::memory_order_release);
          if (in_step()) {
            if (broken.header.arrived_ns != 0) options.clock.wait_until(broken_at = broken.header.arrived_ns);
            else if (options.clock.now() != asked) broken_at = options.clock.now();
            if (broken_at != 0) quiet(side, broken_at);
          }
          // A camera with nothing but these never says that it waited. Counted from the first of them, not from the last whole image: after
          // a gap, whole images from before a change may still be behind this one, and would be passed over.
          const std::int64_t now = options.clock.now();
          if (!broken_since) broken_since = now;
          if (now - *broken_since >= std::chrono::nanoseconds(kPatience).count()) without_a_whole_one();
          return nullptr;
        },
        [&](const Lost& lost) -> const Image* { return over = side.lost = true, side.why = lost.why, nullptr; },
        [&](const Ended& ended) -> const Image* { return over = true, side.why = ended.why, nullptr; }}, next);
    if (over) break;
    if (!image) continue;
    ImageHeader header = image->header;
    if (in_step()) at_time(side, header.arrived_ns);
    header.eye = side.eye;
    // The back end's count says when a count starts over and when an image came twice; the camera's clock says which trigger
    // an image is, so that a trigger one camera missed leaves a gap in that eye alone (trigger_match.hpp).
    const bool same = last == header.pulse;
    if (last && header.pulse < *last) {
      // A counter of 16 or 32 bits that went round, by as many images as the clock says, is no new count (XY-050).
      if (const std::uint64_t modulus = match.wrapped(*last, header.pulse, header.camera_ns)) {
        unwrap += modulus;
      } else {
        notes.tell(recorder(notes.recording), side.eye);
        ++starts, unwrap = 0, match.start_over();  // its first image says nothing of the clock, even one armed again with it
      }
    }
    last = header.pulse;
    const std::uint64_t count = header.pulse + unwrap;
    CameraClock::Forgot forgot = CameraClock::Forgot::nothing;
    TriggerMatch::Out matched{pulse, TriggerMatch::Said::matched};
    if (!same) {
      forgot = side.clock.image(header.camera_ns, header.exposure_ns, header.arrived_ns);
      const bool set = forgot != CameraClock::Forgot::nothing && forgot != CameraClock::Forgot::silent;
      matched = match.take(count, header.camera_ns, header.arrived_ns, set);
      pulse = matched.pulse;
    }
    header.pulse = pulse;  // an image twice is the first one's
    const AtOnePulse::Place at = AtOnePulse::place(starts + side.ahead.load(std::memory_order_relaxed), header.pulse);
    const std::uint16_t settings = settings_change.pass(at), recording = recording_change.pass(at);
    if (!same) {
      const std::int64_t now = in_step() ? header.arrived_ns : options.clock.now();  // as the pairing thread is told it came
      const std::uint32_t of = starts + side.ahead.load(std::memory_order_relaxed);  // as the pairing thread tells the recorder
      if (forgot == CameraClock::Forgot::silent) {  // once in 2 s at most: no run to wait for
        if (Recorder* const to = recorder(recording))
          to->event({.event = "camera_clock_set", .why = "no image for more than 2 s by the camera's clock: its rate to this PC's is learned again",
                     .eye = side.eye, .pulse = pulse, .at_ns = now, .start = of});
      }
      if (matched.late_pulse != 0) {  // once a silence at most: no run to wait for
        if (Recorder* const to = recorder(recording))
          to->event({.event = "trigger_unsure", .why = "the first image after more than 250 periods without one came half a period or more "
                                                      "later than this camera's quickest since: it, and this count's images after it, may stand a trigger late",
                     .value = matched.late_periods, .eye = side.eye, .pulse = matched.late_pulse, .count = 1, .at_ns = now, .start = of});
      }
      const auto said = ClockNotes::of(forgot, matched);
      if (notes.count > 0 && !notes.same(said, recording)) notes.tell(recorder(notes.recording), side.eye);
      if (!said.first.empty()) notes.take(said, matched, recording, now, of);
    }
    if (older(settings, side.receiver_at.settings) || older(recording, side.receiver_at.recording)) {
      // It comes so long after the other eye's that this one had gone over without it. There is no going back.
      side.passed_over.fetch_add(1, std::memory_order_relaxed);
      side.images.fetch_add(1, std::memory_order_release);
      continue;
    }
    side.receiver_at.settings.store(settings, std::memory_order_release);
    side.receiver_at.recording.store(recording, std::memory_order_release);
    Recorder* const to = recorder(recording);
    const std::uint64_t place = to ? to->image(side.eye, header, image->pixels) : Recorder::kNoPlace;
    if (same) {  // a counter that stands still tells no two images apart
      side.repeated.fetch_add(1, std::memory_order_relaxed);
      side.images.fetch_add(1, std::memory_order_release);
      continue;
    }
    if (in_step()) options.clock.wait_until(header.arrived_ns);

    Copy& copy = side.newest.filling();
    std::copy(image->pixels.begin(), image->pixels.end(), copy.pixels.begin());
    copy.header = header;
    copy.start = starts;
    copy.settings = settings, copy.recording = recording;
    // Full, the pairing thread has stood still for 64 images: that this one came is then not known there.
    const bool told = side.came.put({header, in_step() ? header.arrived_ns : options.clock.now(), starts, place, recording,
                                     side.clock.middle(header.camera_ns, header.exposure_ns)});
    if (!told && to) to->not_noted();
    if (side.newest.give()) side.passed_over.fetch_add(1, std::memory_order_relaxed);
    side.images.fetch_add(1, std::memory_order_release);  // last, so one that is counted is on its way
    ++given;
    for_pair.call();
    side.for_finder.call();
  }
  notes.tell(recorder(notes.recording), side.eye);
  if (side.why.empty()) side.why = "stopped";
  side.camera->stop();
  side.receiver_at.end();
  side.received_all.store(true, std::memory_order_release);
  side.for_finder.call();
  if (in_step()) other(side).for_receiver.call();
}

/// In step: this eye's camera has got to that moment, with an image or without. The other eye's may wait for that (`too_far_ahead`).
void Tracker::Path::at_time(Side& side, std::int64_t ns) noexcept {
  side.reached.store(ns, std::memory_order_release);
  other(side).for_receiver.call();
}

/// In step: and it had no whole image by then, so a sample that waits for one need wait no longer than that.
void Tracker::Path::quiet(Side& side, std::int64_t until) noexcept {
  side.quiet_until.store(until, std::memory_order_release);
  at_time(side, until);
  for_pair.call();
}

/// In step, a whole image waits for the sample before it, and nothing holds back a broken one, which is in no sample. A run of them would take
/// the time with it, far past the other eye's images, whose samples would all be sent then. So after a broken image this camera is asked for no
/// more until the other eye has come within a pair's wait of it, or gives no more. That eye never waits for this one meanwhile: a sample of
/// its that is held here is due by this image's time. It rests on the other camera moving the clock as it waits, or saying when its images
/// came, as every camera made for a run in step does; one that did neither would hold this eye until it ends or `stop`.
bool Tracker::Path::too_far_ahead(const Side& side, std::int64_t broken_at) noexcept {
  const Side& there = other(side);
  return broken_at != 0 && !there.received_all.load(std::memory_order_acquire) &&
         broken_at - there.reached.load(std::memory_order_acquire) >= std::chrono::nanoseconds(Pair::kWait).count();
}

/// No whole image for a tenth of a second: this camera goes over to a change whose pulse the other has reached, or which only
/// waits for the next image. Else a camera that stands still would hold up the end of a recording.
void Tracker::Path::without_images(Side& side) noexcept {
  side.receiver_at.settings.store(settings_change.without_images(), std::memory_order_release);
  side.receiver_at.recording.store(recording_change.without_images(), std::memory_order_release);
  side.for_finder.call();
}

/// The finding thread's: the settings that came with this change, if it has not got them yet.
void Tracker::Path::go_over(Side& side, std::uint16_t change) noexcept {
  if (side.finder_at.settings.load(std::memory_order_relaxed) == change) return;
  const std::size_t k = side.eye == Eye::right;
  coming.finder[k]->follow(side.finder);
  std::swap(*coming.finder[k], side.finder);
  side.judge.change(coming.judge[k]);
  side.finder_at.settings.store(change, std::memory_order_release);
}

void Tracker::Path::find(Side& side) noexcept {
  for (;;) {
    const bool last = side.received_all.load(std::memory_order_acquire);  // before looking, so none is missed
    const std::uint32_t settings = side.receiver_at.settings.load(std::memory_order_acquire);
    const std::uint32_t recording = side.receiver_at.recording.load(std::memory_order_acquire);
    const Copy* copy = side.newest.take();
    if (!copy) {
      if (last) break;
      if (settings != GoneOver::kAll) {  // every image from before has been looked at, or passed over
        go_over(side, static_cast<std::uint16_t>(settings));
        side.finder_at.recording.store(recording, std::memory_order_release);
        for_pair.call();
      }
      side.for_finder.wait();
      continue;
    }
    const ImageHeader& header = copy->header;
    go_over(side, copy->settings);
    side.finder_at.recording.store(copy->recording, std::memory_order_release);
    Recorder* const to = recorder(copy->recording);
    if (options.before_finding) options.before_finding(header.eye, header.pulse);
    Measured out;
    out.pulse = header.pulse;
    out.mid_ns = header.arrived_ns;  // when it came; `send` puts the middle in its place where it is known
    out.start = copy->start;
    out.barcode = header.barcode;
    // The finder sees 8 bits a pixel, each the highest of a deeper one's; the patches keep every bit.
    std::span<const std::uint8_t> seen = copy->pixels;
    if (!side.eight.empty()) {
      to_eight(copy->pixels, header.format, header.bits, side.eight);
      seen = side.eight;
    }
    out.found = side.finder.find(seen, side.judge.p1_held(header.pulse));
    out.sample = side.judge.judge(out.found, side.um_per_px, header.pulse);
    out.settings = copy->settings, out.recording = copy->recording;
    if (to) {
      out.header = header;
      cut(out.patches, copy->pixels, header, out.found);
    }
    // In step, finding takes no time.
    out.ready_ns = in_step() ? header.arrived_ns : options.clock.now();
    if (out.found.p1_two) side.p1_two.fetch_add(1, std::memory_order_relaxed);
    if (out.found.p1_too_dim) side.p1_too_dim.fetch_add(1, std::memory_order_relaxed);
    if (std::isfinite(out.found.p1_height)) {
      side.p1_seen.fetch_add(1, std::memory_order_relaxed);
      if (out.found.p1_dim) side.p1_dim.fetch_add(1, std::memory_order_relaxed);
      side.p1_sum.fetch_add(static_cast<std::uint64_t>(std::max(0.0, out.found.p1_height) * 256), std::memory_order_relaxed);
    }
    side.watch(out.found, out.sample);
    if (options.after_finding) options.after_finding(header);
    if (!side.measured.put(out)) {
      side.too_late.fetch_add(1, std::memory_order_relaxed);
      if (to) to->not_noted();
    }
    for_pair.call();
    if (options.look) options.look(header, seen, out.found, out.sample);
  }
  side.finder_at.end();
  side.found_all.store(true, std::memory_order_release);
  for_pair.call();
}

void Tracker::Path::pair() noexcept {
  for (;;) {
    // Looked at before the queues: where both eyes have gone over, nothing from before can still be put there.
    const std::uint16_t settings = settings_change.changes(), recording = recording_change.changes();
    bool to_settings = true, to_recording = true;
    for (const Side& side : sides) {
      to_settings &= GoneOver::is(side.receiver_at.settings, settings) && GoneOver::is(side.finder_at.settings, settings);
      to_recording &= GoneOver::is(side.receiver_at.recording, recording) && GoneOver::is(side.finder_at.recording, recording);
    }
    // In real time, now is read before the queues are: a measurement put there after they were looked at is then never judged late
    // by a now that is later than it was ready, which `Pair` forbids ("by the two times, not by when this is asked").
    const std::int64_t looked_ns = in_step() ? 0 : options.clock.now();
    // Looked at from the last to happen to the first, so whatever came before what is seen is seen too.
    const std::array<bool, 2> over{sides[0].found_all.load(std::memory_order_acquire),
                                   sides[1].found_all.load(std::memory_order_acquire)};
    std::array<std::size_t, 2> measured{sides[0].measured.size(), sides[1].measured.size()};
    const std::array<std::int64_t, 2> quiet{sides[0].quiet_until.load(std::memory_order_acquire),
                                            sides[1].quiet_until.load(std::memory_order_acquire)};
    for (Side& side : sides) {
      for (std::size_t left = side.came.size(); left > 0; --left) {
        take(side, side.came.front());
        side.came.pop();
      }
    }
    while (measured[0] + measured[1] > 0) {  // at most 64 of each, in the order they were ready
      const bool right = measured[0] == 0 || (measured[1] > 0 && sides[1].measured.front().ready_ns <
                                                                     sides[0].measured.front().ready_ns);
      Side& side = sides[right];
      take(side, side.measured.front());
      side.measured.pop();
      --measured[right];
    }
    for (std::size_t eye = 0; eye < 2; ++eye) {
      if (over[eye]) pairs.gone(sides[eye].eye);
    }
    now_ns = in_step() ? std::max({now_ns, quiet[0], quiet[1]}) : looked_ns;
    send(pairs.tick(now_ns));
    if (in_step()) {
      for (Side& side : sides) {
        // It has one image on its way at most; once measured, it is done with unless it waits here.
        const std::uint64_t seen = side.taken;
        if (side.done.load(std::memory_order_relaxed) != seen && !pairs.holds(side.eye)) {
          side.done.store(seen, std::memory_order_release);
          side.for_receiver.call();
        }
      }
    }
    if (over[0] && over[1]) break;
    const std::optional<std::int64_t> due = pairs.due();
    if (!due) {  // and no sample waits here that belongs before it
      if (to_settings) pairing_at.settings.store(settings, std::memory_order_release);
      if (to_recording) pairing_at.recording.store(recording, std::memory_order_release);
    }
    if (due && !in_step()) {
      for_pair.wait(*due - options.clock.now());  // now_ns was read before the queues, and the work since is not waited again
    } else {
      for_pair.wait();
    }
  }
  pairing_at.end();
  finished.store(true, std::memory_order_release);
  for_owner.call();
}

void Tracker::Path::take(Side& side, const Came& came) noexcept {
  const std::uint32_t of = came.start + side.ahead;
  if (of > start) start_over(of);
  if (Recorder* const to = recorder(came.recording)) to->came(side.eye, came.header, came.place, {of, of == start ? run : 0});
  if (of != start) return;
  pairs.arrived(side.eye, came.header.pulse);
  side.exposed[came.header.pulse % side.exposed.size()] = {came.header.pulse, came.middle};
  time_the_start(side, came.header, came.at_ns);
  if (in_step()) now_ns = std::max(now_ns, came.at_ns);
}

void Tracker::Path::take(Side& side, const Measured& measured) noexcept {
  ++side.taken;
  Recorder* const to = recorder(measured.recording);
  const auto not_paired = [&] {
    side.too_late.fetch_add(1, std::memory_order_relaxed);
    if (to) to->measured(side.eye, measured.header, {measured.start + side.ahead, 0}, measured.found, measured.sample, measured.patches);
  };
  if (measured.start + side.ahead == start) {
    side.apart = 0;
  } else if (++side.apart > kOnTheWay) {
    // More than could have been on their way when the other count started over, so this one did not: the
    // other camera slipped alone. Believed again, or one bad count would cost this eye for good.
    side.ahead = start - measured.start;
  } else {
    return not_paired();
  }
  // Found with other settings than its sample will say: a count that was believed again in between. Never sent.
  if (measured.settings != settings_change.of(AtOnePulse::place(start, measured.pulse))) return not_paired();
  // Before its sample, so that the row knows what the sample was made of; and too late for one, all the same.
  if (to) to->measured(side.eye, measured.header, {start, run}, measured.found, measured.sample, measured.patches);
  const std::array<std::uint64_t, 2> before{pairs.late(Eye::left), pairs.late(Eye::right)};
  send(pairs.offer(side.eye, measured.pulse, measured.mid_ns, measured.sample, measured.ready_ns, measured.barcode));
  for (std::size_t eye = 0; eye < 2; ++eye) {
    sides[eye].too_late.fetch_add(pairs.late(sides[eye].eye) - before[eye], std::memory_order_relaxed);
  }
}

/// One camera's pulse count is back below where it was, so both will be: the trigger has started again.
void Tracker::Path::start_over(std::uint32_t to) noexcept {
  pairs.gone(Eye::left);
  pairs.gone(Eye::right);
  send(pairs.tick(now_ns));
  pairs = Pair();
  start = to;
  for (Side& side : sides) side.exposed.fill({}), side.timed = 0;
  started_apart = false;
  new_run();
  new_runs.fetch_add(1, std::memory_order_relaxed);
}

void Tracker::Path::new_run() noexcept {
  run = next_run(run);
  sender->new_run(run);
  middles = sendings = Onward();
}

/// One more of this count's first images: once both cameras have `kFirstImages`, whether their counts started on one trigger.
void Tracker::Path::time_the_start(Side& side, const ImageHeader& header, std::int64_t at_ns) noexcept {
  if (side.timed >= kFirstImages) return;
  const double period = 1e9 / side.camera->facts().rate_hz;
  const std::int64_t arrived = header.arrived_ns > 0 ? header.arrived_ns : at_ns;
  const std::int64_t way = arrived - header.exposure_ns - std::llround(static_cast<double>(header.pulse) * period);
  side.quickest = side.timed == 0 ? way : std::min(side.quickest, way);
  if (++side.timed < kFirstImages || sides[0].timed < kFirstImages || sides[1].timed < kFirstImages) return;
  if (!(sides[0].camera->facts() == sides[1].camera->facts()) || !(period > 0)) return;
  const double periods = static_cast<double>(sides[1].quickest - sides[0].quickest) / period;
  started_apart = std::round(periods) != 0 && std::abs(periods - std::round(periods)) <= kWholeWithin;
}

/// The middle of that pulse's exposure, ours, by the camera that knows it better. Nothing if neither does, or if they
/// put one exposure at two times: then the two eyes are not `together` either.
std::optional<CameraClock::Middle> Tracker::Path::middle(std::uint64_t pulse, bool& together) noexcept {
  if (started_apart) {  // one pulse's number, two triggers: neither camera's time is that pulse's
    apart.fetch_add(1, std::memory_order_relaxed);
    together = false;
    return std::nullopt;
  }
  std::optional<CameraClock::Middle> best;
  for (const Side& side : sides) {
    const Side::Exposed& exposed = side.exposed[pulse % side.exposed.size()];
    if (exposed.pulse != pulse || !exposed.middle) continue;
    if (best) {
      const std::int64_t unsure = best->error_ns + exposed.middle->error_ns;
      if (std::abs(best->ns - exposed.middle->ns) > unsure + kTogetherNs) {
        apart.fetch_add(1, std::memory_order_relaxed);
        seen_apart = std::max(seen_apart, unsure);
        together = false;
        return std::nullopt;
      }
      if (unsure <= seen_apart) seen_apart = kNotApart;
    }
    if (!best || exposed.middle->error_ns < best->error_ns) best = exposed.middle;
  }
  // Once seen apart, until they are seen together as sharply as that: a clock that is known less well for a while, or
  // has to be learned anew, takes nothing back.
  together = seen_apart == kNotApart;
  return best;
}

void Tracker::Path::send(std::optional<live::Sample> sample) noexcept {
  if (!sample) return;
  static constexpr TimeMap kNothing;
  const TimeMap& map = options.rig_time ? options.rig_time->take() : kNothing;
  bool together = true;
  const std::optional<CameraClock::Middle> ours = middle(sample->pulse, together), exposed = map.known() ? ours : std::nullopt;
  if (!together) sample->flags &= static_cast<std::uint8_t>(~live::kInStep);  // one pulse's number, and two moments
  const std::int64_t arrived = std::clamp<std::int64_t>(sample->mid_ns, 0, kNoClock);
  const std::int64_t now = in_step() ? std::max(now_ns, arrived) : options.clock.now();
  const RigTime rig = map.at(exposed ? exposed->ns : arrived);
  const std::int64_t rig_now = map.at(now).ns;

  Onward::Given mid = middles.next(exposed ? exposed->ns : arrived, rig.ns, arrived, exposed.has_value()), sent = sendings.next(now, rig_now);
  if (mid.another || sent.another) {
    new_run();
    new_times.fetch_add(1, std::memory_order_relaxed);
    mid = middles.next(exposed ? exposed->ns : arrived, rig.ns, arrived, exposed.has_value());
    sent = sendings.next(now, rig_now);
  }
  sample->mid_ns = mid.ns;
  if (exposed) {
    constexpr std::int64_t kMost = std::int64_t{live::kErrorUnknown} - 1;
    const std::int64_t error = std::min(rig.error_ns, kMost) + std::min(exposed->error_ns, kMost) + mid.ahead_ns;
    sample->error_ns = static_cast<std::uint32_t>(std::min(error, kMost));
    if (rig.trusted && error < kMost) sample->flags |= live::kClockTrusted;
  } else {
    sample->flags |= live::kArrivalTime;
  }
  if (!(sample->flags & live::kClockTrusted)) untrusted.fetch_add(1, std::memory_order_relaxed);
  const std::int64_t at = std::max(sent.ns, mid.ns);
  const AtOnePulse::Place place = AtOnePulse::place(start, sample->pulse);
  if (const std::uint16_t change = settings_change.of(place); change != sent_settings) {
    sent_settings = change;
    sender->new_settings(numbers[change % 2].load(std::memory_order_acquire));
  }
  const std::uint64_t refused = sender->counts().refused;
  const bool went = sender->send(*sample, at);
  told(*sample, now);
  Recorder* const to = recorder(recording_change.of(place));
  if (!to) return;
  const Sent became = went ? Sent::sent : sender->counts().refused > refused ? Sent::refused : Sent::not_taken;
  to->sample(*sample, {start, run}, sender->header().settings,
                     {.sent_ns = at, .at_ns = exposed ? exposed->ns : arrived, .sent_pc_ns = now, .middle = ours}, became);
}

/// For whoever asks how it goes.
void Tracker::Path::told(const live::Sample& sample, std::int64_t now) noexcept {
  for (const auto& [side, eye] : {std::pair{&sides[0], &sample.left}, {&sides[1], &sample.right}}) {
    side->fine[static_cast<std::size_t>(eye->fine_mark)].fetch_add(1, std::memory_order_relaxed);
    side->coarse[static_cast<std::size_t>(eye->coarse_mark)].fetch_add(1, std::memory_order_relaxed);
  }
  without_sample.fetch_add(sample.gap, std::memory_order_relaxed);
  said_pulse.store(sample.pulse, std::memory_order_relaxed);
  said_at.store(now, std::memory_order_relaxed);
  said_error.store(sample.error_ns, std::memory_order_relaxed);
  said_flags.store(sample.flags, std::memory_order_relaxed);
  said_run.store(run, std::memory_order_relaxed);
  if (options.sent_pulse) options.sent_pulse->store(sample.pulse, std::memory_order_relaxed);
  if (options.sent_at) options.sent_at->store(real_clock().now(), std::memory_order_release);
}

bool Tracker::Path::settings_settled() const noexcept {
  const std::uint16_t change = settings_change.changes();
  return GoneOver::is(sides[0].finder_at.settings, change) && GoneOver::is(sides[1].finder_at.settings, change) &&
         GoneOver::is(pairing_at.settings, change);
}

bool Tracker::Path::recording_settled() const noexcept {
  return GoneOver::is(pairing_at.recording, recording_change.changes());  // it goes last
}

namespace {

/// An image cannot come before its exposure is over: a way here that says so puts every middle after its arrival (pitfall P46).
TrackedEye with_a_possible_delay(TrackedEye eye) {
  const auto& delay = eye.camera->facts().image_delay;
  if (delay && (delay->least_ns < 0 || delay->most_ns < delay->least_ns)) {
    throw std::invalid_argument(eye.camera->facts().name + ": image_delay is not two times from 0 on, at least and at most");
  }
  return eye;
}

}  // namespace

Tracker::Tracker(TrackedEye left, TrackedEye right, std::unique_ptr<Sender> sender, std::uint32_t run, Options options)
    : path_(std::make_unique<Path>(with_a_possible_delay(std::move(left)), with_a_possible_delay(std::move(right)), std::move(sender), run,
                                   std::move(options))) {}

Tracker::~Tracker() {
  stop();
  for (Path::Side& side : path_->sides) {
    if (side.receiving.joinable()) side.receiving.join();
    if (side.finding.joinable()) side.finding.join();
  }
  if (path_->pairing.joinable()) path_->pairing.join();
}

void Tracker::start() {
  Path& path = *path_;
  std::size_t open = 0;
  for (Path::Side& side : path.sides) {
    try {
      side.camera->open();
      side.report = report_of(*side.camera);
      ++open;
    } catch (const CameraError& e) {
      if (!path.options.one_camera_will_do) throw;
      side.not_opened = std::string("it could not be opened: ") + e.what();
      side.report = {.read = side.not_opened};
      if (open == 0 && side.eye == Eye::right) throw CameraError("neither camera could be opened: " + path.sides[0].not_opened + "; " + e.what());
    }
  }
  path.pairing = std::thread([&path] { path.pair(); });
  for (Path::Side& side : path.sides) {
    side.finding = std::thread([&path, &side] { path.find(side); });
    side.receiving = std::thread([&path, &side] { path.receive(side); });
  }
  // Last, so that making threads is over before the first image.
  std::array<std::string, 2> not_started;
  std::size_t started = 0;
  for (std::size_t k = 0; k < 2; ++k) {
    Path::Side& side = path.sides[k];
    if (!side.not_opened.empty()) continue;
    try {
      side.camera->arm();
      ++started;
    } catch (const CameraError& e) {
      if (!path.options.one_camera_will_do) throw;
      not_started[k] = std::string("it could not be started: ") + e.what();
      side.camera->stop();
    }
  }
  if (started == 0) {
    std::string why;
    for (std::size_t k = 0; k < 2; ++k) {
      why += (k == 0 ? "" : "; ") + (not_started[k].empty() ? path.sides[k].not_opened : not_started[k]);
    }
    throw CameraError("no camera could be started: " + why);
  }
  for (std::size_t k = 0; k < 2; ++k) {
    if (!not_started[k].empty()) path.sides[k].not_opened = not_started[k];
  }
  path.armed.store(true, std::memory_order_release);
  for (Path::Side& side : path.sides) side.for_receiver.call();
}

void Tracker::stop() noexcept {
  path_->stopping.store(true, std::memory_order_relaxed);
  for (Path::Side& side : path_->sides) side.for_receiver.call();
}

bool Tracker::wait(std::chrono::nanoseconds longest) noexcept {
  if (!path_->finished.load(std::memory_order_acquire)) path_->for_owner.wait(longest.count());
  return path_->finished.load(std::memory_order_acquire);
}

std::optional<std::uint64_t> Tracker::change(const Change& to, std::optional<std::uint64_t> after) {
  Path& path = *path_;
  if (!path.settings_settled()) return std::nullopt;
  std::array<std::optional<Finder>, 2> made;
  for (std::size_t k = 0; k < 2; ++k) {
    const CameraFacts& camera = path.sides[k].camera->facts();
    made[k].emplace(to.find[k], static_cast<int>(camera.width), static_cast<int>(camera.height), static_cast<float>(camera.um_per_px));
    (void)Judge(to.judge[k], camera.rate_hz);  // throws for what it cannot use
  }
  path.coming.finder = std::move(made);
  path.coming.judge = to.judge;
  path.numbers[(path.settings_change.changes() + 1) % 2].store(to.number, std::memory_order_release);
  const auto start = static_cast<std::uint32_t>(path.settings_change.newest() / AtOnePulse::kPulses);
  const auto from = path.settings_change.change(after ? AtOnePulse::place(start, std::min(*after, AtOnePulse::kPulses) + 1) : 0);
  if (!from) throw std::invalid_argument("the pulse count is too high for a change");
  return AtOnePulse::pulse(*from);
}

std::optional<std::uint64_t> Tracker::record(Recorder* to) noexcept {
  Path& path = *path_;
  if (!path.recording_settled()) return std::nullopt;
  path.recorders[(path.recording_change.changes() + 1) % 2].store(to, std::memory_order_release);
  const auto from = path.recording_change.change(0);
  return from ? std::optional(AtOnePulse::pulse(*from)) : std::nullopt;
}

bool Tracker::has_room() const noexcept { return path_->recording_change.newest() + 1 < AtOnePulse::kLast; }

bool Tracker::settled() noexcept { return path_->settings_settled() && path_->recording_settled(); }

Tracker::Counts Tracker::counts() const noexcept {
  Counts counts;
  for (std::size_t eye = 0; eye < 2; ++eye) {
    const Path::Side& side = path_->sides[eye];
    counts.eyes[eye] = {side.images, side.passed_over + side.too_late, side.repeated, side.incomplete};
    std::copy(side.fine.begin(), side.fine.end(), counts.eyes[eye].fine.begin());
    std::copy(side.coarse.begin(), side.coarse.end(), counts.eyes[eye].coarse.begin());
    counts.eyes[eye].p1_seen = side.p1_seen, counts.eyes[eye].p1_sum = static_cast<double>(side.p1_sum) / 256;
    counts.eyes[eye].p1_dim = side.p1_dim, counts.eyes[eye].p1_two = side.p1_two, counts.eyes[eye].p1_too_dim = side.p1_too_dim;
    Tracker::EyeCounts& to = counts.eyes[eye];
    const auto um = [](const std::atomic<std::int64_t>& sum) { return static_cast<double>(sum.load()) / 256; };
    to.p1_wide_seen = side.p1_wide_seen, to.p4_wide_seen = side.p4_wide_seen, to.place_seen = side.place_seen;
    to.p1_wide_um = um(side.p1_wide), to.p4_wide_um = um(side.p4_wide), to.place_x_um = um(side.place_x), to.place_y_um = um(side.place_y);
  }
  counts.send = path_->sender->counts();
  counts.new_runs = path_->new_runs;
  counts.new_times = path_->new_times;
  counts.untrusted = path_->untrusted;
  counts.apart = path_->apart;
  counts.without_sample = path_->without_sample;
  counts.now = {path_->said_pulse, path_->said_at, path_->said_error, path_->said_run, path_->said_flags};
  return counts;
}

std::optional<std::string> Tracker::over(Eye eye) const {
  const Path::Side& side = path_->side(eye);
  if (!side.received_all.load(std::memory_order_acquire)) return std::nullopt;
  return std::string(side.why);
}

bool Tracker::lost(Eye eye) const noexcept {
  const Path::Side& side = path_->side(eye);
  return side.received_all.load(std::memory_order_acquire) && side.lost;
}

CameraReport Tracker::report(Eye eye) const { return path_->side(eye).report; }

void Tracker::record_from_start(Recorder* to) noexcept { path_->recorders[0].store(to, std::memory_order_release); }

std::optional<CameraHeat> Tracker::heat(Eye eye) const noexcept {
  const Path::Side& side = path_->side(eye);
  return side.not_opened.empty() ? side.camera->heat() : std::nullopt;
}

}  // namespace xgaze
