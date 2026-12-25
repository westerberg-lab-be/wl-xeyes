#include "xgaze/version.hpp"

#include <sys/utsname.h>
#include <zmq.h>
#include <zstd.h>

#include <nlohmann/json.hpp>
#include <toml++/toml.hpp>
#include <zmq.hpp>

#include "commit.inc"  // XGAZE_COMMIT, XGAZE_DIRTY: cmake/commit.cmake, at every build

namespace xgaze {
namespace {

std::string dotted(int major, int minor, int patch) {
  return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
}

}  // namespace

std::string_view version() noexcept { return XGAZE_VERSION; }

Program program() {
  Program out{.name = "wl-xeyes", .version = XGAZE_VERSION, .build_type = XGAZE_BUILD_TYPE, .compiler = XGAZE_COMPILER,
              .sanitizers = XGAZE_SANITIZERS};
  const std::string commit = XGAZE_COMMIT, dirty = XGAZE_DIRTY;
  if (!commit.empty()) out.commit = commit;
  if (!dirty.empty()) out.dirty = dirty == "yes";
  int major = 0, minor = 0, patch = 0;
  zmq_version(&major, &minor, &patch);
  out.libraries = {{"zstd", ZSTD_versionString()},
                   {"libzmq", dotted(major, minor, patch)},
                   {"cppzmq", dotted(CPPZMQ_VERSION_MAJOR, CPPZMQ_VERSION_MINOR, CPPZMQ_VERSION_PATCH)},
                   {"nlohmann_json", dotted(NLOHMANN_JSON_VERSION_MAJOR, NLOHMANN_JSON_VERSION_MINOR, NLOHMANN_JSON_VERSION_PATCH)},
                   {"tomlplusplus", dotted(TOML_LIB_MAJOR, TOML_LIB_MINOR, TOML_LIB_PATCH)}};
  utsname system{};
  if (uname(&system) == 0) out.system = std::string(system.sysname) + " " + system.release;  // never its name on the network
  return out;
}

}  // namespace xgaze
