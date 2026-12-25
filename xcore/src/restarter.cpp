#include "xcore/restarter.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace xcore {
namespace {

constexpr std::int64_t kHeldUpNs = 250'000'000;  // between two looks: then this program stood still, and perhaps the whole PC
constexpr std::int64_t kStuckNs = 1'000'000'000;  // after it was ended at once

std::int64_t ns(double s) { return std::llround(s * 1e9); }

std::string short_(double value) {
  std::array<char, 32> text;
  std::snprintf(text.data(), text.size(), "%.4g", value);
  return text.data();
}

}  // namespace

void Restarter::look(std::int64_t now) {
  if (looked_at_ != 0 && now - looked_at_ > kHeldUpNs) fresh_at_ = now;
  looked_at_ = now;
  switch (step_) {
    case Step::before: start(now); return;
    case Step::up: {
      const std::int64_t alive = program_.alive_ns(), sent = program_.sent_ns();
      lived_ = lived_ || alive != 0;
      if (const auto how = program_.gone()) {
        never_began_ = started_ == 1 && !lived_;
        return fault(now, *how);
      }
      if (sent != 0 && now - std::max(sent, fresh_at_) > ns(limits_.still_s)) {
        reason_ = "it stood still: no sample for " + short_(limits_.still_s) + " s";
        return end(now, limits_.end_within_s);
      }
      if (sent == 0 && now - std::max({alive, at_, fresh_at_}) > ns(limits_.start_within_s)) {
        reason_ = "it stood still before its first sample: no sign of life for " + short_(limits_.start_within_s) + " s";
        return end(now, limits_.end_within_s);
      }
      return;
    }
    case Step::ending:
      if (program_.gone()) {
        stuck_ = false;
        if (for_good_) step_ = Step::over;
        else if (planned_) start(now);
        else fault(now, reason_);
      } else if (killed_at_ == 0) {
        if (now - at_ > within_) killed_at_ = now, program_.end(true);
      } else if (!stuck_ && now - killed_at_ > kStuckNs) {
        stuck_ = true;
        reason_ += ". It cannot be ended: something it waits for, most likely a drive, does not answer. It still has the cameras, so no other is "
                   "started before it is gone";
      }
      return;
    case Step::waiting:
      if (now >= at_) start(now);
      return;
    case Step::down:
    case Step::over: return;
  }
}

void Restarter::fault(std::int64_t now, const std::string& why) {
  while (!faults_.empty() && now - faults_.front() > ns(limits_.within_s)) faults_.pop_front();
  reason_ = why;
  if (never_began_) {
    step_ = Step::down;
    return;
  }
  if (faults_.size() >= static_cast<std::size_t>(limits_.restarts)) {
    step_ = Step::down;
    reason_ = "it stopped " + std::to_string(faults_.size() + 1) + " times in " + short_(limits_.within_s / 60) +
              " minutes, and is not started again until a person says so. The last time: " + why;
    return;
  }
  at_ = now + ns(limits_.again_after_s * static_cast<double>(faults_.size()));
  faults_.push_back(now);
  who_.clear();
  step_ = Step::waiting;
  if (now >= at_) start(now);
}

void Restarter::start(std::int64_t now) {
  planned_ = false, lived_ = false;
  step_ = Step::up, at_ = now;
  const std::string why_not = program_.start(started_, reason_, who_);
  ++started_;
  if (why_not.empty()) return;
  never_began_ = started_ == 1;
  fault(now, why_not);
}

void Restarter::end(std::int64_t now, double within_s) {
  step_ = Step::ending, at_ = now, within_ = ns(within_s), killed_at_ = 0;
  program_.end(false);
}

std::string Restarter::again(const std::string& who, std::int64_t now) {
  if (step_ == Step::ending || for_good_) return stuck_ ? reason_ : "it is being ended already";
  if (step_ == Step::before) return "it has not been started yet";
  who_ = who;
  if (step_ == Step::down) faults_.clear();
  if (step_ == Step::up) {
    reason_ = "asked for by " + who;
    planned_ = true;
    end(now, limits_.close_within_s);
  } else {  // why it stopped is still what the files should say
    start(now);
  }
  return {};
}

void Restarter::stop(std::int64_t now) {
  if (for_good_) return;
  for_good_ = true;
  if (step_ == Step::up) end(now, limits_.close_within_s);
  else if (step_ != Step::ending) step_ = Step::over;
}

Restarter::Is Restarter::is() const noexcept {
  switch (step_) {
    case Step::up: return Is::running;
    case Step::down: return Is::stopped;
    case Step::over: return Is::over;
    default: return stuck_ ? Is::stopped : Is::restarting;
  }
}

}  // namespace xcore
