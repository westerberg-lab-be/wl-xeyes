#pragma once

#include <string_view>

namespace xcore {

/// This library's version, "major.minor.patch", as its CMakeLists.txt declares it: wl-xgaze's own.
std::string_view version() noexcept;

}  // namespace xcore
