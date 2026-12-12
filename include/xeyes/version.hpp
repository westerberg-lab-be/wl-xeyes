#pragma once

#include <string_view>

namespace xeyes {

/// This build's version, "major.minor.patch", as CMakeLists.txt declares it.
std::string_view version() noexcept;

}  // namespace xeyes
