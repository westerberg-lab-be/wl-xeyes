#include "xgaze/pair.hpp"

#include <algorithm>
#include <utility>

namespace xgaze {

void Pair::arrived(Eye eye, std::uint64_t pulse) noexcept { came_[index(eye)][pulse % kRemembered] = pulse; }

bool Pair::came(std::size_t eye, std::uint64_t pulse) const noexcept { return came_[eye][pulse % kRemembered] == pulse; }

Pair::Held Pair::held(std::size_t eye, std::uint64_t pulse, std::int64_t mid_ns, const live::EyeSample& sample,
                      std::int64_t now_ns, live::Barcode barcode) noexcept {
  Held held;
  held.sample.pulse = pulse;
  held.sample.mid_ns = mid_ns;
  held.sample.barcode = barcode;
  side(held.sample, eye) = sample;
  held.has[eye] = true;
  held.since = now_ns;
  return held;
}

/// The sample as it goes out, with a word for an eye that is missing and the pulses skipped before it.
live::Sample Pair::finished(const Held& held) noexcept {
  live::Sample sample = held.sample;
  for (std::size_t eye = 0; eye < 2; ++eye) {
    if (held.has[eye]) continue;
    live::EyeSample missing;  // "no image", as one is built
    if (came(eye, sample.pulse)) missing.fine_mark = missing.coarse_mark = live::Mark::late;
    side(sample, eye) = missing;
  }
  if (held.has[0] && held.has[1]) sample.flags |= live::kInStep;
  if (last_) sample.gap = static_cast<std::uint16_t>(std::min<std::uint64_t>(sample.pulse - *last_ - 1, live::kGapMax));
  last_ = sample.pulse;
  return sample;
}

std::optional<live::Sample> Pair::offer(Eye eye, std::uint64_t pulse, std::int64_t mid_ns, const live::EyeSample& sample,
                                        std::int64_t now_ns, live::Barcode barcode) noexcept {
  const std::size_t at = index(eye);
  if (last_ && pulse <= *last_) {
    ++late_[at];
    return std::nullopt;
  }
  arrived(eye, pulse);
  if (held_ && held_->sample.pulse == pulse) {
    if (held_->has[at]) return std::nullopt;  // the same one twice: the first stands
    Held now = *std::exchange(held_, std::nullopt);
    // By the two times, not by when this is asked: a slow caller makes no eye late, nor a late one good.
    if (now_ns - now.since >= wait_) {
      ++late_[at];
      return finished(now);
    }
    if (now.since - now_ns >= wait_) {
      ++late_[1 - at];
      return finished(held(at, pulse, mid_ns, sample, now_ns, barcode));
    }
    now.has[at] = true;
    side(now.sample, at) = sample;
    now.sample.mid_ns = std::min(now.sample.mid_ns, mid_ns);
    live::Barcode& line = now.sample.barcode;
    if (line == live::Barcode::unknown) {
      line = barcode;
    } else if (barcode != live::Barcode::unknown && barcode != line) {
      line = live::Barcode::unknown;
    }
    return finished(now);
  }
  const Held mine = held(at, pulse, mid_ns, sample, now_ns, barcode);
  if (held_ && pulse < held_->sample.pulse) return finished(mine);  // the other eye is past it already
  const std::optional<Held> before = std::exchange(held_, mine);
  if (!before) return std::nullopt;
  return finished(*before);
}

std::optional<live::Sample> Pair::tick(std::int64_t now_ns) noexcept {
  if (!held_ || (now_ns - held_->since < wait_ && !alone())) return std::nullopt;
  return finished(*std::exchange(held_, std::nullopt));
}

std::optional<std::int64_t> Pair::due() const noexcept {
  if (!held_) return std::nullopt;
  return alone() ? held_->since : held_->since + wait_;
}

}  // namespace xgaze
