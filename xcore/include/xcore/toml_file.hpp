#pragma once

#include <toml++/toml.hpp>

#include <sstream>
#include <string>

#include "xcore/camera.hpp"

namespace xcore {

/// The file's values. Throws `CameraError`, naming the file and the line.
inline toml::table parsed_toml(const std::string& path) {
  try {
    return toml::parse_file(path);
  } catch (const toml::parse_error& e) {
    std::ostringstream why;
    why << path << ": " << e.description();
    if (e.source().begin) why << ", line " << e.source().begin.line;
    throw CameraError(why.str());
  }
}

}  // namespace xcore
