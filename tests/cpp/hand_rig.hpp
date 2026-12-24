#pragma once

// A tracker on two cameras whose images a test gives by hand.
#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

#include "plain_eye.hpp"
#include "socket_pair.hpp"
#include "xgaze/track.hpp"

namespace xgaze {

using namespace std::chrono_literals;

inline constexpr std::int64_t kMs = 1'000'000;
inline constexpr std::uint32_t kRun = 11;

inline CameraFacts at_rate(double rate_hz = 1000) { return {"test", kWide, kHigh, 9, kUm, rate_hz, 0.95, 8, 4.7, 19557, 0.1, 0.2, 35, 25}; }

/// A camera whose images are given by hand, at any time, from the test.
class HandCamera final : public Camera {
 public:
  explicit HandCamera(double rate_hz = 1000) : Camera(at_rate(rate_hz)) {}

  void give(std::uint64_t pulse, std::int64_t arrived_ns, const Picture& picture,
            live::Barcode barcode = live::Barcode::unknown, std::optional<std::int64_t> camera_ns = std::nullopt) {
    ImageHeader header;
    header.pulse = header.frame = pulse;
    // A camera's clock, one period a pulse: the tracker places each image by it (trigger_match.hpp).
    header.camera_ns = camera_ns.value_or(std::llround(static_cast<double>(pulse) * 1e9 / facts().rate_hz));
    header.arrived_ns = arrived_ns;
    header.barcode = barcode;
    header.eye = Eye::left;  // whatever a camera says: whose image it is, is for the tracker to know
    header.width = kWide;
    header.height = kHigh;
    put(Given{header, picture, "", true});
  }
  /// One that comes incomplete. **Its count and its frame are nonsense**, as nobody may rely on them; its time is not known, nor, with 0,
  /// when it came.
  void give_broken(std::int64_t arrived_ns, std::uint64_t pulse = 123'456'789) {
    ImageHeader header;
    header.pulse = header.frame = pulse, header.camera_ns = kCameraTimeUnknown, header.arrived_ns = arrived_ns;
    put(Given{header, {}, "", false});
  }
  /// From now on nothing but incomplete images, one a millisecond, once what was given is gone.
  void only_broken(bool on) { only_broken_.store(on); }
  /// Never says `Waited`: it waits for an image however long that takes.
  void never_waits(bool on) { never_waits_.store(on); }
  void end(std::string_view why) { put(Given{{}, {}, why, true}); }

 private:
  struct Given {
    ImageHeader header;
    Picture picture;
    std::string_view why;
    bool whole = true;
  };
  void put(Given given) {
    const std::lock_guard hold(mutex_);
    waiting_.push_back(std::move(given));
    there_.notify_one();
  }
  void do_open() override {}
  void do_arm() override {}
  void do_stop() noexcept override {}
  Next do_next(std::chrono::nanoseconds wait) noexcept override {
    std::unique_lock hold(mutex_);
    if (only_broken_ && !there_.wait_for(hold, 1ms, [&] { return !waiting_.empty(); })) return Broken{{}, "a test"};
    if (never_waits_) there_.wait(hold, [&] { return !waiting_.empty(); });
    if (!there_.wait_for(hold, wait, [&] { return !waiting_.empty(); })) return Waited{};
    now_ = std::move(waiting_.front());
    waiting_.pop_front();
    if (now_.why == "lost") return Lost{now_.why};
    if (!now_.why.empty()) return Ended{now_.why};
    if (!now_.whole) return Broken{now_.header, "a test"};
    return Image{now_.picture, now_.header};
  }

  std::atomic<bool> only_broken_{false}, never_waits_{false};
  std::mutex mutex_;
  std::condition_variable there_;
  // A list, not a deque: one ask for memory with every image, on every library. libstdc++'s deque asks for a block every
  // few images, and change_test.cpp counts what the test itself asks for as the same at every pulse.
  std::list<Given> waiting_;
  Given now_;
};

/// A tracker on two cameras of the test's own, its samples read back.
struct Rig {
  SocketPair cable;
  HandCamera* left = nullptr;
  HandCamera* right = nullptr;
  std::unique_ptr<Tracker> tracker;

  explicit Rig(Tracker::Options options) {
    auto l = std::make_unique<HandCamera>(), r = std::make_unique<HandCamera>();
    left = l.get(), right = r.get();
    tracker = std::make_unique<Tracker>(TrackedEye{std::move(l), {}, {}}, TrackedEye{std::move(r), {}, {}},
                                        std::make_unique<Sender>(cable.give(), live::Message{}), kRun, std::move(options));
    tracker->start();
  }
  void both(std::uint64_t pulse, std::int64_t arrived_ns, const Picture& picture) {
    left->give(pulse, arrived_ns, picture);
    right->give(pulse, arrived_ns, picture);
  }
  void end() {
    left->end("end of file");
    right->end("end of file");
    for (int tenth = 0; tenth < 300 && !tracker->wait(100ms); ++tenth) {
    }
    ASSERT_TRUE(tracker->wait(0ms)) << "it never ended";
  }
  std::uint64_t images(Eye eye) const { return tracker->counts().eyes[eye == Eye::right ? 1 : 0].images; }
  std::optional<live::Message> message() { return cable.take(10); }
};

/// Waits for something another thread does; not for ever.
inline bool comes(const std::function<bool()>& there) {
  for (int ms = 0; ms < 60'000; ++ms) {
    if (there()) return true;
    std::this_thread::sleep_for(1ms);
  }
  return false;
}

/// Opens once, for good.
class Gate {
 public:
  void open() { open_.store(true), open_.notify_all(); }
  void pass() const { open_.wait(false); }

 private:
  std::atomic<bool> open_{false};
};

/// Opens a gate when the test ends, made after the tracker: a test that failed would else hold its finder for ever.
struct AtTheEnd {
  Gate& gate;
  ~AtTheEnd() { gate.open(); }
};

}  // namespace xgaze
