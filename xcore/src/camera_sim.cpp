#include <algorithm>
#include <cmath>
#include <utility>

#include "xcore/camera.hpp"
#include "xcore/version.hpp"

namespace xcore {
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

/// A picture drawn in 8 bits, as a deeper camera would send it: each value moved up, its new low bits from a fixed pattern, so its
/// highest 8 are the picture as drawn and the rest are not 0 (they are what keeping 10 bits is for).
std::vector<std::uint8_t> deeper(const std::vector<std::uint8_t>& drawn, const CameraFacts& facts) {
  const PixelFormat format = facts.pixel_format;
  if (format == PixelFormat::mono8) return drawn;
  const unsigned shift = static_cast<unsigned>(facts.bits) - 8;
  std::vector<std::uint16_t> values(drawn.size());
  for (std::size_t k = 0; k < drawn.size(); ++k) {
    values[k] = static_cast<std::uint16_t>(drawn[k] << shift | (mixed(k, 7) & ((1U << shift) - 1)));
  }
  std::vector<std::uint8_t> out(pixel_bytes(static_cast<std::uint16_t>(facts.width), static_cast<std::uint16_t>(facts.height), format));
  lay_out(values, format, out);
  return out;
}

std::vector<std::vector<std::uint8_t>> as_sent(std::vector<std::vector<std::uint8_t>> drawn, const CameraFacts& facts) {
  const auto pixels = static_cast<std::size_t>(facts.width * facts.height);
  for (auto& one : drawn) {
    if (one.size() == pixels) one = deeper(one, facts);
  }
  return drawn;
}

}  // namespace

bool Faults::drops(std::uint64_t frame) const noexcept { return falls_on(frame, drop_every, rng_seed, 1); }
bool Faults::delays(std::uint64_t frame) const noexcept { return falls_on(frame, late_every, rng_seed, 2); }
bool Faults::breaks(std::uint64_t frame) const noexcept { return falls_on(frame, broken_every, rng_seed, 3); }

SimCamera::SimCamera(CameraFacts facts, std::vector<std::vector<std::uint8_t>> images, double rate_hz,
                     Faults faults, Clock& clock)
    : Camera(std::move(facts)), images_(as_sent(std::move(images), facts_)), faults_(faults), clock_(clock), made_ns_(clock.now()) {
  if (images_.empty()) throw CameraError(facts_.name + ": no images to go round");
  for (std::size_t n = 0; n < images_.size(); ++n) {
    if (images_[n].size() != image_bytes()) {
      throw CameraError(facts_.name + ": image " + std::to_string(n) + " has " + std::to_string(images_[n].size()) +
                        " bytes, not " + std::to_string(facts_.width) + " x " + std::to_string(facts_.height) + " in " +
                        std::string(name_of(facts_.pixel_format)) + ", nor one byte a pixel");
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
  last_ready_ = clock_.now();
  // The first exposure began one exposure before: its image is there as the camera is armed, and each after it a period later.
  start_ = last_ready_ - std::llround(facts_.exposure_ms * 1e6);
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
    const std::int64_t on_time = std::llround(static_cast<double>(frame_ + faults_.missed_first) * 1e9 / facts_.rate_hz);
    const std::int64_t camera_ns = on_time + (faults_.clock_step_at && frame_ >= *faults_.clock_step_at ? faults_.clock_step_ns : 0);
    const std::int64_t late = !dies && faults_.delays(frame_) ? std::llround(faults_.late_ms * 1e6) : 0;
    // In memory the moment its exposure ends, never before: no image comes before its light is in (pitfall P46).
    const std::int64_t ready = std::max<std::int64_t>(last_ready_, start_ + on_time + std::llround(facts_.exposure_ms * 1e6) + late);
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
    header.bits = static_cast<std::uint8_t>(facts_.bits), header.format = facts_.pixel_format;
    header.triggers = frame_;  // every trigger made a frame, the dropped ones too
    header.gain_mdb = 0;       // as its model has it
    if (faults_.breaks(frame_)) {
      ++frame_;
      return Broken{header, "incomplete, as asked"};
    }
    return Image{images_[frame_++ % images_.size()], header};
  }
}

CameraReport simulated_report(const CameraFacts& facts) {
  CameraReport out{.read = "from the simulation's model"};
  out.maker = "wl-xeyes", out.model = "simulated", out.serial = "none: simulated", out.firmware = std::string(version());
  out.gain_mode = "none: the simulation's pictures as drawn", out.gain_db = 0.0, out.black_level = 0.0;
  out.pixel_format = std::string(name_of(facts.pixel_format)), out.bits = facts.bits;
  out.roi = std::array<std::int64_t, 4>{0, 0, facts.width, facts.height};  // the model draws the whole sensor
  out.binning = std::array<std::int64_t, 2>{1, 1};
  out.flip_x = out.flip_y = false;
  out.trigger_source = "the eye box's pulse", out.trigger_edge = "rising", out.trigger_delay_ns = 0;
  out.exposure_mode = "timed";
  out.pixel_repair = false, out.repaired_pixels = std::vector<std::array<std::int64_t, 2>>{}, out.corrections = "none";
  out.time_stamp_marks = "the start of the exposure", out.time_stamp_error_ns = 0;
  return out;
}

CameraHeat simulated_heat(double powered_s) noexcept {
  return {.sensor_c = 30 + 10 * (1 - std::pow(0.9, powered_s / 60)), .board_c = std::nullopt, .powered_s = powered_s};
}

CameraReport SimCamera::report() const { return simulated_report(facts_); }

std::optional<CameraHeat> SimCamera::heat() const noexcept { return simulated_heat(static_cast<double>(clock_.now() - made_ns_) / 1e9); }

}  // namespace xcore
