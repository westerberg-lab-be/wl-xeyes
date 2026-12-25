// The dummy back end: a "camera" that plays a raw video. It shows how a real one is written (docs/xcore.md).
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "xcore/backends.hpp"
#include "xcore/toml_file.hpp"

namespace {

/// Its settings file: every key has to be there, and no other may be.
struct Settings {
  std::string video;  ///< a raw video, from the settings file's folder on
  double gain_db = 0;
};

Settings read(const std::string& path) {
  const toml::table table = xcore::parsed_toml(path);
  const auto no = [&](const std::string& why) { return xcore::CameraError(path + ": " + why); };
  for (const auto& [key, value] : table) {
    if (key != "video" && key != "gain_db") throw no("unknown: " + std::string(key.str()));
  }
  for (const char* const name : {"video", "gain_db"}) {
    if (!table.contains(name)) throw no("missing: " + std::string(name));
  }
  const auto video = table["video"].value_exact<std::string>();
  const auto gain_db = table["gain_db"].value<double>();
  if (!video) throw no("video is not text");
  if (!gain_db || !std::isfinite(*gain_db)) throw no("gain_db is not a number");
  return {(std::filesystem::path(path).parent_path() / *video).string(), *gain_db};
}

class Dummy final : public xcore::Camera {
 public:
  Dummy(const xcore::CameraFacts& facts, std::string serial, const Settings& settings, xcore::Clock& clock)
      : Camera(facts), serial_(std::move(serial)), gain_db_(settings.gain_db), video_(settings.video, true, facts, clock) {}

  xcore::CameraReport report() const override {
    return {.read = "from the dummy", .maker = "nobody", .model = "dummy", .serial = serial_, .gain_db = gain_db_};
  }

 private:
  void do_open() override { video_.open(); }
  void do_arm() override { video_.arm(); }
  xcore::Next do_next(std::chrono::nanoseconds wait) noexcept override { return video_.next(wait); }
  void do_stop() noexcept override { video_.stop(); }

  const std::string serial_;
  const double gain_db_;
  xcore::FileCamera video_;
};

}  // namespace

WL_CAMERA_BACK_END(dummy, 1, asked) {
  if (asked.settings.empty()) throw xcore::CameraError("dummy:" + asked.serial + ": it needs a settings file of its own");
  return std::make_unique<Dummy>(asked.facts, asked.serial, read(asked.settings), asked.clock);
}
