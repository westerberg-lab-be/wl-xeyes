#include <toml++/toml.hpp>

#include <array>
#include <cmath>
#include <optional>
#include <set>
#include <type_traits>

#include "xcore/toml_file.hpp"
#include "xcore/camera.hpp"

namespace xcore {
namespace {

/// One file's values, each asked for once by name.
class Values {
 public:
  Values(const std::string& path, const toml::table& table) : path_(path), table_(table) {}

  template <class T>
  void read(std::string_view name, T& value) {
    asked_.insert(std::string(name));
    const toml::node* node = table_.get(name);
    if (!node) fail("missing: " + std::string(name));
    if constexpr (std::is_same_v<T, std::string>) {
      if (!node->is_string()) fail(std::string(name) + " is not text");
      value = **node->as_string();
    } else {
      if constexpr (std::is_integral_v<T>) {
        if (!node->is_integer()) fail(std::string(name) + " is not a whole number");
        value = **node->as_integer();
      } else {
        if (!node->is_number()) fail(std::string(name) + " is not a number");
        value = node->is_integer() ? static_cast<T>(**node->as_integer()) : **node->as_floating_point();
      }
      if (!(std::isfinite(static_cast<double>(value)) && value > 0)) fail(std::string(name) + " is not above 0");
    }
  }

  /// Two numbers in ms, the first no more than the second and neither below 0; or nothing, if left out.
  std::optional<ImageDelay> delay(std::string_view name) {
    asked_.insert(std::string(name));
    const toml::node* node = table_.get(name);
    if (!node) return std::nullopt;
    const toml::array* list = node->as_array();
    const auto number = [&](std::size_t k) { return list->get(k)->is_number() ? list->get(k)->value<double>() : std::nullopt; };
    const auto least = list && list->size() == 2 ? number(0) : std::nullopt, most = least ? number(1) : std::nullopt;
    if (!most || !(*least >= 0 && *least <= *most && *most < 1000)) {
      fail(std::string(name) + " is not two numbers of ms, at least and at most");
    }
    return ImageDelay{std::llround(*least * 1e6), std::llround(*most * 1e6)};
  }

  /// How the camera sends its pixels: one of the names `pixel_format_named` knows, or mono8 if left out.
  PixelFormat format(std::string_view name) {
    asked_.insert(std::string(name));
    const toml::node* node = table_.get(name);
    if (!node) return PixelFormat::mono8;
    const auto format = node->is_string() ? pixel_format_named(**node->as_string()) : std::nullopt;
    if (!format) fail(std::string(name) + " is not mono8, mono10p, mono12p or mono16");
    return *format;
  }

  /// A name nobody asked for is a misspelling, or a number somebody thinks is used.
  void refuse_the_rest() const {
    for (const auto& [key, node] : table_) {
      if (!asked_.contains(std::string(key.str()))) fail("unknown: " + std::string(key.str()));
    }
  }

 private:
  [[noreturn]] void fail(const std::string& why) const { throw CameraError(path_ + ": " + why); }

  const std::string& path_;
  const toml::table& table_;
  std::set<std::string> asked_;
};

}  // namespace

CameraFacts load_camera(const std::string& path) {
  const toml::table table = parsed_toml(path);
  Values values(path, table);
  CameraFacts facts;
  values.read("name", facts.name);
  values.read("width_px", facts.width);
  values.read("height_px", facts.height);
  values.read("pixel_um", facts.pixel_um);
  values.read("um_per_px", facts.um_per_px);
  values.read("rate_hz", facts.rate_hz);
  values.read("exposure_ms", facts.exposure_ms);
  values.read("bits", facts.bits);
  values.read("read_noise_e", facts.read_noise_e);
  values.read("well_e", facts.well_e);
  values.read("dn_per_e", facts.dn_per_e);
  values.read("qe_850", facts.qe_850);
  values.read("camera_below_deg", facts.camera_below_deg);
  values.read("lamp_below_deg", facts.lamp_below_deg);
  facts.image_delay = values.delay("image_delay_ms");
  facts.pixel_format = values.format("pixel_format");
  values.refuse_the_rest();
  if (facts.bits > 16 || !fits(facts.pixel_format, static_cast<std::uint8_t>(facts.bits))) {
    throw CameraError(path + ": bits = " + std::to_string(facts.bits) + " cannot be sent as " + std::string(name_of(facts.pixel_format)) +
                      ": mono8 is 8 bits, mono10p 10, mono12p 12, mono16 10, 12 or 16");
  }
  return facts;
}

}  // namespace xcore
