#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xgaze {

/// This build's version, "major.minor.patch", as CMakeLists.txt declares it.
std::string_view version() noexcept;

/// **Which program, exactly**, for the files: many builds share a version while it is being made, and a fault found later must
/// be traced to the sessions it touched.
struct Program {
  std::string name{}, version{};
  std::optional<std::string> commit{};  ///< the git commit it was built from; nothing outside a checkout
  std::optional<bool> dirty{};          ///< whether files git knows had been changed since; nothing where not known
  std::string build_type{}, compiler{};
  std::string sanitizers{};             ///< empty: none
  std::vector<std::pair<std::string, std::string>> libraries{};  ///< each one's name and version, as it says itself
  std::string system{};                 ///< the kernel's name and release
};
Program program();

}  // namespace xgaze
