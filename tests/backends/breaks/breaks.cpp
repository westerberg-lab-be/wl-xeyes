// A back end that keeps no promise: its settings file holds two words, where it throws ("make", "open", "arm", "report"; or "never") and what
// ("text": a std::runtime_error, "int": an int). They are read each time, so that a device can go wrong between two starts.
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "xcore/backends.hpp"

namespace {

void maybe(const std::string& path, const std::string& here) {
  std::ifstream file(path);
  std::string where, what;
  file >> where >> what;
  if (where != here) return;
  if (what == "int") throw 5;
  throw std::runtime_error("the device is gone");
}

class Breaks final : public xcore::Camera {
 public:
  Breaks(const xcore::CameraFacts& facts, std::string path, xcore::Clock& clock)
      : Camera(facts), path_(std::move(path)), blank_(facts, std::vector(1, std::vector<std::uint8_t>(image_bytes())), facts.rate_hz, xcore::Faults{}, clock) {}

  xcore::CameraReport report() const override {
    maybe(path_, "report");
    return {.read = "from the one that breaks"};
  }

 private:
  void do_open() override {
    maybe(path_, "open");
    blank_.open();
  }
  void do_arm() override {
    maybe(path_, "arm");
    blank_.arm();
  }
  xcore::Next do_next(std::chrono::nanoseconds wait) noexcept override { return blank_.next(wait); }
  void do_stop() noexcept override { blank_.stop(); }

  const std::string path_;
  xcore::SimCamera blank_;
};

}  // namespace

WL_CAMERA_BACK_END(breaks, 1, asked) {
  maybe(asked.settings, "make");
  return std::make_unique<Breaks>(asked.facts, asked.settings, asked.clock);
}
