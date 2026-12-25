#include <toml++/toml.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <optional>
#include <set>
#include <sstream>

#include "lamp_dim.hpp"
#include "setting_names.hpp"
#include "toml_file.hpp"
#include "xgaze/setup.hpp"

namespace xgaze {
namespace {

[[noreturn]] void fail(const std::string& path, const std::string& why) { throw CameraError(path + ": " + why); }

/// A whole number that fits its place in a message; 0, not stated, if the file leaves it out.
template <class T>
T stated(const std::string& path, const toml::table& table, std::string_view name) {
  const toml::node* node = table.get(name);
  if (!node) return 0;
  const std::optional<std::int64_t> value = node->is_integer() ? node->value<std::int64_t>() : std::nullopt;
  if (!value || *value < 0 || *value > std::numeric_limits<T>::max()) {
    fail(path, std::string(name) + " is not a whole number from 0 to " + std::to_string(std::numeric_limits<T>::max()));
  }
  return static_cast<T>(*value);
}

/// What the file says under that name, of that kind; nothing if it is left out.
template <class T>
std::optional<T> said(const std::string& path, const toml::table& table, std::string_view name, const char* kind) {
  const toml::node* node = table.get(name);
  if (!node) return std::nullopt;
  const std::optional<T> value = node->value_exact<T>();
  if (!value) fail(path, std::string(name) + " is not " + kind);
  return value;
}

/// Every setting `table` names, into one eye. A name it does not know is a misspelling.
void read_into(Setup::OneEye& eye, const std::string& path, const toml::table& table, const std::string& where,
               const std::set<std::string_view>& others) {
  const auto known = setting_names(eye.find, eye.judge);
  for (const auto& [key, node] : table) {
    const std::string name(key.str());
    if (others.contains(name)) continue;
    const auto found = known.find(name);
    if (found == known.end()) fail(path, "unknown: " + where + name);
    const toml::array* list = node.as_array();
    const std::size_t given = list ? list->size() : 1;
    if (given != found->second.size()) {
      fail(path, where + name + " takes " + std::to_string(found->second.size()) + " numbers, not " + std::to_string(given));
    }
    for (std::size_t k = 0; k < given; ++k) {
      const toml::node& one = list ? *list->get(k) : node;
      const std::optional<double> value = one.is_number() ? one.value<double>() : std::nullopt;
      if (!value) fail(path, where + name + " is not a number");
      try {
        found->second[k](&*value);
      } catch (const std::invalid_argument& e) {
        fail(path, where + name + ": " + e.what());
      }
    }
  }
}

/// A person's words under `where`, each of its own kind. A name that is not on the list is a misspelling.
template <std::size_t N>
std::optional<Facts> facts(const std::string& path, const toml::node* node, const std::string& where, const std::array<FactName, N>& names) {
  if (!node) return std::nullopt;
  if (!node->is_table()) fail(path, where + " is not a table");
  Facts out;
  for (const auto& [key, value] : *node->as_table()) {
    const std::string name(key.str());
    const auto known = std::find_if(names.begin(), names.end(), [&](const FactName& one) { return one.name == name; });
    if (known == names.end()) fail(path, "unknown: " + where + "." + name);
    switch (known->kind) {
      case FactName::Kind::text:
        if (!value.is_string()) fail(path, where + "." + name + " is not text");
        out[name] = std::string(**value.as_string());
        break;
      case FactName::Kind::number: {
        const std::optional<double> number = value.is_number() ? value.value<double>() : std::nullopt;
        if (!number || !std::isfinite(*number)) fail(path, where + "." + name + " is not a number");
        out[name] = *number;
        break;
      }
      case FactName::Kind::yes_no:
        if (!value.is_boolean()) fail(path, where + "." + name + " is not true or false");
        out[name] = **value.as_boolean();
        break;
    }
  }
  return out;
}

}  // namespace

Setup load_setup(const std::string& path) {
  const toml::table file = parsed_toml(path);
  Setup out;
  out.setup = stated<std::uint16_t>(path, file, "setup");
  out.number = stated<std::uint32_t>(path, file, "number");
  out.barcode = {said<std::int64_t>(path, file, "barcode_bit", "a whole number"),
                 said<bool>(path, file, "barcode_inverted", "true or false"), std::nullopt, std::nullopt};
  const auto at = said<std::int64_t>(path, file, "barcode_read_at_ns", "a whole number"),
             error = said<std::int64_t>(path, file, "barcode_read_at_error_ns", "a whole number");
  if (at.has_value() != error.has_value()) fail(path, "barcode_read_at_ns and barcode_read_at_error_ns go together: a time without its error is not known");
  if (error && *error < 0) fail(path, "barcode_read_at_error_ns is less than 0");
  if (at) out.barcode.read_at = {*at, *error};
  out.barcode.protocol = said<std::string>(path, file, "barcode_protocol", "text");
  out.lamp = facts(path, file.get("lamp"), "lamp", kLampFacts);
  std::set<std::string_view> others{"setup", "number", "camera", "left", "right", "barcode_bit", "barcode_inverted", "barcode_read_at_ns",
                                    "barcode_read_at_error_ns", "barcode_protocol", "lamp"};
  SpaceLimits& space = out.space;
  for (const auto& [name, number] : {std::pair<std::string_view, double*>{"space_warn_hours", &space.warn_hours},
                                     {"space_condense_minutes", &space.condense_minutes},
                                     {"space_patches_hours", &space.patches_hours},
                                     {"space_rows_hours", &space.rows_hours},
                                     {"space_condensed_part", &space.condensed_part},
                                     {"space_look_s", &space.look_s},
                                     {"lab_clock_every_s", &out.lab_clock_every_s},
                                     {"temperature_every_s", &out.temperature_every_s},
                                     {"lamp_dim_part", &out.lamp_dim_part},
                                     {"lamp_dim_band", &out.lamp_dim_band},
                                     {"condensed_every_ms", &out.condensed.every_ms},
                                     {"condensed_audit_s", &out.condensed.audit_s},
                                     {"condensed_audit_every_s", &out.condensed.audit_every_s}}) {
    others.insert(name);
    const toml::node* node = file.get(name);
    if (!node) continue;
    const std::optional<double> value = node->is_number() ? node->value<double>() : std::nullopt;
    if (!value || !(*value >= 0) || *value > 1e6) fail(path, std::string(name) + " is not a number from 0 to 1000000");
    *number = *value;
  }
  if (space.condensed_part > 1) fail(path, "space_condensed_part is more than all of it");
  if (out.lamp_dim_part > 1) fail(path, "lamp_dim_part is more than all of it");
  if (!lamp_dim_band_allowed(out.lamp_dim_band)) fail(path, "lamp_dim_band is 0 to 0.2, as on the console");
  if (!lamp_dim_band_refused(out.lamp_dim_band, out.lamp_dim_part).empty()) {  // warned of, not refused: refusing would protect nothing
    const double was = out.lamp_dim_band;
    out.lamp_dim_band = lamp_dim_band_most(out.lamp_dim_part);
    std::ostringstream words;
    words << "the settings' file has lamp_dim_part " << out.lamp_dim_part << " and lamp_dim_band " << was
          << ", more than all of it together: the band is " << out.lamp_dim_band << ", so that the lamp's warning can end with P1 as bright as usual";
    out.notes.push_back(words.str());
  }
  if (out.condensed.audit_every_s > 0 && out.condensed.audit_s > out.condensed.audit_every_s) {
    fail(path, "condensed_audit_s is longer than condensed_audit_every_s, which it is a part of");
  }
  if (!(space.look_s > 0)) fail(path, "space_look_s is 0: the drives would never be looked at");
  for (const auto& [at, side] : {std::pair<std::size_t, std::string>{0, "left"}, {1, "right"}}) {
    const toml::node* node = file.get(side);
    if (node && !node->is_table()) fail(path, side + " is not a table");
    const toml::table none;
    const toml::table& own = node ? *node->as_table() : none;
    Setup::OneEye& eye = out.eyes[at];
    read_into(eye, path, file, "", others);
    read_into(eye, path, own, side + ".", {"camera", "optics"});
    eye.optics = facts(path, own.get("optics"), side + ".optics", kOpticsFacts);

    const toml::node* camera = own.contains("camera") ? own.get("camera") : file.get("camera");
    if (!camera) fail(path, "missing: camera, for the " + side + " eye");
    if (!camera->is_string()) fail(path, "camera is not text");
    eye.camera = load_camera((std::filesystem::path(path).parent_path() / **camera->as_string()).string());
  }
  return out;
}

}  // namespace xgaze
