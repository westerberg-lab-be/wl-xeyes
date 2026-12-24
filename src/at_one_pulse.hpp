#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>

namespace xgaze {

/// **One change that several threads go over to at one and the same pulse.** The two receiving threads ask, for each
/// image, whether it comes before the change or after; one other thread makes changes. Nobody waits for anybody.
///
/// The newest pulse any camera has passed and the number of changes made lie in one word. So a change takes its place
/// after everything that was already let through, exactly, however the threads are held up.
///
/// **One change at a time:** whoever makes them waits until every thread has gone over to the last one.
class AtOnePulse {
 public:
  /// A pulse's place among all pulses: how many times their count had started over, then the pulse.
  using Place = std::uint64_t;
  static constexpr std::uint64_t kPulses = std::uint64_t{1} << 36, kStarts = 1 << 12;  // two years at 1000/s
  static constexpr Place kLast = kPulses * kStarts - 1;
  static constexpr Place place(std::uint32_t start, std::uint64_t pulse) noexcept {
    return start >= kStarts || pulse >= kPulses ? kLast : start * kPulses + pulse;
  }
  static constexpr std::uint64_t pulse(Place place) noexcept { return place % kPulses; }

  /// This image is let through: after which change it comes. For each camera's thread, once an image.
  std::uint16_t pass(Place at) noexcept {
    std::uint64_t word = word_.load(std::memory_order_acquire);
    // It goes round again only if the other camera's thread, or a change, got in between: once for each.
    while (at > word >> 16 && !word_.compare_exchange_weak(word, at << 16 | (word & 0xFFFF), std::memory_order_acq_rel,
                                                           std::memory_order_acquire)) {
    }
    return after(at, static_cast<std::uint16_t>(word));
  }
  /// The same for something already let through.
  std::uint16_t of(Place at) const noexcept {
    return after(at, static_cast<std::uint16_t>(word_.load(std::memory_order_acquire)));
  }
  /// The newest change, for a camera that gives no images, if no image still to come belongs before it; else the one before.
  std::uint16_t without_images() const noexcept {
    const std::uint64_t word = word_.load(std::memory_order_acquire);
    return after((word >> 16) + 1, static_cast<std::uint16_t>(word));
  }

  /// Makes a change, and gives its place: not before `least`, and after all that was let through. What it brings must
  /// be in place before. Nothing if the count has gone too far for one.
  std::optional<Place> change(Place least) noexcept {
    std::uint64_t word = word_.load(std::memory_order_acquire);
    for (;;) {
      const Place from = std::max(least, (word >> 16) + 1);
      if (from >= kLast) return std::nullopt;
      const auto next = static_cast<std::uint16_t>(word + 1);
      from_[next % 2].store(from, std::memory_order_relaxed);
      if (word_.compare_exchange_weak(word, (word & ~std::uint64_t{0xFFFF}) | next, std::memory_order_acq_rel,
                                      std::memory_order_acquire)) {
        return from;
      }
    }
  }
  /// How many changes there were, and the newest pulse let through.
  std::uint16_t changes() const noexcept { return static_cast<std::uint16_t>(word_.load(std::memory_order_acquire)); }
  Place newest() const noexcept { return word_.load(std::memory_order_acquire) >> 16; }

 private:
  std::uint16_t after(Place at, std::uint16_t change) const noexcept {
    return at >= from_[change % 2].load(std::memory_order_relaxed) ? change : static_cast<std::uint16_t>(change - 1);
  }

  std::atomic<std::uint64_t> word_{0};  // the newest place let through, and 16 bits of changes
  std::array<std::atomic<Place>, 2> from_{};  // where the last two changes begin
};

}  // namespace xgaze
