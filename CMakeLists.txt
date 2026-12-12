# wl-xeyes' C++ runtime. FIND_PACKAGE_ARGS below needs CMake 3.24; Ubuntu 24.04 ships 3.28.
cmake_minimum_required(VERSION 3.24)
project(wl_xeyes VERSION 0.0.1 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(XEYES_SANITIZE "Build with the address and undefined-behavior sanitizers" OFF)
if(XEYES_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all)
  add_link_options(-fsanitize=address,undefined)
endif()

add_library(xeyes src/finder.cpp src/live.cpp src/validity.cpp src/version.cpp)
target_include_directories(xeyes PUBLIC include)
# No fused multiply-adds: the finder's numbers then differ as little as they can from machine to machine,
# and from numpy's.
target_compile_options(xeyes PRIVATE -Wall -Wextra -Wpedantic -Werror -ffp-contract=off)
# The one place the version is written for C++. tests/test_skeleton.py holds Python's to it.
target_compile_definitions(xeyes PRIVATE XEYES_VERSION="${PROJECT_VERSION}")

add_executable(xeyes_find src/xeyes_find.cpp)
set_target_properties(xeyes_find PROPERTIES OUTPUT_NAME xeyes-find)
target_link_libraries(xeyes_find PRIVATE xeyes)
target_compile_options(xeyes_find PRIVATE -Wall -Wextra -Wpedantic -Werror)

include(CTest)
if(BUILD_TESTING)
  include(FetchContent)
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

  add_executable(xeyes_tests tests/cpp/allocations.cpp tests/cpp/finder_test.cpp tests/cpp/live_test.cpp
                 tests/cpp/version_test.cpp)
  target_link_libraries(xeyes_tests PRIVATE xeyes GTest::gtest_main)
  target_compile_options(xeyes_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  gtest_discover_tests(xeyes_tests)

  # tests/test_live.py runs this: C++'s reading of each message, beside Python's.
  add_executable(xeyes_live_echo tests/cpp/live_echo.cpp)
  target_link_libraries(xeyes_live_echo PRIVATE xeyes)
  target_compile_options(xeyes_live_echo PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
