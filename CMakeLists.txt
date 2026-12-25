# wl-xgaze's C++ runtime. Ubuntu 24.04 ships CMake 3.28, the first that can
# leave a dependency out of `all` (EXCLUDE_FROM_ALL below).
cmake_minimum_required(VERSION 3.28)
project(wl_xgaze VERSION 0.0.1 LANGUAGES C CXX)  # C for zstd and BLAKE3 alone

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)  # none here; from 3.28 on it is on, and clang then needs a tool Ubuntu has apart
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(XGAZE_SANITIZE "Build with the address and undefined-behavior sanitizers" OFF)
option(XGAZE_SANITIZE_THREADS "Build with the thread sanitizer" OFF)
if(XGAZE_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all)
  add_link_options(-fsanitize=address,undefined)
endif()

if(XGAZE_SANITIZE_THREADS)
  add_compile_options(-fsanitize=thread)
  add_link_options(-fsanitize=thread)
endif()

include(FetchContent)
# What wl-xspectator uses too: cameras, clocks, the console's link, and the libraries under them (docs/xcore.md).
add_subdirectory(xcore)

# Packs the video after a session. Pinned by hash; of its library only what packs and unpacks, built here by ourselves, and its own
# CMake project is not entered. Two licenses are offered, and we take the BSD one (docs/dependencies.md).
FetchContent_Declare(
  zstd
  URL https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz
  URL_HASH SHA256=eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3
  SOURCE_SUBDIR lib)
FetchContent_MakeAvailable(zstd)
file(GLOB ZSTD_SOURCES CONFIGURE_DEPENDS ${zstd_SOURCE_DIR}/lib/common/*.c ${zstd_SOURCE_DIR}/lib/compress/*.c ${zstd_SOURCE_DIR}/lib/decompress/*.c)
add_library(xgaze_zstd STATIC ${ZSTD_SOURCES})
target_include_directories(xgaze_zstd SYSTEM PUBLIC ${zstd_SOURCE_DIR}/lib)
target_compile_definitions(xgaze_zstd PRIVATE ZSTD_DISABLE_ASM=1)  # or one more language, for a little speed on one kind of PC
set_target_properties(xgaze_zstd PROPERTIES C_VISIBILITY_PRESET hidden)

# The sums in a session's DONE (docs/contracts/xeyes-files.md). Pinned by hash; its reference C implementation, of it only the
# portable code, built here by ourselves: no assembly and no instructions of one kind of PC, so the same on every PC. Its own
# CMake project (in c/) is not entered. Three licenses are offered, and we take CC0 (docs/dependencies.md).
FetchContent_Declare(
  blake3
  URL https://github.com/BLAKE3-team/BLAKE3/archive/refs/tags/1.8.7.tar.gz
  URL_HASH SHA256=c6782a28842b1c0478524ac06a4f2ede784038ee298d6e2162c0b089c4306a3c)
FetchContent_MakeAvailable(blake3)
add_library(xgaze_blake3 STATIC ${blake3_SOURCE_DIR}/c/blake3.c ${blake3_SOURCE_DIR}/c/blake3_dispatch.c ${blake3_SOURCE_DIR}/c/blake3_portable.c)
target_include_directories(xgaze_blake3 SYSTEM PUBLIC ${blake3_SOURCE_DIR}/c)
target_compile_definitions(xgaze_blake3 PRIVATE BLAKE3_NO_SSE2 BLAKE3_NO_SSE41 BLAKE3_NO_AVX2 BLAKE3_NO_AVX512 BLAKE3_USE_NEON=0)
set_target_properties(xgaze_blake3 PROPERTIES C_VISIBILITY_PRESET hidden)

add_library(xgaze
  src/control.cpp src/copy.cpp src/finder.cpp src/kept.cpp src/eye_box.cpp src/lamp.cpp src/live.cpp src/motors.cpp
  src/packed.cpp src/pair.cpp src/preview.cpp src/record.cpp src/record_again.cpp src/record_files.cpp src/hardware.cpp
  src/send.cpp src/storage_watch.cpp src/suggest.cpp src/toml_setup.cpp src/track.cpp src/validity.cpp src/version.cpp)
target_include_directories(xgaze PUBLIC include)
find_package(Threads REQUIRED)
target_link_libraries(xgaze PUBLIC xcore::xcore Threads::Threads
  PRIVATE xcore::toml xcore::json xcore::cppzmq libzmq xgaze_zstd xgaze_blake3)
# No fused multiply-adds: the finder's numbers then differ as little as they can from machine to machine,
# and from numpy's.
target_compile_options(xgaze PRIVATE -Wall -Wextra -Wpedantic -Werror -ffp-contract=off)
# The one place the version is written for C++. tests/test_skeleton.py holds Python's to it.
target_compile_definitions(xgaze PRIVATE XGAZE_VERSION="${PROJECT_VERSION}")
# Which build this is, for the files (`program` in live.json): the commit at every build, and how it was built.
add_custom_target(xgaze_commit COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_SOURCE_DIR} -DOUT=${CMAKE_BINARY_DIR}/commit.inc
                  -P ${CMAKE_SOURCE_DIR}/cmake/commit.cmake BYPRODUCTS ${CMAKE_BINARY_DIR}/commit.inc)
add_dependencies(xgaze xgaze_commit)
set(XGAZE_SANITIZERS "")
if(XGAZE_SANITIZE)
  set(XGAZE_SANITIZERS "address,undefined")
elseif(XGAZE_SANITIZE_THREADS)
  set(XGAZE_SANITIZERS "thread")
endif()
set_source_files_properties(src/version.cpp PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_BINARY_DIR} COMPILE_DEFINITIONS
  "XGAZE_BUILD_TYPE=\"${CMAKE_BUILD_TYPE}\";XGAZE_COMPILER=\"${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}\";XGAZE_SANITIZERS=\"${XGAZE_SANITIZERS}\"")

add_executable(xgaze_find src/xgaze_find.cpp)
set_target_properties(xgaze_find PROPERTIES OUTPUT_NAME xgaze-find)
target_link_libraries(xgaze_find PRIVATE xgaze)
target_compile_options(xgaze_find PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(xgaze_track src/xgaze_track.cpp)
set_target_properties(xgaze_track PROPERTIES OUTPUT_NAME xgaze-track)
target_link_libraries(xgaze_track PRIVATE xgaze xcore::backends)
target_compile_options(xgaze_track PRIVATE -Wall -Wextra -Wpedantic -Werror)

# Starts xgaze-track and watches it. Links only what it uses, and nothing of the path.
add_executable(xgaze_run src/xgaze_run.cpp)
set_target_properties(xgaze_run PROPERTIES OUTPUT_NAME xgaze-run)
target_link_libraries(xgaze_run PRIVATE xgaze xcore::json xcore::cppzmq libzmq)
target_compile_options(xgaze_run PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(xgaze_copy src/xgaze_copy.cpp)
set_target_properties(xgaze_copy PROPERTIES OUTPUT_NAME xgaze-copy)
target_link_libraries(xgaze_copy PRIVATE xgaze)
target_compile_options(xgaze_copy PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(xgaze_retrack src/xgaze_retrack.cpp)
set_target_properties(xgaze_retrack PROPERTIES OUTPUT_NAME xgaze-retrack)
target_link_libraries(xgaze_retrack PRIVATE xgaze)
target_compile_options(xgaze_retrack PRIVATE -Wall -Wextra -Wpedantic -Werror)

# What tools/measure_*.py run: both ends of the cable, the rig's and ours.
add_executable(xgaze_measure src/xgaze_measure.cpp)
set_target_properties(xgaze_measure PROPERTIES OUTPUT_NAME xgaze-measure)
target_link_libraries(xgaze_measure PRIVATE xgaze xcore::cppzmq libzmq)
target_compile_options(xgaze_measure PRIVATE -Wall -Wextra -Wpedantic -Werror)

include(CTest)
if(BUILD_TESTING)
  # Pinned by hash. An installed GoogleTest of this version or newer is used instead when there is one.
  FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.tar.gz
    URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
    FIND_PACKAGE_ARGS 1.18 NAMES GTest)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
  include(GoogleTest)

  add_executable(xgaze_tests
    tests/cpp/allocations.cpp tests/cpp/arm_test.cpp tests/cpp/at_one_pulse_test.cpp tests/cpp/backends_test.cpp tests/cpp/broken_test.cpp tests/cpp/camera_test.cpp tests/cpp/change_test.cpp
    tests/cpp/clock_test.cpp tests/cpp/control_test.cpp tests/cpp/copy_test.cpp tests/cpp/finder_test.cpp tests/cpp/hardware_test.cpp tests/cpp/lamp_test.cpp tests/cpp/live_test.cpp
    tests/cpp/no_alloc_test.cpp tests/cpp/pair_test.cpp tests/cpp/preview_test.cpp tests/cpp/record_test.cpp tests/cpp/recordings_test.cpp tests/cpp/restarter_test.cpp tests/cpp/send_test.cpp
    tests/cpp/sessions_test.cpp tests/cpp/setup_test.cpp tests/cpp/suggest_test.cpp tests/cpp/track_test.cpp tests/cpp/track_time_test.cpp tests/cpp/trigger_match_test.cpp tests/cpp/version_test.cpp)
  target_compile_definitions(xgaze_tests PRIVATE XGAZE_TESTS="${PROJECT_SOURCE_DIR}/tests")
  target_include_directories(xgaze_tests PRIVATE src)
  target_link_libraries(xgaze_tests PRIVATE xgaze xcore::backends xcore::json xcore::cppzmq libzmq GTest::gtest_main)
  target_compile_options(xgaze_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  gtest_discover_tests(xgaze_tests)

  # tests/test_live.py runs this: C++'s reading of each message, beside Python's.
  add_executable(xgaze_live_echo tests/cpp/live_echo.cpp)
  target_link_libraries(xgaze_live_echo PRIVATE xgaze)
  target_compile_options(xgaze_live_echo PRIVATE -Wall -Wextra -Wpedantic -Werror)

  # tests/test_rawvideo.py runs this: the images a file or pushed camera gives, as records again.
  add_executable(xgaze_raw_echo tests/cpp/raw_echo.cpp)
  target_link_libraries(xgaze_raw_echo PRIVATE xgaze)
  target_compile_options(xgaze_raw_echo PRIVATE -Wall -Wextra -Wpedantic -Werror)

  # tests/test_files.py runs this: a recorder driven from outside, and the maker of the golden session.
  add_executable(xgaze_record_tool tests/cpp/record_tool.cpp)
  target_link_libraries(xgaze_record_tool PRIVATE xgaze)
  target_compile_options(xgaze_record_tool PRIVATE -Wall -Wextra -Wpedantic -Werror)

  # tests/test_copy.py runs this: xgaze-copy as it is, with something going wrong at a call of the system that the test names.
  add_executable(xgaze_copy_tool src/xgaze_copy.cpp tests/cpp/copy_tool.cpp)
  target_link_libraries(xgaze_copy_tool PRIVATE xgaze ${CMAKE_DL_LIBS})
  target_compile_options(xgaze_copy_tool PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
