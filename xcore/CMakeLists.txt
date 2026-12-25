# The layer wl-xgaze shares with wl-xspectator (docs/xcore.md): cameras, clocks, the rules of the drive and of the restart, the
# console's link. It builds by itself, and knows nothing of the tracker.
cmake_minimum_required(VERSION 3.28)
project(wl_xcore VERSION 0.0.1 LANGUAGES C CXX)  # C for libzmq alone. The version is wl-xgaze's: tests/test_xcore.py

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)  # none here; from 3.28 on it is on, and clang then needs a tool Ubuntu has apart
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
# Reads the camera files. Pinned by hash. Its headers are all we use, so its own CMake project is not
# entered: `include/` holds no CMakeLists.txt. SYSTEM keeps our warnings to our code.
FetchContent_Declare(
  tomlplusplus
  URL https://github.com/marzer/tomlplusplus/archive/refs/tags/v3.5.1.tar.gz
  URL_HASH SHA256=4821c769370a6489b6a37814f16f3769eee0f2e733a5c129d5d99e2515a95c2b
  SOURCE_SUBDIR include)
FetchContent_MakeAvailable(tomlplusplus)
# Writes the .json and .jsonl files (and msgpack for the console's messages). Pinned by hash, its
# headers are all we use, and its own CMake project is not entered, as above.
FetchContent_Declare(
  nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  SOURCE_SUBDIR include)
FetchContent_MakeAvailable(nlohmann_json)
# The control messages and the pictures. Pinned by hash, unmodified, and a library of its own (shared) for its
# Mozilla license's sake: docs/dependencies.md. It asks CMake for a version as old as itself, which CMake 4 no longer
# gives without this word.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
foreach(off BUILD_STATIC BUILD_TESTS WITH_DOCS WITH_PERF_TOOL ENABLE_CPACK ENABLE_CURVE ENABLE_WS WITH_TLS ENABLE_DRAFTS
        WITH_LIBBSD ENABLE_PRECOMPILED)
  set(${off} OFF CACHE BOOL "" FORCE)
endforeach()
set(BUILD_SHARED ON CACHE BOOL "" FORCE)
FetchContent_Declare(
  libzmq
  URL https://github.com/zeromq/libzmq/releases/download/v4.3.5/zeromq-4.3.5.tar.gz
  URL_HASH SHA256=6653ef5910f17954861fe72332e68b03ca6e4d9c7160eb3a8de5a5a913bfab43
  EXCLUDE_FROM_ALL SYSTEM)
FetchContent_MakeAvailable(libzmq)
unset(CMAKE_POLICY_VERSION_MINIMUM)
# Its one header for C++. Its own CMake project is not entered, as above.
FetchContent_Declare(
  cppzmq
  URL https://github.com/zeromq/cppzmq/archive/refs/tags/v4.11.0.tar.gz
  URL_HASH SHA256=0fff4ff311a7c88fdb76fceefba0e180232d56984f577db371d505e4d4c91afd
  SOURCE_SUBDIR cmake)
FetchContent_MakeAvailable(cppzmq)

# Their headers, for whoever includes them. SYSTEM keeps our warnings to our code.
add_library(xcore_toml INTERFACE)
target_include_directories(xcore_toml SYSTEM INTERFACE ${tomlplusplus_SOURCE_DIR}/include)
add_library(xcore::toml ALIAS xcore_toml)
add_library(xcore_json INTERFACE)
target_include_directories(xcore_json SYSTEM INTERFACE ${nlohmann_json_SOURCE_DIR}/include)
add_library(xcore::json ALIAS xcore_json)
add_library(xcore_cppzmq INTERFACE)
target_include_directories(xcore_cppzmq SYSTEM INTERFACE ${cppzmq_SOURCE_DIR})
target_link_libraries(xcore_cppzmq INTERFACE libzmq)  # of no use without it
add_library(xcore::cppzmq ALIAS xcore_cppzmq)

# Whoever includes `toml_file.hpp`, `control_asked.hpp` or `control_socket.hpp` links xcore::toml, xcore::json or xcore::cppzmq too.
add_library(xcore STATIC
  src/camera.cpp src/camera_file.cpp src/camera_push.cpp src/camera_sim.cpp src/clock.cpp src/lab_clock.cpp src/restarter.cpp
  src/space.cpp src/toml_camera.cpp src/version.cpp)
add_library(xcore::xcore ALIAS xcore)
target_include_directories(xcore PUBLIC include)
find_package(Threads REQUIRED)
target_link_libraries(xcore PUBLIC Threads::Threads PRIVATE xcore::toml)
# As wl-xgaze's own: no fused multiply-adds, so that numbers differ as little as they can from machine to machine.
target_compile_options(xcore PRIVATE -Wall -Wextra -Wpedantic -Werror -ffp-contract=off)
target_compile_definitions(xcore PRIVATE XCORE_VERSION="${PROJECT_VERSION}")

# Cameras from elsewhere, by name: WL_CAMERA_BACKENDS. A program that takes them links xcore::backends too.
include(cmake/backends.cmake)
