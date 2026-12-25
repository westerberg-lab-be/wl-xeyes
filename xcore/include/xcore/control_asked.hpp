#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <nlohmann/json.hpp>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "xcore/control_shape.hpp"

/// A console's request as `docs/contracts/control.md` has it, taken apart: the same for whoever answers it.
namespace xcore {

using Json = nlohmann::ordered_json;

/// A "no", and why, in plain words.
struct No : std::runtime_error {
  using std::runtime_error::runtime_error;
};

inline std::string short_(double value) {
  std::array<char, 32> text;
  std::snprintf(text.data(), text.size(), "%.6g", value);
  return text.data();
}

/// Somebody else's words, safe to say again: cut short, and nothing in it but plain letters.
inline std::string in_quotes(std::string_view text) {
  std::string out = "\"";
  for (const char c : text.substr(0, 40)) out += c >= ' ' && c <= '~' && c != '"' ? c : '?';
  return out + (text.size() > 40 ? "...\"" : "\"");
}

inline bool valid_utf8(const std::string& text) {
  try {
    (void)Json(text).dump();
    return true;
  } catch (const Json::exception&) {
    return false;
  }
}

/// A request's values, asked for by name. What nobody asked for is a mistake, and is named.
class Asked {
 public:
  explicit Asked(const Json& all) : all_(all) {}

  const Json* maybe(const char* name) {
    known_.insert(name);
    const auto at = all_.find(name);
    return at == all_.end() || at->is_null() ? nullptr : &*at;
  }
  const Json& must(const char* name) {
    const Json* const value = maybe(name);
    if (!value) throw No(std::string(name) + " is missing");
    return *value;
  }
  static std::string text(const Json& value, const std::string& name, std::size_t longest) {
    if (!value.is_string()) throw No(name + " is not text");
    const std::string& is = value.get_ref<const std::string&>();
    if (is.empty()) throw No(name + " is empty");
    if (is.size() > longest) throw No(name + " is longer than " + std::to_string(longest) + " bytes");
    if (!valid_utf8(is) || std::any_of(is.begin(), is.end(), [](char c) { return static_cast<unsigned char>(c) < ' ' || c == 127; })) {
      throw No(name + " holds what is not text");
    }
    return is;
  }
  std::string text(const char* name, std::size_t longest = 64) { return text(must(name), name, longest); }
  /// Whoever did it, for the files. A console that asks by itself says so.
  std::string who() {
    const std::string is = text("who");
    if (is == "automatic") throw No("who is a person, or the program that asks; \"automatic\" is this program's own word");
    return is;
  }
  bool yes(const char* name) {
    const Json& value = must(name);
    if (!value.is_boolean()) throw No(std::string(name) + " is not true or false");
    return value.get<bool>();
  }
  /// A whole number, sent as one: 40.0 is not.
  std::int64_t whole(const char* name) {
    const Json& value = must(name);
    if (!value.is_number_integer()) throw No(std::string(name) + " is not a whole number");
    if (value.is_number_unsigned() && value.get<std::uint64_t>() > std::uint64_t{std::numeric_limits<std::int64_t>::max()}) {
      throw No(std::string(name) + " is too large");
    }
    return value.get<std::int64_t>();
  }
  static double number(const Json& value, const std::string& name) {
    if (!value.is_number()) throw No(name + " is not a number");
    const double is = value.get<double>();
    if (!std::isfinite(is)) throw No(name + " is not a finite number");
    return is;
  }
  /// After everything was asked for, and before anything is done.
  void nothing_else() const {
    for (const auto& [name, value] : all_.items()) {
      if (!known_.contains(name)) throw No("unknown: " + in_quotes(name));
    }
  }

 private:
  const Json& all_;
  std::set<std::string, std::less<>> known_{"v", "id", "do"};
};

/// An answer's first names, before anything is known of the request: a "no".
inline Json answer_to_nobody() { return {{"v", 1}, {"id", 0}, {"ok", false}, {"why", ""}}; }

/// A whole request of this version: `do` in it is text, and `id` a whole number. Its id goes into `answer` as soon as it is
/// known. Throws `No`.
inline Json request_in(std::span<const std::uint8_t> bytes, Json& answer) {
  if (bytes.size() > kLongestRequest) throw No("longer than " + std::to_string(kLongestRequest) + " bytes");
  if (!one_msgpack_value(bytes)) throw No("not one whole msgpack value");
  Json asked = Json::from_msgpack(bytes, true, false);
  if (!asked.is_object()) throw No("not a map with text for its names");
  const auto id = asked.find("id");
  if (id != asked.end() && id->is_number_integer()) answer["id"] = *id;
  const auto format = asked.find("v");
  if (format == asked.end() || !format->is_number_integer() || *format != 1) throw No("v is not 1, the version of these messages that this program speaks");
  if (id == asked.end() || !id->is_number_integer()) throw No("id is not a whole number");
  const auto what = asked.find("do");
  if (what == asked.end() || !what->is_string()) throw No("do is not text: which command is this?");
  return asked;
}

/// As it goes to the console. There is always something to send.
inline std::vector<std::uint8_t> packed(const Json& answer) noexcept {
  try {
    return Json::to_msgpack(answer);
  } catch (...) {  // no memory, or words that are no text: still an answer
    static constexpr std::string_view kWhy = "this program could not answer";
    std::vector<std::uint8_t> out{0x84, 0xA1, 'v', 1, 0xA2, 'i', 'd', 0, 0xA2, 'o', 'k', 0xC2, 0xA3, 'w', 'h', 'y',
                                  static_cast<std::uint8_t>(0xA0 | kWhy.size())};
    out.insert(out.end(), kWhy.begin(), kWhy.end());
    return out;
  }
}

}  // namespace xcore
