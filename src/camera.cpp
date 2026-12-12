#include "xeyes/camera.hpp"

#include <unistd.h>

#include <array>
#include <limits>
#include <thread>
#include <utility>

#include "bytes.hpp"

namespace xeyes {
namespace {

constexpr std::array kMagic{std::byte{'X'}, std::byte{'I'}, std::byte{'M'}, std::byte{'G'}};

bool allowed(const ImageHeader& h) {
  return (h.eye == Eye::left || h.eye == Eye::right) && h.barcode <= live::Barcode::unknown && h.width > 0 && h.height > 0;
}

class RealClock final : public Clock {
 public:
  std::int64_t now() const noexcept override {
    return std::chrono::nanoseconds(std::chrono::steady_clock::now().time_since_epoch()).count();
  }
  void wait_until(std::int64_t ns) noexcept override {
    std::this_thread::sleep_until(std::chrono::steady_clock::time_point(std::chrono::nanoseconds(ns)));
  }
};

}  // namespace

std::size_t pack(const ImageHeader& h, std::span<std::byte> out) noexcept {
  if (!allowed(h) || out.size() < kImageHeaderBytes) return 0;
  ByteWriter to(out.data());
  to.put(kMagic);
  to.put(kImageVersion);
  to.put(h.eye);
  to.put(h.barcode);
  to.put(h.frame);
  to.put(h.pulse);
  to.put(h.camera_ns);
  to.put(h.exposure_ns);
  to.put(h.width);
  to.put(h.height);
  to.put(h.arrived_ns);
  return kImageHeaderBytes;
}

std::optional<ImageHeader> unpack_image_header(std::span<const std::byte> data) noexcept {
  if (data.size() < kImageHeaderBytes) return std::nullopt;
  ByteReader from(data.data());
  auto magic = kMagic;
  std::uint16_t version = 0;
  from.get(magic);
  from.get(version);
  if (magic != kMagic || version != kImageVersion) return std::nullopt;
  ImageHeader h;
  from.get(h.eye);
  from.get(h.barcode);
  from.get(h.frame);
  from.get(h.pulse);
  from.get(h.camera_ns);
  from.get(h.exposure_ns);
  from.get(h.width);
  from.get(h.height);
  from.get(h.arrived_ns);
  if (!allowed(h)) return std::nullopt;
  return h;
}

Clock& real_clock() noexcept {
  static RealClock clock;
  return clock;
}

void SteppedClock::wait_until(std::int64_t ns) noexcept {
  std::int64_t now = now_.load();
  while (now < ns && !now_.compare_exchange_weak(now, ns)) {
  }
}

void Descriptor::reset(int fd) noexcept {
  if (fd_ >= 0) close(fd_);
  fd_ = fd;
}

Camera::Camera(CameraFacts facts) : facts_(std::move(facts)) {
  const auto fits = [](std::int64_t size) { return size > 0 && size <= 0xFFFF; };
  if (!fits(facts_.width) || !fits(facts_.height)) {
    throw CameraError(facts_.name + ": an image of " + std::to_string(facts_.width) + " x " +
                      std::to_string(facts_.height) + " fits no record");
  }
  if (facts_.bits != 8) {
    throw CameraError(facts_.name + ": " + std::to_string(facts_.bits) + " bits, and a record holds one byte a pixel");
  }
}

void Camera::open() {
  if (state_ != State::closed) throw CameraError(facts_.name + ": already open");
  do_open();
  state_ = State::open;
  over_ = Ended{"not armed"};
}

bool Camera::set(std::string_view name, double value) noexcept { return do_set(name, value); }

void Camera::arm() {
  if (state_ != State::open) throw CameraError(facts_.name + (armed() ? ": already armed" : ": not open"));
  do_arm();
  state_ = State::armed;
  over_ = Waited{};
}

Next Camera::next(std::chrono::nanoseconds wait) noexcept {
  if (!std::holds_alternative<Waited>(over_)) return over_;
  const Next next = do_next(wait);
  if (std::holds_alternative<Lost>(next) || std::holds_alternative<Ended>(next)) over_ = next;
  return next;
}

void Camera::stop() noexcept {
  if (state_ != State::closed) do_stop();
  state_ = State::closed;
  over_ = Ended{"stopped"};
}

std::string_view Camera::refuses(const std::optional<ImageHeader>& header) const noexcept {
  if (!header) return "not an image record";
  if (header->width != facts_.width || header->height != facts_.height) return "an image of another size";
  return {};
}

std::int64_t Camera::until(std::int64_t now, std::chrono::nanoseconds wait) noexcept {
  constexpr std::int64_t kEnd = std::numeric_limits<std::int64_t>::max();
  if (wait.count() <= 0) return now;
  return now > kEnd - wait.count() ? kEnd : now + wait.count();
}

}  // namespace xeyes
