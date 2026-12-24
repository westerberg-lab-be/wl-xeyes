#include "xgaze/clock.hpp"

#include <poll.h>
#include <sys/socket.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>
#include <random>
#include <stdexcept>
#include <thread>
#include <utility>

#include "bytes.hpp"
#include "udp.hpp"

namespace xgaze {
namespace {

constexpr std::array kMagic{std::byte{'X'}, std::byte{'E'}, std::byte{'T'}, std::byte{'M'}};
constexpr std::int64_t kAskEveryNs = 100'000'000;
/// A clock is read in steps: 42 ns on one of our development machines, 1 ns on Linux.
constexpr double kGrainNs = 100;

bool is_time(std::int64_t ns) { return ns >= 0 && ns < kNoClock; }

std::int64_t up(double ns) { return static_cast<std::int64_t>(std::ceil(ns + kGrainNs)); }

}  // namespace

// The messages ---------------------------------------------------------------------------------------

std::array<std::byte, TimeMessage::kBytes> pack(const TimeMessage& message) noexcept {
  std::array<std::byte, TimeMessage::kBytes> out{};
  ByteWriter to(out.data());
  to.put(kMagic);
  to.put(message.sequence);
  to.put(message.sent);
  to.put(message.received);
  to.put(message.answered);
  return out;
}

std::optional<TimeMessage> unpack_time(std::span<const std::byte> data) noexcept {
  if (data.size() != TimeMessage::kBytes) return std::nullopt;
  ByteReader from(data.data());
  auto magic = kMagic;
  TimeMessage message;
  from.get(magic);
  from.get(message.sequence);
  from.get(message.sent);
  from.get(message.received);
  from.get(message.answered);
  if (magic != kMagic) return std::nullopt;
  return message;
}

// The rig's clock ------------------------------------------------------------------------------------

RigTime TimeMap::at(std::int64_t ours) const noexcept {
  if (!known_) return {ours, kNoError, false};
  // The longer since the last answer, the further the rate may have wandered from what it was.
  const double age = std::abs(static_cast<double>(ours - least_at_)) / 1e9;
  const double wander = ClockPair::kWander * (1 + age / 10);
  const double slowest = slowest_ - wander, fastest = fastest_ + wander;
  const auto since_most = static_cast<double>(ours - most_at_), since_least = static_cast<double>(ours - least_at_);
  const double most = most_ + since_most * (since_most >= 0 ? fastest : slowest);
  const double least = least_ + since_least * (since_least >= 0 ? slowest : fastest);
  double guess = middle_ + rate_ * static_cast<double>(ours - middle_at_);
  if (least <= most) guess = std::clamp(guess, least, most);
  const double error = std::max(most - guess, guess - least);
  return {ours + apart_ + std::llround(guess), up(error), enough_ && ours - newest_ <= ClockPair::kSilentNs};
}

ClockPair::ClockPair(double keep_s, double best) : keep_ns_(std::llround(keep_s * 1e9)), best_(best) {
  if (!(keep_s > 0 && keep_s <= 1000)) throw std::invalid_argument("keep_s is not above 0");
  if (!(best > 0 && best <= 1)) throw std::invalid_argument("best is no part of 1");
  kept_.reserve(256);
  quick_.reserve(256);
}

ClockPair::Offer ClockPair::offer(std::int64_t t0, std::int64_t t1, std::int64_t t2, std::int64_t t3) noexcept {
  if (!is_time(t0) || !is_time(t1) || !is_time(t2) || !is_time(t3) || t3 < t0 || t2 < t1) return Offer::refused;
  if (t3 - t0 > kSilentNs) return Offer::refused;  // it says nothing of now
  // Less time here than it spent there, by more than two rates can explain.
  if (static_cast<double>((t2 - t1) - (t3 - t0)) > kFastest * static_cast<double>(t3 - t0) + kGrainNs) return Offer::refused;

  if (kept_.empty()) map_.apart_ = t1 - t0;
  const auto apart = [&](std::int64_t theirs, std::int64_t ours) { return static_cast<double>(theirs - ours - map_.apart_); };
  Exchange now{t0, t3, apart(t1, t0), apart(t2, t3)};
  std::erase_if(kept_, [&](const Exchange& e) { return t3 - e.t3 > keep_ns_; });
  if (kept_.size() == kept_.capacity()) kept_.erase(kept_.begin());
  kept_.push_back(now);
  Offer answer = Offer::taken;
  if (!rates()) {
    answer = Offer::disagrees;
    enough_ = kEnoughAgain;
    map_.apart_ = t1 - t0;
    now = {t0, t3, apart(t1, t0), apart(t2, t3)};
    kept_.assign(1, now);
    rates();
  }
  map_.known_ = true;
  map_.newest_ = t3;
  map_.enough_ = kept_.size() >= enough_;
  map_.slowest_ = slowest_;
  map_.fastest_ = fastest_;
  fit();
  return answer;
}

/// What each two exchanges prove of the mean rate between them: the clocks were no more than so far apart at the one,
/// and no less at the other.
bool ClockPair::rates() noexcept {
  double at_least = -kFastest, at_most = kFastest;
  for (const Exchange& a : kept_) {
    for (const Exchange& b : kept_) {
      const auto dt = static_cast<double>(a.t0 - b.t3);
      const double change = a.most - b.least + 2 * kGrainNs;
      if (dt > 0) at_most = std::min(at_most, change / dt);
      if (dt < 0) at_least = std::max(at_least, change / dt);
    }
  }
  // Two spans' mean rates may differ by as much as a rate may wander, and no more.
  if (at_least > at_most + kWander || at_least > kFastest || at_most < -kFastest) return false;
  slowest_ = std::min(at_least, at_most);
  fastest_ = std::max(at_least, at_most);
  return true;
}

void ClockPair::fit() noexcept {
  const std::int64_t newest = kept_.back().t3;
  const Exchange* recent = &kept_.back();
  const double spread = fastest_ - slowest_ + 2 * kWander;
  const auto reach = [&](const Exchange& e) { return e.took() + spread * static_cast<double>(newest - e.t3); };
  for (const Exchange& e : kept_) {
    if (newest - e.t3 <= kRecentNs && reach(e) < reach(*recent)) recent = &e;
  }
  map_.most_at_ = recent->t0;
  map_.most_ = recent->most;
  map_.least_at_ = recent->t3;
  map_.least_ = recent->least;

  quick_.resize(kept_.size());
  std::iota(quick_.begin(), quick_.end(), std::size_t{0});
  const auto count = static_cast<std::size_t>(std::ceil(best_ * static_cast<double>(kept_.size())));
  std::nth_element(quick_.begin(), quick_.begin() + static_cast<std::ptrdiff_t>(count - 1), quick_.end(),
                   [&](std::size_t a, std::size_t b) { return kept_[a].took() < kept_[b].took(); });
  // A line through the middles of the quickest. Times from the newest, in s.
  double t = 0, y = 0, tt = 0, ty = 0;
  const auto middle = [&](std::size_t k) {
    const Exchange& e = kept_[quick_[k]];
    return std::pair{static_cast<double>((e.t0 - newest) + (e.t3 - e.t0) / 2) / 1e9, (e.most + e.least) / 2};
  };
  for (std::size_t k = 0; k < count; ++k) t += middle(k).first, y += middle(k).second;
  t /= static_cast<double>(count);
  y /= static_cast<double>(count);
  for (std::size_t k = 0; k < count; ++k) {
    const auto [at, apart] = middle(k);
    tt += (at - t) * (at - t);
    ty += (at - t) * (apart - y);
  }
  // Two or fewer say nothing of a rate that is better than what is proven of it.
  const double rate = count > 2 && tt > 0 ? ty / tt / 1e9 : (slowest_ + fastest_) / 2;
  map_.rate_ = std::clamp(rate, slowest_, fastest_);
  map_.middle_at_ = newest + std::llround(t * 1e9);
  map_.middle_ = y;
}

std::array<std::byte, TimeMessage::kBytes> TimeAsker::ask(std::int64_t now) noexcept {
  asked_[next_ % asked_.size()] = {next_, now, true};
  ++counts_.asked;
  return pack(TimeMessage{next_++, now, 0, 0});
}

bool TimeAsker::answer(std::span<const std::byte> data, std::int64_t now) noexcept {
  exchange_.reset();
  const std::optional<TimeMessage> message = unpack_time(data);
  Question* question = message ? &asked_[message->sequence % asked_.size()] : nullptr;
  if (!question || !question->open || question->sequence != message->sequence || question->sent != message->sent ||
      message->received == 0 || message->answered == 0) {
    ++counts_.refused;
    return false;
  }
  question->open = false;
  const ClockPair::Offer taken = clocks_.offer(message->sent, message->received, message->answered, now);
  exchange_ = {message->sequence, message->sent, message->received, message->answered, now, taken};
  if (taken == ClockPair::Offer::refused) {
    ++counts_.refused;
    return false;
  }
  ++counts_.answered;
  if (taken == ClockPair::Offer::disagrees) ++counts_.disagreed;
  return true;
}

void NewestMap::give(const TimeMap& map) noexcept {
  maps_[giving_] = map;
  giving_ = between_.exchange(giving_ | kFresh, std::memory_order_acq_rel) & kWhich;
}

const TimeMap& NewestMap::take() noexcept {
  if (between_.load(std::memory_order_relaxed) & kFresh) {
    reading_ = between_.exchange(reading_, std::memory_order_acq_rel) & kWhich;
  }
  return maps_[reading_];
}

struct RigClock::Asking {
  Asking(const std::string& address, std::function<void(const TimeExchange&)> told)
      : socket(connected_udp(address)), each(std::move(told)), asker(std::uniform_int_distribution<std::uint32_t>()(device)) {}

  void run() noexcept {
    const Clock& clock = real_clock();
    std::int64_t next = clock.now();
    std::array<std::byte, 64> bytes;
    while (!stopping.load(std::memory_order_relaxed)) {
      if (clock.now() >= next) {
        next = std::max(next + kAskEveryNs, clock.now());
        const auto question = asker.ask(clock.now());
        // One that does not go out has no answer, and is counted so.
        [[maybe_unused]] const ssize_t sent = ::send(socket.get(), question.data(), question.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
        asked.store(asker.counts().asked, std::memory_order_relaxed);
      }
      pollfd there{socket.get(), POLLIN, 0};
      const std::int64_t left = std::clamp<std::int64_t>(next - clock.now(), 0, kAskEveryNs);
      if (poll(&there, 1, static_cast<int>(left / 1'000'000 + 1)) <= 0) continue;
      const ssize_t got = recv(socket.get(), bytes.data(), bytes.size(), MSG_DONTWAIT);
      const std::int64_t now = clock.now();
      if (got < 0) continue;  // "nobody there", said of a question before
      if (asker.answer(std::span(bytes).first(static_cast<std::size_t>(got)), now)) map.give(asker.clocks().map());
      if (each && asker.exchange()) each(*asker.exchange());
      answered.store(asker.counts().answered, std::memory_order_relaxed);
      refused.store(asker.counts().refused, std::memory_order_relaxed);
      disagreed.store(asker.counts().disagreed, std::memory_order_relaxed);
    }
  }

  Descriptor socket;
  const std::function<void(const TimeExchange&)> each;
  std::random_device device;
  TimeAsker asker;
  NewestMap map;
  std::atomic<bool> stopping{false};
  std::atomic<std::uint64_t> asked{0}, answered{0}, refused{0}, disagreed{0};
  std::thread thread;
};

RigClock::RigClock(const std::string& address, std::function<void(const TimeExchange&)> each)
    : asking_(std::make_unique<Asking>(address, std::move(each))) {}

RigClock::~RigClock() { stop(); }

void RigClock::start() {
  asking_->thread = std::thread([this] { asking_->run(); });
}

void RigClock::stop() noexcept {
  asking_->stopping.store(true, std::memory_order_relaxed);
  if (asking_->thread.joinable()) asking_->thread.join();
}

NewestMap& RigClock::map() noexcept { return asking_->map; }

TimeAsker::Counts RigClock::counts() const noexcept {
  return {asking_->asked, asking_->answered, asking_->refused, asking_->disagreed};
}

// A camera's clock -----------------------------------------------------------------------------------

CameraClock::Forgot CameraClock::image(std::int64_t camera_ns, std::uint32_t exposure_ns, std::int64_t arrived_ns) noexcept {
  if (!delay_ || !is_time(arrived_ns) || camera_ns <= -kNoClock || camera_ns >= kNoClock) return Forgot::nothing;
  forgot_ = Forgot::nothing;
  const std::int64_t after = arrived_ns - camera_ns - exposure_ns;
  // Backward, or nothing for so long that the rate is anyone's guess.
  if (open_ && camera_ns < last_) forget(Forgot::went_back);
  else if (open_ && camera_ns - last_ > ClockPair::kSilentNs) forget(Forgot::silent);
  if (!open_) apart_ = after;
  double late = static_cast<double>(after - apart_);
  if (known_) {
    const Middle now = offset(camera_ns);
    // Here sooner than any image can be: the camera's clock was set.
    if (late - static_cast<double>(delay_->least_ns) < static_cast<double>(now.ns - now.error_ns)) forget(Forgot::early);
  }
  if (!open_) {
    apart_ = after;
    late = 0;
  }
  last_ = camera_ns;
  if (open_ && camera_ns - open_->from >= kGroupNs) close();
  if (!open_) {
    open_ = {camera_ns, camera_ns, late};
  } else if (late < open_->late) {
    open_->late = late;
    open_->at = camera_ns;
  }
  return forgot_;
}

/// Of the `kWindow` groups that end with the one so many before the last: the image that came soonest after its
/// exposure, the two clocks' rates apart by `rate`.
CameraClock::Line CameraClock::quickest(std::size_t newest, double rate) const noexcept {
  const Group& first = group(newest + kWindow - 1);
  Line line{first.at, first.from, first.late};
  for (std::size_t age = newest; age < newest + kWindow; ++age) {
    const Group& g = group(age);
    if (g.late < line.late + rate * static_cast<double>(g.at - line.at)) {
      line.at = g.at;
      line.late = g.late;
    }
  }
  return line;
}

void CameraClock::close() noexcept {
  groups_[end_ % kGroups] = *open_;
  open_.reset();
  ++end_;
  count_ = std::min(count_ + 1, kGroups);
  if (count_ < kWindow) return;

  const auto spread = static_cast<double>(delay_->most_ns - delay_->least_ns);
  rate_ = 0;
  rate_error_ = ClockPair::kFastest;
  if (count_ >= 3 * kWindow) {
    // Twice: how far a window's quickest may be off depends on the rate that is looked for.
    for (int turn = 0; turn < 2; ++turn) {
      const Line then = quickest(count_ - kWindow, rate_), now = quickest(0, rate_);
      const double slack = std::abs(rate_) * kGroupNs + rate_error_ * kGroupNs * (kWindow + 1);
      const auto dt = static_cast<double>(now.at - then.at);
      const double rate = (now.late - then.late) / dt, error = (spread + slack + 2 * kGrainNs) / dt;
      if (error >= rate_error_) break;
      rate_ = rate;
      rate_error_ = error;
    }
  }
  line_ = quickest(0, rate_);
  known_ = true;
  const Middle now = offset(last_);
  const double at_least = static_cast<double>(now.ns - now.error_ns);
  bool agree = std::abs(rate_) - rate_error_ <= ClockPair::kFastest;
  for (std::size_t age = kWindow; age < count_ && agree; ++age) {
    const Group& g = group(age);
    const auto dt = static_cast<double>(last_ - g.at);
    const double at_most = g.late - static_cast<double>(delay_->least_ns) + (rate_ + rate_error_ + ClockPair::kWander) * dt;
    agree = at_least <= at_most + kGrainNs;
  }
  if (!agree) forget(Forgot::late);
}

void CameraClock::forget(Forgot why) noexcept {
  forgot_ = why;
  open_.reset();
  count_ = 0;
  known_ = false;
  ++started_over_;
}

CameraClock::Middle CameraClock::offset(std::int64_t camera_ns) const noexcept {
  const double wander = rate_error_ + ClockPair::kWander;
  const auto dt = static_cast<double>(camera_ns - line_.at), since = static_cast<double>(camera_ns - line_.from);
  const double there = line_.late + rate_ * dt;
  const double most = there - static_cast<double>(delay_->least_ns) + wander * std::abs(dt);
  // One image of the window took no longer than the quickest can, but which one is not known.
  const double least = there - static_cast<double>(delay_->most_ns) - std::abs(rate_) * kGroupNs - wander * std::abs(since);
  return {std::llround((most + least) / 2), up((most - least) / 2)};
}

std::optional<CameraClock::Middle> CameraClock::middle(std::int64_t camera_ns, std::uint32_t exposure_ns) const noexcept {
  if (!known_ || camera_ns <= -kNoClock || camera_ns >= kNoClock) return std::nullopt;
  const Middle there = offset(camera_ns);
  return Middle{middle_of(camera_ns, exposure_ns) + apart_ + there.ns, there.error_ns};
}

// What goes on the cable -----------------------------------------------------------------------------

Onward::Given Onward::next(std::int64_t ours, std::int64_t wanted, std::int64_t arrived, bool exposed) noexcept {
  if (!ours_) {
    ours_ = ours;
    arrived_ = arrived;
    exposed_ = exposed;
    given_ = wanted;
    return {wanted, 0, false};
  }
  const bool alike = exposed == exposed_;
  const std::int64_t since = std::max<std::int64_t>(alike ? ours - *ours_ : arrived - arrived_, 0);
  const std::int64_t off = wanted - (given_ + since);
  ours_ = alike ? std::max(*ours_, ours) : ours;
  arrived_ = std::max(arrived_, arrived);
  exposed_ = exposed;
  if (off > kAnotherNs || off < -kAnotherNs) {
    given_ = wanted;
    ours_ = ours;
    arrived_ = arrived;
    return {wanted, 0, true};
  }
  // Half speed, and never less than 1 ns: a time that stood still would be refused by joining (`joining.md`).
  given_ = std::max(wanted, given_ + std::max<std::int64_t>(since / 2, 1));
  return {given_, given_ - wanted, false};
}

}  // namespace xgaze
