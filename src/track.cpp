#include "xeyes/track.hpp"

#include <algorithm>
#include <atomic>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

#include "path.hpp"
#include "xeyes/pair.hpp"

namespace xeyes {
namespace {

constexpr std::chrono::milliseconds kPatience(100);  // how long a camera is waited on before looking up

constexpr std::size_t kOnTheWay = 64;                // the most images between two threads

/// Two cameras on one trigger expose together, to within 5 us by the design (§3.3). Past this they do not.
constexpr std::int64_t kTogetherNs = 20'000;

/// An image that came: what `pair` must know before it is measured, or if it never is.
struct Came {
  ImageHeader header;
  std::int64_t at_ns = 0;
  std::uint32_t start = 0;  // how many times that camera's pulse count had started over
  std::uint64_t place = Recorder::kNoPlace;  // in the video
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
  // For the files only: what the numbers above were made of.
  ImageHeader header;
  Found found;
  Patches patches;
};

/// Another run's number, never 0. The same one every time after the same one.
std::uint32_t next_run(std::uint32_t run) {
  run = run * 1664525U + 1013904223U;
  return run != 0 ? run : 1;
}

std::size_t bytes_of(const CameraFacts& facts) { return static_cast<std::size_t>(facts.width * facts.height); }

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
          newest(bytes_of(camera->facts())) {}

    const Eye eye;
    const std::unique_ptr<Camera> camera;
    const double um_per_px;
    Finder finder;
    Judge judge;
    CameraClock clock;  // the receiving thread's

    // From the receiving thread to the finding one, and from both to the pairing one.
    Newest newest;
    Queue<Came, kOnTheWay> came;
    Queue<Measured, kOnTheWay> measured;
    Wake for_finder, for_receiver;
    std::atomic<bool> received_all{false}, found_all{false};
    std::atomic<std::int64_t> quiet_until{0};  // in step: the camera had nothing by then

    // In step: how many measurements the pairing thread has taken, and how many of those are done with.
    std::uint64_t taken = 0;
    std::atomic<std::uint64_t> done{0};

    // The pairing thread's: how far this count's starts are behind the shared one, and since how many images.
    std::uint32_t ahead = 0;
    std::size_t apart = 0;
    // And the middles of its last exposures, each at its pulse's place.
    struct Exposed {
      std::uint64_t pulse = 0;
      std::optional<CameraClock::Middle> middle;
    };
    std::array<Exposed, kOnTheWay> exposed{};

    std::atomic<std::uint64_t> images{0}, passed_over{0}, too_late{0}, repeated{0};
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
  }

  Side& side(Eye eye) noexcept { return sides[eye == Eye::right ? 1 : 0]; }
  bool in_step() const noexcept { return options.in_step; }
  Recorder* recorder() const noexcept { return options.recorder; }

  void receive(Side& side) noexcept;
  void find(Side& side) noexcept;
  void pair() noexcept;

  // The pairing thread's own.
  void take(Side& side, const Came& came) noexcept;
  void take(Side& side, const Measured& measured) noexcept;
  void start_over(std::uint32_t start) noexcept;
  void send(std::optional<live::Sample> sample) noexcept;
  std::optional<CameraClock::Middle> middle(std::uint64_t pulse) noexcept;
  void new_run() noexcept;

  std::array<Side, 2> sides;
  const std::unique_ptr<Sender> sender;
  std::uint32_t run;
  const Options options;
  Wake for_pair, for_owner;
  std::atomic<bool> armed{false}, stopping{false}, finished{false};
  std::atomic<std::uint64_t> new_runs{0}, new_times{0}, untrusted{0}, apart{0};
  std::thread pairing;

  Pair pairs;
  std::uint32_t start = 0;  // the pulse count being paired
  std::int64_t now_ns = 0;
  Onward middles, sendings;  // the times on the cable
};

void Tracker::Path::receive(Side& side) noexcept {
  std::optional<std::uint64_t> last;
  std::uint32_t starts = 0;
  std::uint64_t given = 0;
  while (!armed.load(std::memory_order_acquire) && !stopping.load(std::memory_order_relaxed)) side.for_receiver.wait();
  while (!stopping.load(std::memory_order_relaxed)) {
    if (in_step() && side.done.load(std::memory_order_acquire) < given) {
      side.for_receiver.wait();
      continue;
    }
    if (in_step() && recorder() && recorder()->behind()) {  // a simulation can be faster than any disk
      side.for_receiver.wait(1'000'000);
      continue;
    }
    const std::int64_t asked = options.clock.now();
    const Next next = side.camera->next(kPatience);
    if (std::holds_alternative<Waited>(next)) {
      if (in_step() && options.clock.now() != asked) {  // a simulated camera moves the clock by waiting
        side.quiet_until.store(options.clock.now(), std::memory_order_release);
        for_pair.call();
      }
      continue;
    }
    const auto* image = std::get_if<Image>(&next);
    if (!image) {
      const auto* lost = std::get_if<Lost>(&next);
      side.why = lost ? lost->why : std::get<Ended>(next).why;
      side.lost = lost != nullptr;
      break;
    }
    ImageHeader header = image->header;
    header.eye = side.eye;
    const std::uint64_t place = recorder() ? recorder()->image(side.eye, header, image->pixels) : Recorder::kNoPlace;
    if (last == header.pulse) {  // a counter that stands still tells no two images apart
      side.repeated.fetch_add(1, std::memory_order_relaxed);
      side.images.fetch_add(1, std::memory_order_release);
      continue;
    }
    if (last && header.pulse < *last) ++starts;
    last = header.pulse;
    if (in_step()) options.clock.wait_until(header.arrived_ns);

    Copy& copy = side.newest.filling();
    std::copy(image->pixels.begin(), image->pixels.end(), copy.pixels.begin());
    copy.header = header;
    copy.start = starts;
    side.clock.image(header.camera_ns, header.exposure_ns, header.arrived_ns);
    // Full, the pairing thread has stood still for 64 images: that this one came is then not known there.
    const bool told = side.came.put({header, in_step() ? header.arrived_ns : options.clock.now(), starts, place,
                                     side.clock.middle(header.camera_ns, header.exposure_ns)});
    if (!told && recorder()) recorder()->not_noted();
    if (side.newest.give()) side.passed_over.fetch_add(1, std::memory_order_relaxed);
    side.images.fetch_add(1, std::memory_order_release);  // last, so one that is counted is on its way
    ++given;
    for_pair.call();
    side.for_finder.call();
  }
  if (side.why.empty()) side.why = "stopped";
  side.camera->stop();
  side.received_all.store(true, std::memory_order_release);
  side.for_finder.call();
}

void Tracker::Path::find(Side& side) noexcept {
  for (;;) {
    const bool last = side.received_all.load(std::memory_order_acquire);  // before looking, so none is missed
    const Copy* copy = side.newest.take();
    if (!copy) {
      if (last) break;
      side.for_finder.wait();
      continue;
    }
    const ImageHeader& header = copy->header;
    if (options.before_finding) options.before_finding(header.eye, header.pulse);
    Measured out;
    out.pulse = header.pulse;
    out.mid_ns = header.arrived_ns;  // when it came; `send` puts the middle in its place where it is known
    out.start = copy->start;
    out.barcode = header.barcode;
    out.found = side.finder.find(copy->pixels);
    out.sample = side.judge.judge(out.found, side.um_per_px, header.pulse);
    if (recorder()) {
      out.header = header;
      cut(out.patches, copy->pixels, header.width, header.height, out.found);
    }
    // In step, finding takes no time.
    out.ready_ns = in_step() ? header.arrived_ns : options.clock.now();
    if (options.after_finding) options.after_finding(header);
    if (!side.measured.put(out)) {
      side.too_late.fetch_add(1, std::memory_order_relaxed);
      if (recorder()) recorder()->not_noted();
    }
    for_pair.call();
  }
  side.found_all.store(true, std::memory_order_release);
  for_pair.call();
}

void Tracker::Path::pair() noexcept {
  for (;;) {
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
    now_ns = in_step() ? std::max({now_ns, quiet[0], quiet[1]}) : options.clock.now();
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
    if (due && !in_step()) {
      for_pair.wait(*due - now_ns);
    } else {
      for_pair.wait();
    }
  }
  finished.store(true, std::memory_order_release);
  for_owner.call();
}

void Tracker::Path::take(Side& side, const Came& came) noexcept {
  const std::uint32_t of = came.start + side.ahead;
  if (of > start) start_over(of);
  if (recorder()) recorder()->came(side.eye, came.header, came.place, {of, of == start ? run : 0});
  if (of != start) return;
  pairs.arrived(side.eye, came.header.pulse);
  side.exposed[came.header.pulse % side.exposed.size()] = {came.header.pulse, came.middle};
  if (in_step()) now_ns = std::max(now_ns, came.at_ns);
}

void Tracker::Path::take(Side& side, const Measured& measured) noexcept {
  ++side.taken;
  if (measured.start + side.ahead == start) {
    side.apart = 0;
  } else if (++side.apart > kOnTheWay) {
    // More than could have been on their way when the other count started over, so this one did not: the
    // other camera slipped alone. Believed again, or one bad count would cost this eye for good.
    side.ahead = start - measured.start;
  } else {
    side.too_late.fetch_add(1, std::memory_order_relaxed);
    if (recorder()) {
      recorder()->measured(side.eye, measured.header, {measured.start + side.ahead, 0}, measured.found, measured.sample, measured.patches);
    }
    return;
  }
  // Before its sample, so that the row knows what the sample was made of; and too late for one, all the same.
  if (recorder()) recorder()->measured(side.eye, measured.header, {start, run}, measured.found, measured.sample, measured.patches);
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
  for (Side& side : sides) side.exposed.fill({});
  new_run();
  new_runs.fetch_add(1, std::memory_order_relaxed);
}

void Tracker::Path::new_run() noexcept {
  run = next_run(run);
  sender->new_run(run);
  middles = sendings = Onward();
}

/// The middle of that pulse's exposure, ours, by the camera that knows it better. Nothing if neither does, or if they
/// put one exposure at two times.
std::optional<CameraClock::Middle> Tracker::Path::middle(std::uint64_t pulse) noexcept {
  std::optional<CameraClock::Middle> best;
  for (const Side& side : sides) {
    const Side::Exposed& exposed = side.exposed[pulse % side.exposed.size()];
    if (exposed.pulse != pulse || !exposed.middle) continue;
    if (best && std::abs(best->ns - exposed.middle->ns) > best->error_ns + exposed.middle->error_ns + kTogetherNs) {
      apart.fetch_add(1, std::memory_order_relaxed);
      return std::nullopt;
    }
    if (!best || exposed.middle->error_ns < best->error_ns) best = exposed.middle;
  }
  return best;
}

void Tracker::Path::send(std::optional<live::Sample> sample) noexcept {
  if (!sample) return;
  static constexpr TimeMap kNothing;
  const TimeMap& map = options.rig_time ? options.rig_time->take() : kNothing;
  const std::optional<CameraClock::Middle> ours = middle(sample->pulse), exposed = map.known() ? ours : std::nullopt;
  const std::int64_t arrived = std::clamp<std::int64_t>(sample->mid_ns, 0, kNoClock);
  const std::int64_t now = in_step() ? std::max(now_ns, arrived) : options.clock.now();
  const RigTime rig = map.at(exposed ? exposed->ns : arrived);
  const std::int64_t rig_now = map.at(now).ns;

  Onward::Given mid = middles.next(exposed ? exposed->ns : arrived, rig.ns), sent = sendings.next(now, rig_now);
  if (mid.another || sent.another) {
    new_run();
    new_times.fetch_add(1, std::memory_order_relaxed);
    mid = middles.next(exposed ? exposed->ns : arrived, rig.ns);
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
  const std::uint64_t refused = sender->counts().refused;
  const bool went = sender->send(*sample, at);
  if (!recorder()) return;
  const Sent became = went ? Sent::sent : sender->counts().refused > refused ? Sent::refused : Sent::not_taken;
  recorder()->sample(*sample, {start, run}, sender->header().settings,
                     {.sent_ns = at, .at_ns = exposed ? exposed->ns : arrived, .sent_pc_ns = now, .middle = ours}, became);
}

Tracker::Tracker(TrackedEye left, TrackedEye right, std::unique_ptr<Sender> sender, std::uint32_t run, Options options)
    : path_(std::make_unique<Path>(std::move(left), std::move(right), std::move(sender), run, std::move(options))) {}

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
  for (Path::Side& side : path.sides) side.camera->open();
  path.pairing = std::thread([&path] { path.pair(); });
  for (Path::Side& side : path.sides) {
    side.finding = std::thread([&path, &side] { path.find(side); });
    side.receiving = std::thread([&path, &side] { path.receive(side); });
  }
  // Last, so that making threads is over before the first image.
  for (Path::Side& side : path.sides) side.camera->arm();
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

Tracker::Counts Tracker::counts() const noexcept {
  Counts counts;
  for (std::size_t eye = 0; eye < 2; ++eye) {
    const Path::Side& side = path_->sides[eye];
    counts.eyes[eye] = {side.images, side.passed_over + side.too_late, side.repeated};
  }
  counts.send = path_->sender->counts();
  counts.new_runs = path_->new_runs;
  counts.new_times = path_->new_times;
  counts.untrusted = path_->untrusted;
  counts.apart = path_->apart;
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

}  // namespace xeyes
