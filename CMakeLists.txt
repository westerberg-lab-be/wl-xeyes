# wl-xeyes' C++ runtime. Ubuntu 24.04 ships CMake 3.28, the first that can
# leave a dependency out of `all` (EXCLUDE_FROM_ALL below).
cmake_minimum_required(VERSION 3.28)
project(wl_xeyes VERSION 0.0.1 LANGUAGES C CXX)  # C for zstd and BLAKE3 alone

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)  # none here; from 3.28 on it is on, and clang then needs a tool Ubuntu has apart
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(XEYES_SANITIZE "Build with the address and undefined-behavior sanitizers" OFF)
option(XEYES_SANITIZE_THREADS "Build with the thread sanitizer" OFF)
if(XEYES_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all)
  add_link_options(-fsanitize=address,undefined)
endif()

if(XEYES_SANITIZE_THREADS)
  add_compile_options(-fsanitize=thread)
  add_link_options(-fsanitize=thread)
endif()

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

# Packs the video after a session. Pinned by hash; of its library only what packs and unpacks, built here by ourselves, and its own
# CMake project is not entered. Two licenses are offered, and we take the BSD one (docs/dependencies.md).
FetchContent_Declare(
  zstd
  URL https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz
  URL_HASH SHA256=eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3
  SOURCE_SUBDIR lib)
FetchContent_MakeAvailable(zstd)
file(GLOB ZSTD_SOURCES CONFIGURE_DEPENDS ${zstd_SOURCE_DIR}/lib/common/*.c ${zstd_SOURCE_DIR}/lib/compress/*.c ${zstd_SOURCE_DIR}/lib/decompress/*.c)
add_library(xeyes_zstd STATIC ${ZSTD_SOURCES})
target_include_directories(xeyes_zstd SYSTEM PUBLIC ${zstd_SOURCE_DIR}/lib)
target_compile_definitions(xeyes_zstd PRIVATE ZSTD_DISABLE_ASM=1)  # or one more language, for a little speed on one kind of PC
set_target_properties(xeyes_zstd PROPERTIES C_VISIBILITY_PRESET hidden)

# The sums in a session's DONE (docs/contracts/xeyes-files.md). Pinned by hash; its reference C implementation, of it only the
# portable code, built here by ourselves: no assembly and no instructions of one kind of PC, so the same on every PC. Its own
# CMake project (in c/) is not entered. Three licenses are offered, and we take CC0 (docs/dependencies.md).
FetchContent_Declare(
  blake3
  URL https://github.com/BLAKE3-team/BLAKE3/archive/refs/tags/1.8.7.tar.gz
  URL_HASH SHA256=c6782a28842b1c0478524ac06a4f2ede784038ee298d6e2162c0b089c4306a3c)
FetchContent_MakeAvailable(blake3)
add_library(xeyes_blake3 STATIC ${blake3_SOURCE_DIR}/c/blake3.c ${blake3_SOURCE_DIR}/c/blake3_dispatch.c ${blake3_SOURCE_DIR}/c/blake3_portable.c)
target_include_directories(xeyes_blake3 SYSTEM PUBLIC ${blake3_SOURCE_DIR}/c)
target_compile_definitions(xeyes_blake3 PRIVATE BLAKE3_NO_SSE2 BLAKE3_NO_SSE41 BLAKE3_NO_AVX2 BLAKE3_NO_AVX512 BLAKE3_USE_NEON=0)
set_target_properties(xeyes_blake3 PROPERTIES C_VISIBILITY_PRESET hidden)

add_library(xeyes
  src/camera.cpp src/camera_file.cpp src/camera_push.cpp src/camera_sim.cpp src/clock.cpp src/control.cpp src/copy.cpp src/finder.cpp src/kept.cpp
  src/eye_box.cpp src/lab_clock.cpp src/lamp.cpp src/live.cpp src/motors.cpp src/packed.cpp src/pair.cpp src/preview.cpp src/record.cpp src/record_again.cpp
  src/record_files.cpp src/restarter.cpp src/hardware.cpp src/send.cpp
  src/space.cpp src/storage_watch.cpp src/suggest.cpp src/toml_camera.cpp src/toml_setup.cpp src/track.cpp src/validity.cpp src/version.cpp)
target_include_directories(xeyes PUBLIC include)
find_package(Threads REQUIRED)
target_link_libraries(xeyes PUBLIC Threads::Threads PRIVATE libzmq xeyes_zstd xeyes_blake3)
target_include_directories(xeyes SYSTEM PRIVATE ${tomlplusplus_SOURCE_DIR}/include ${nlohmann_json_SOURCE_DIR}/include
  ${cppzmq_SOURCE_DIR})
# No fused multiply-adds: the finder's numbers then differ as little as they can from machine to machine,
# and from numpy's.
target_compile_options(xeyes PRIVATE -Wall -Wextra -Wpedantic -Werror -ffp-contract=off)
# The one place the version is written for C++. tests/test_skeleton.py holds Python's to it.
target_compile_definitions(xeyes PRIVATE XEYES_VERSION="${PROJECT_VERSION}")
# Which build this is, for the files (`program` in live.json): the commit at every build, and how it was built.
add_custom_target(xeyes_commit COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_SOURCE_DIR} -DOUT=${CMAKE_BINARY_DIR}/commit.inc
                  -P ${CMAKE_SOURCE_DIR}/cmake/commit.cmake BYPRODUCTS ${CMAKE_BINARY_DIR}/commit.inc)
add_dependencies(xeyes xeyes_commit)
set(XEYES_SANITIZERS "")
if(XEYES_SANITIZE)
  set(XEYES_SANITIZERS "address,undefined")
elseif(XEYES_SANITIZE_THREADS)
  set(XEYES_SANITIZERS "thread")
endif()
set_source_files_properties(src/version.cpp PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_BINARY_DIR} COMPILE_DEFINITIONS
  "XEYES_BUILD_TYPE=\"${CMAKE_BUILD_TYPE}\";XEYES_COMPILER=\"${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}\";XEYES_SANITIZERS=\"${XEYES_SANITIZERS}\"")

add_executable(xeyes_find src/xeyes_find.cpp)
set_target_properties(xeyes_find PROPERTIES OUTPUT_NAME xeyes-find)
target_link_libraries(xeyes_find PRIVATE xeyes)
target_compile_options(xeyes_find PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(xeyes_track src/xeyes_track.cpp)
set_target_properties(xeyes_track PROPERTIES OUTPUT_NAME xeyes-track)
target_link_libraries(xeyes_track PRIVATE xeyes)
target_compile_options(xeyes_track PRIVATE -Wall -Wextra -Wpedantic -Werror)

# Starts xeyes-track and watches it. Links only what it uses, and nothing of the path.
add_executable(xeyes_run src/xeyes_run.cpp)
set_target_properties(xeyes_run PROPERTIES OUTPUT_NAME xeyes-run)
target_link_libraries(xeyes_run PRIVATE xeyes libzmq)
target_include_directories(xeyes_run SYSTEM PRIVATE ${nlohmann_json_SOURCE_DIR}/include ${cppzmq_SOURCE_DIR})
target_compile_options(xeyes_run PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(xeyes_copy src/xeyes_copy.cpp)
set_target_properties(xeyes_copy PROPERTIES OUTPUT_NAME xeyes-copy)
target_link_libraries(xeyes_copy PRIVATE xeyes)
target_compile_options(xeyes_copy PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(xeyes_retrack src/xeyes_retrack.cpp)
set_target_properties(xeyes_retrack PROPERTIES OUTPUT_NAME xeyes-retrack)
target_link_libraries(xeyes_retrack PRIVATE xeyes)
target_compile_options(xeyes_retrack PRIVATE -Wall -Wextra -Wpedantic -Werror)

# What tools/measure_*.py run: both ends of the cable, the rig's and ours.
add_executable(xeyes_measure src/xeyes_measure.cpp)
set_target_properties(xeyes_measure PROPERTIES OUTPUT_NAME xeyes-measure)
target_link_libraries(xeyes_measure PRIVATE xeyes libzmq)
target_include_directories(xeyes_measure SYSTEM PRIVATE ${cppzmq_SOURCE_DIR})
target_compile_options(xeyes_measure PRIVATE -Wall -Wextra -Wpedantic -Werror)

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

  add_executable(xeyes_tests
    tests/cpp/allocations.cpp tests/cpp/at_one_pulse_test.cpp tests/cpp/camera_test.cpp tests/cpp/change_test.cpp
    tests/cpp/clock_test.cpp tests/cpp/control_test.cpp tests/cpp/copy_test.cpp tests/cpp/finder_test.cpp tests/cpp/hardware_test.cpp tests/cpp/lamp_test.cpp tests/cpp/live_test.cpp
    tests/cpp/no_alloc_test.cpp tests/cpp/pair_test.cpp tests/cpp/preview_test.cpp tests/cpp/record_test.cpp tests/cpp/recordings_test.cpp tests/cpp/restarter_test.cpp tests/cpp/send_test.cpp
    tests/cpp/sessions_test.cpp tests/cpp/setup_test.cpp tests/cpp/suggest_test.cpp tests/cpp/track_test.cpp tests/cpp/track_time_test.cpp tests/cpp/trigger_match_test.cpp tests/cpp/version_test.cpp)
  target_compile_definitions(xeyes_tests PRIVATE XEYES_TESTS="${PROJECT_SOURCE_DIR}/tests")
  target_include_directories(xeyes_tests PRIVATE src)
  target_include_directories(xeyes_tests SYSTEM PRIVATE ${nlohmann_json_SOURCE_DIR}/include ${cppzmq_SOURCE_DIR})
  target_link_libraries(xeyes_tests PRIVATE xeyes libzmq GTest::gtest_main)
  target_compile_options(xeyes_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  gtest_discover_tests(xeyes_tests)

  # tests/test_live.py runs this: C++'s reading of each message, beside Python's.
  add_executable(xeyes_live_echo tests/cpp/live_echo.cpp)
  target_link_libraries(xeyes_live_echo PRIVATE xeyes)
  target_compile_options(xeyes_live_echo PRIVATE -Wall -Wextra -Wpedantic -Werror)

  # tests/test_rawvideo.py runs this: the images a file or pushed camera gives, as records again.
  add_executable(xeyes_raw_echo tests/cpp/raw_echo.cpp)
  target_link_libraries(xeyes_raw_echo PRIVATE xeyes)
  target_compile_options(xeyes_raw_echo PRIVATE -Wall -Wextra -Wpedantic -Werror)

  # tests/test_files.py runs this: a recorder driven from outside, and the maker of the golden session.
  add_executable(xeyes_record_tool tests/cpp/record_tool.cpp)
  target_link_libraries(xeyes_record_tool PRIVATE xeyes)
  target_compile_options(xeyes_record_tool PRIVATE -Wall -Wextra -Wpedantic -Werror)

  # tests/test_copy.py runs this: xeyes-copy as it is, with something going wrong at a call of the system that the test names.
  add_executable(xeyes_copy_tool src/xeyes_copy.cpp tests/cpp/copy_tool.cpp)
  target_link_libraries(xeyes_copy_tool PRIVATE xeyes ${CMAKE_DL_LIBS})
  target_compile_options(xeyes_copy_tool PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
