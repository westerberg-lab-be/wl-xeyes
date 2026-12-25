#pragma once

#include <fcntl.h>
#include <sys/select.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "xcore/camera.hpp"

/// What the threads of the path hand each other. Nothing here allocates once built, takes a lock, or makes
/// the thread that gives wait for the one that takes.
namespace xcore {

/// Wakes one thread that waits. A pipe, so that a wait can have an end, and so that a signal's handler may
/// wake too. A call before the wait is not lost.
class Wake {
 public:
  Wake() {
    std::array<int, 2> ends;
    if (pipe(ends.data()) != 0) throw CameraError(std::string("no pipe: ") + std::strerror(errno));
    out_.reset(ends[0]);
    in_.reset(ends[1]);
    for (const int end : ends) {
      if (end >= FD_SETSIZE || fcntl(end, F_SETFL, O_NONBLOCK) != 0 || fcntl(end, F_SETFD, FD_CLOEXEC) != 0) {
        throw CameraError("no pipe to wait on");
      }
    }
  }

  void call() const noexcept {
    const std::byte one{1};
    // Full, it holds calls enough.
    [[maybe_unused]] const ssize_t written = write(in_.get(), &one, 1);
  }

  /// Until called, or for `longest_ns`. It may also return for nothing: look again at what was waited for.
  void wait(std::optional<std::int64_t> longest_ns = std::nullopt) noexcept {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(out_.get(), &set);
    const std::int64_t ns = std::max<std::int64_t>(longest_ns.value_or(0), 0);
    const timespec longest{static_cast<time_t>(ns / 1'000'000'000), static_cast<long>(ns % 1'000'000'000)};
    pselect(out_.get() + 1, &set, nullptr, nullptr, longest_ns ? &longest : nullptr, nullptr);
    std::array<std::byte, 64> calls;
    [[maybe_unused]] const ssize_t taken = read(out_.get(), calls.data(), calls.size());
  }

 private:
  Descriptor out_, in_;
};

/// A queue from one thread to one other. Full, it takes no more.
template <class T, std::size_t kSize>
class Queue {
 public:
  bool put(const T& value) noexcept {
    const std::size_t at = end_.load(std::memory_order_relaxed);
    if (at - begin_.load(std::memory_order_acquire) == kSize) return false;
    items_[at % kSize] = value;
    end_.store(at + 1, std::memory_order_release);
    return true;
  }
  /// How many the taker may take now.
  std::size_t size() const noexcept {
    return end_.load(std::memory_order_acquire) - begin_.load(std::memory_order_relaxed);
  }
  const T& front() const noexcept { return items_[begin_.load(std::memory_order_relaxed) % kSize]; }
  void pop() noexcept { begin_.store(begin_.load(std::memory_order_relaxed) + 1, std::memory_order_release); }

 private:
  std::array<T, kSize> items_{};
  alignas(64) std::atomic<std::size_t> begin_{0};
  alignas(64) std::atomic<std::size_t> end_{0};
};

/// An image on its way to the finder, in memory of its own.
struct Copy {
  std::vector<std::uint8_t> pixels;
  ImageHeader header;
  std::uint32_t start = 0;  ///< how many times the pulse count had started over
  std::uint16_t settings = 0, recording = 0;  ///< which change of each it comes after
};

/// **The newest image, and only that.** One thread fills, one takes; neither waits. Three copies: one being
/// filled, one being read, one between them.
class Newest {
 public:
  explicit Newest(std::size_t bytes) {
    for (Copy& copy : copies_) copy.pixels.resize(bytes);
  }

  /// The filler's, until `give`.
  Copy& filling() noexcept { return copies_[filling_]; }
  /// Whether the one it takes the place of was never read.
  bool give() noexcept {
    const std::uint8_t was = between_.exchange(filling_ | kFresh, std::memory_order_acq_rel);
    filling_ = was & kWhich;
    return was & kFresh;
  }
  /// The newest, good until the next call; nothing if there is none newer than the last.
  const Copy* take() noexcept {
    if (!(between_.load(std::memory_order_relaxed) & kFresh)) return nullptr;
    reading_ = between_.exchange(reading_, std::memory_order_acq_rel) & kWhich;
    return &copies_[reading_];
  }

 private:
  static constexpr std::uint8_t kFresh = 4, kWhich = 3;
  std::array<Copy, 3> copies_;
  std::uint8_t filling_ = 0, reading_ = 1;
  std::atomic<std::uint8_t> between_{2};
};

}  // namespace xcore
