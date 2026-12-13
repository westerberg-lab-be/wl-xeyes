#pragma once

#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "xeyes/record.hpp"

namespace xeyes {

/// Two example cameras of that rate and picture.
inline Setup plain_setup(double rate_hz, int wide, int high) {
  Setup out;
  out.setup = 3, out.number = 14;
  for (auto& eye : out.eyes) {
    eye.camera = {"test", wide, high, 9, 30, rate_hz, 0.95, 8, 4.7, 19557, 0.1, 0.2, 35, 25};
  }
  return out;
}

/// Plays the path's part to a recorder, one pulse at a time. Each eye is a letter:
///   g good, b blink, 4 P4 lost, u found but not believed, d dropped: no image, p passed over: never measured,
///   l measured too late. With no measurement in time in either eye there is no sample.
/// Every number is made of the pulse, so that a test can say what a row must hold.
class Feed {
 public:
  /// Images of so many bits, laid out so: as the setup's cameras have them.
  Feed(Recorder& recorder, SteppedClock& clock, double rate_hz, int wide, int high, PixelFormat format = PixelFormat::mono8, int bits = 8)
      : recorder_(recorder), clock_(clock), period_ns_(static_cast<std::int64_t>(1e9 / rate_hz)), wide_(wide), high_(high),
        format_(format), bits_(static_cast<std::uint8_t>(bits)),
        pixels_(pixel_bytes(static_cast<std::uint16_t>(wide), static_cast<std::uint16_t>(high), format)) {}

  Recorder::Counting counting{0, 1};
  /// The flags of the samples from now on: arrivals unless a test says otherwise.
  std::uint8_t flags = live::kArrivalTime;
  /// The pulse count starts over, or only the run number changes and the pulses go on.
  void start_over(std::uint32_t run) { counting = {counting.start + 1, run}, last_.reset(); }
  void another_clock(std::uint32_t run) { counting.run = run; }

  /// What the sample of a pulse says of time, and what this PC knew: each a number of its own.
  static Recorder::SampleTimes times(std::int64_t at) {
    return {.sent_ns = at + 100, .at_ns = at, .sent_pc_ns = at + 50, .middle = CameraClock::Middle{at - 475'000, 1234}};
  }

  void pulse(std::uint64_t pulse, char left, char right) {
    const std::int64_t at = 2'000'000'000 + static_cast<std::int64_t>(count_++) * period_ns_;
    clock_.wait_until(at);
    live::Sample sample;
    sample.pulse = pulse, sample.mid_ns = at, sample.flags = flags, sample.barcode = live::Barcode::high;
    if (last_) sample.gap = static_cast<std::uint16_t>(pulse - *last_ - 1);
    bool any = false;
    const std::array<char, 2> eyes{left, right};
    std::array<ImageHeader, 2> headers;
    for (std::size_t k = 0; k < 2; ++k) {
      live::EyeSample& eye = k == 0 ? sample.left : sample.right;
      if (eyes[k] == 'd') continue;
      headers[k] = image(side(k), pulse, at + static_cast<std::int64_t>(k), counting);
      eye.fine_mark = eye.coarse_mark = live::Mark::late;
      if (eyes[k] == 'p' || eyes[k] == 'l') continue;
      eye = judged(eyes[k], pulse);
      recorder_.measured(side(k), headers[k], counting, found(pulse), eye, patches(pulse));
      any = true;
    }
    if (any) {
      recorder_.sample(sample, counting, 14, times(at), Sent::sent);
      last_ = pulse;
    }
    for (std::size_t k = 0; k < 2; ++k) {
      if (eyes[k] == 'l') recorder_.measured(side(k), headers[k], counting, found(pulse), judged('g', pulse), patches(pulse));
    }
  }

  /// An image that belongs to no run being paired.
  void stray(Eye eye, std::uint64_t pulse) { image(eye, pulse, 1'500'000'000, {counting.start, 0}); }

  /// Until everything said so far is done. A pass takes what images gave and then the events: so the event of a
  /// pass that began after another's has everything before that behind it.
  void settled(const std::string& session) {
    for (int k = 0; k < 2; ++k) {
      const std::string name = "settled " + std::to_string(++settled_);
      while (!recorder_.event({.event = name})) std::this_thread::sleep_for(std::chrono::milliseconds(1));
      for (std::string text; text.find('"' + name + '"') == std::string::npos;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        std::ifstream in(session + "/events.jsonl");
        text.assign(std::istreambuf_iterator<char>(in), {});
      }
    }
  }

  static Found found(std::uint64_t pulse) {
    const double n = static_cast<double>(pulse % 1000);
    Found out;
    out.p1 = {100 + n / 8, 50}, out.p4 = {90, 40 - n / 8}, out.pupil = {95, 45 + n / 8}, out.axes_px = {100, 80};
    out.p1_height = 200, out.p4_height = 30, out.noise_dn = 2, out.rays_used = 64;
    return out;
  }

  static Patches patches(std::uint64_t pulse) {
    Patches out;
    for (Patches::One* one : {&out.p1, &out.p4}) one->at = {0, 0}, one->pixels.fill(static_cast<std::uint8_t>(pulse));
    return out;
  }

  static live::EyeSample judged(char how, std::uint64_t pulse) {
    using live::Mark;
    const Found f = found(pulse);
    const auto two = [](double x, double y) { return std::array{static_cast<float>(x), static_cast<float>(y)}; };
    live::EyeSample out;
    out.fine_mark = out.coarse_mark = how == 'b' ? Mark::blink : how == 'u' ? Mark::not_believable : Mark::good;
    if (how == 'b') return out;
    out.p1 = two(f.p1[0], f.p1[1]);
    if (how == 'u') return out;
    out.coarse = two(f.pupil[0] - f.p1[0], f.pupil[1] - f.p1[1]), out.coarse_confidence = 1;
    out.fine_mark = how == '4' ? Mark::p4_lost : Mark::good;
    if (how == 'g') out.fine = two(f.p1[0] - f.p4[0], f.p1[1] - f.p4[1]), out.fine_confidence = 0.5F;
    return out;
  }

 private:
  static Eye side(std::size_t k) { return k == 0 ? Eye::left : Eye::right; }

  ImageHeader image(Eye eye, std::uint64_t pulse, std::int64_t at, Recorder::Counting of) {
    ImageHeader header;
    header.eye = eye, header.barcode = live::Barcode::high;
    header.frame = 1000 + ++frames_[eye == Eye::right], header.pulse = pulse;
    header.camera_ns = at - 1'000'000'000, header.arrived_ns = at, header.exposure_ns = 950'000;
    header.width = static_cast<std::uint16_t>(wide_), header.height = static_cast<std::uint16_t>(high_);
    header.bits = bits_, header.format = format_;
    pixels_[0] = static_cast<std::uint8_t>(pulse);
    const std::uint64_t place = recorder_.image(eye, header, pixels_);
    recorder_.came(eye, header, place, of);
    return header;
  }

  Recorder& recorder_;
  SteppedClock& clock_;
  const std::int64_t period_ns_;
  const int wide_, high_;
  const PixelFormat format_;
  const std::uint8_t bits_;
  std::vector<std::uint8_t> pixels_;
  std::uint64_t count_ = 0;
  int settled_ = 0;
  std::array<std::uint64_t, 2> frames_{};
  std::optional<std::uint64_t> last_;
};

}  // namespace xeyes
