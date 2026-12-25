# The camera back ends of this build, from anywhere (docs/xcore.md, "Camera back ends from elsewhere"). Makes xcore::backends: the lookup, and the
# table of what is built in, written here so that each back end's function is named in it and the linker can drop none unseen.
set(WL_CAMERA_BACKENDS "" CACHE STRING "Camera back ends to build in: NAME=FOLDER;NAME=FOLDER. A relative folder is from the top CMakeLists.txt")

set(_wl_names "")
set(_wl_declared "")
set(_wl_rows "")
set(_wl_targets "")
set(_wl_folders "")
foreach(_wl_entry IN LISTS WL_CAMERA_BACKENDS)
  set(_wl_no "WL_CAMERA_BACKENDS: \"${_wl_entry}\"")
  if(NOT _wl_entry MATCHES "^([^=]+)=(.+)$")
    message(FATAL_ERROR "${_wl_no}: not NAME=FOLDER")
  endif()
  set(_wl_name "${CMAKE_MATCH_1}")
  set(_wl_folder "${CMAKE_MATCH_2}")
  if(NOT _wl_name MATCHES "^[a-z][a-z0-9_]*$")
    message(FATAL_ERROR "${_wl_no}: a name is a small letter, and then small letters, digits and _")
  endif()
  if(_wl_name MATCHES "^(sim|file|push|none)$")
    message(FATAL_ERROR "${_wl_no}: the name ${_wl_name} is taken")
  endif()
  if(_wl_name IN_LIST _wl_names)
    message(FATAL_ERROR "${_wl_no}: ${_wl_name} is there twice")
  endif()
  get_filename_component(_wl_folder "${_wl_folder}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
  if(NOT IS_DIRECTORY "${_wl_folder}")
    message(FATAL_ERROR "${_wl_no}: no such folder")
  endif()
  if(NOT EXISTS "${_wl_folder}/CMakeLists.txt")
    message(FATAL_ERROR "${_wl_no}: no CMakeLists.txt in that folder")
  endif()
  set(_wl_target "wl_camera_${_wl_name}")
  if(TARGET ${_wl_target})
    message(FATAL_ERROR "${_wl_no}: ${_wl_target} is there already, from somewhere else")
  endif()
  add_subdirectory("${_wl_folder}" "${CMAKE_CURRENT_BINARY_DIR}/wl_camera/${_wl_name}")
  set(_wl_type "")
  if(TARGET ${_wl_target})
    get_target_property(_wl_type ${_wl_target} TYPE)
  endif()
  if(NOT _wl_type STREQUAL "STATIC_LIBRARY")
    message(FATAL_ERROR "${_wl_no}: that folder makes no static library ${_wl_target}")
  endif()
  message(STATUS "Camera back end ${_wl_name}: ${_wl_folder}")
  list(APPEND _wl_names ${_wl_name})
  list(APPEND _wl_targets ${_wl_target})
  string(APPEND _wl_folders "list(APPEND NAMES ${_wl_name})\nset(FOLDER_${_wl_name} [==[${_wl_folder}]==])\n")
  string(APPEND _wl_declared "std::unique_ptr<xcore::Camera> ${_wl_target}(const xcore::BackEndAsked<xcore::kBackEndInterface>&);\n")
  string(APPEND _wl_rows "      {\"${_wl_name}\", WL_CAMERA_COMMIT_${_wl_name}, &${_wl_target}},\n")
endforeach()

set(_wl_commits "")
if(_wl_names)
  set(_wl_commits "#include \"wl_camera_commits.inc\"  // WL_CAMERA_COMMIT_NAME of each: xcore/cmake/back_end_commits.cmake, at every build\n")
  set(_wl_body "  static constexpr BackEnd kAll[] = {\n${_wl_rows}  };\n  return kAll;\n")
else()
  set(_wl_body "  return {};\n")
endif()
# Written only when it differs, so nothing is built again for it.
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/wl_camera_table.cpp @ONLY CONTENT
"// Written by xcore/cmake/backends.cmake when CMake configured.
#include \"xcore/backends.hpp\"
@_wl_commits@
@_wl_declared@
std::span<const xcore::BackEnd> xcore::back_ends() noexcept {
@_wl_body@}
")

# A target of its own: the back ends link xcore, and this links them.
add_library(xcore_backends STATIC ${CMAKE_CURRENT_LIST_DIR}/../src/backends.cpp ${CMAKE_CURRENT_BINARY_DIR}/wl_camera_table.cpp)
add_library(xcore::backends ALIAS xcore_backends)
target_link_libraries(xcore_backends PUBLIC xcore::xcore PRIVATE ${_wl_targets})
target_compile_options(xcore_backends PRIVATE -Wall -Wextra -Wpedantic -Werror)

# Which commit each is of, at every build, as cmake/commit.cmake finds wl-xgaze's own.
if(_wl_names)
  file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/wl_camera_folders.cmake @ONLY CONTENT "@_wl_folders@")
  add_custom_target(wl_camera_commits
                    COMMAND ${CMAKE_COMMAND} -DFOLDERS=${CMAKE_CURRENT_BINARY_DIR}/wl_camera_folders.cmake -DOUT=${CMAKE_CURRENT_BINARY_DIR}/wl_camera_commits.inc
                            -P ${CMAKE_CURRENT_LIST_DIR}/back_end_commits.cmake
                    BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/wl_camera_commits.inc VERBATIM)
  add_dependencies(xcore_backends wl_camera_commits)
  target_include_directories(xcore_backends PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
endif()
