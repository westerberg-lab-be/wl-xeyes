#include <algorithm>
#include <cmath>
#include <utility>

#include "xeyes/camera.hpp"

namespace xeyes {
namespace {

bool above_zero(double value) { return std::isfinite(value) && value > 0; }

/// A number that looks random, the same for the same two (SplitMix64's last step).
std::uint64_t mixed(std::uint64_t seed, std::uint64_t n) {
  std::uint64_t z = seed * 0x9E3779B97F4A7C15 + n;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EB;
  return z ^ (z >> 31);
}

bool falls_on(std::uint64_t frame, std::uint64_t every, std::uint64_t seed, std::uint64_t which) {
  if (every == 0) return false;
  const std::uint64_t place = seed == 0 ? every - 1 : mixed(mixed(seed, which), frame / every) % every;
  return frame % every == place;
}

}  // namespace

bool Faults::drops(std::uint64_t frame) const noexcept { return falls_on(frame, drop_every, rng_seed, 1); }
bool Faults::delays(std::uint64_t frame) const noexcept { return falls_on(frame, late_every, rng_seed, 2); }

SimCamera::SimCamera(CameraFacts facts, std::vector<std::vector<std::uint8_t>> images, double rate_hz,
                     Faults faults, Clock& clock)
    : Camera(std::move(facts)), images_(std::move(images)), faults_(faults), clock_(clock) {
  if (images_.empty()) throw CameraError(facts_.name + ": no images to go round");
  for (std::size_t n = 0; n < images_.size(); ++n) {
    if (images_[n].size() != image_bytes()) {
      throw CameraError(facts_.name + ": image " + std::to_string(n) + " has " + std::to_string(images_[n].size()) +
                        " bytes, not " + std::to_string(facts_.width) + " x " + std::to_string(facts_.height));
    }
  }
  if (!set("rate_hz", rate_hz)) throw CameraError(facts_.name + ": rate_hz is " + std::to_string(rate_hz));
  if (!set("exposure_ms", facts_.exposure_ms)) {
    throw CameraError(facts_.name + ": exposure_ms is " + std::to_string(facts_.exposure_ms));
  }
  if (faults_.drop_every == 1) throw CameraError(facts_.name + ": drop_every 1 leaves no image: use freeze_at");
  if (faults_.late_ms != 0 && !above_zero(faults_.late_ms)) {
    throw CameraError(facts_.name + ": late_ms is " + std::to_string(faults_.late_ms));
  }
}

bool SimCamera::do_set(std::string_view name, double value) noexcept {
  if (armed() || !above_zero(value)) return false;
  if (name == "rate_hz") {
    facts_.rate_hz = value;
    return true;
  }
  if (name == "exposure_ms" && value * 1e6 <= 0xFFFFFFFF) {
    facts_.exposure_ms = value;
    return true;
  }
  return false;
}

void SimCamera::do_arm() {
  start_ = last_ready_ = clock_.now();
  frame_ = 0;
}

Next SimCamera::do_next(std::chrono::nanoseconds wait) noexcept {
  const std::int64_t until = Camera::until(clock_.now(), wait);
  const auto waited = [&] {
    clock_.wait_until(until);
    return Waited{};
  };
  for (;;) {  // three turns at most: two dropped frames can meet where two groups do, never three
    if (faults_.freeze_at && frame_ >= *faults_.freeze_at) return waited();
    const bool dies = faults_.die_at && frame_ >= *faults_.die_at;
    if (!dies && faults_.drops(frame_)) {
      ++frame_;
      continue;
    }
    const std::int64_t camera_ns = std::llround(static_cast<double>(frame_) * 1e9 / facts_.rate_hz);
    const std::int64_t late = !dies && faults_.delays(frame_) ? std::llround(faults_.late_ms * 1e6) : 0;
    const std::int64_t ready = std::max(last_ready_, start_ + camera_ns + late);
    if (ready > until) return waited();
    clock_.wait_until(ready);
    if (dies) return Lost{"died, as asked"};
    last_ready_ = ready;
    ImageHeader header;
    header.frame = header.pulse = frame_;
    header.camera_ns = camera_ns;
    header.exposure_ns = static_cast<std::uint32_t>(std::llround(facts_.exposure_ms * 1e6));
    header.width = static_cast<std::uint16_t>(facts_.width);
    header.height = static_cast<std::uint16_t>(facts_.height);
    header.arrived_ns = ready;
    return Image{images_[frame_++ % images_.size()], header};
  }
}

}  // namespace xeyes
