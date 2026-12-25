# The camera back ends of this build, from anywhere (docs/xcore.md, "Camera back ends from elsewhere"). Makes xcore::backends: the lookup, and the
# table of what is built in, written here so that each back end's function is named in it and the linker can drop none unseen.
set(WL_CAMERA_BACKENDS "" CACHE STRING "Camera back ends to build in: NAME=FOLDER;NAME=FOLDER. A relative folder is from the top CMakeLists.txt")

# The commit of a back end's folder, now, while CMake configures.
function(_wl_camera_version folder out)
  # A folder that git does not hold may still lie in a checkout, of something else.
  execute_process(COMMAND git ls-files --error-unmatch CMakeLists.txt WORKING_DIRECTORY ${folder} RESULT_VARIABLE not_held OUTPUT_QUIET ERROR_QUIET)
  execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY ${folder} RESULT_VARIABLE no_commit OUTPUT_VARIABLE commit
                  OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  # New files too: one may be compiled in.
  execute_process(COMMAND git status --porcelain WORKING_DIRECTORY ${folder} RESULT_VARIABLE no_status OUTPUT_VARIABLE changed
                  OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(NOT "${not_held}${no_commit}${no_status}" STREQUAL "000")
    set(commit "not a checkout")
  elseif(NOT changed STREQUAL "")
    string(APPEND commit "-dirty")
  endif()
  set(${out} "${commit}" PARENT_SCOPE)
endfunction()

set(_wl_names "")
set(_wl_declared "")
set(_wl_rows "")
set(_wl_targets "")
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
  if(_wl_name MATCHES "^(sim|file|push)$")
    message(FATAL_ERROR "${_wl_no}: ${_wl_name} is a camera of xcore's own")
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
  if(NOT _wl_type MATCHES "^(STATIC|SHARED)_LIBRARY$")
    message(FATAL_ERROR "${_wl_no}: that folder makes no library ${_wl_target}")
  endif()
  _wl_camera_version("${_wl_folder}" _wl_version)
  message(STATUS "Camera back end ${_wl_name}: ${_wl_version}")
  list(APPEND _wl_names ${_wl_name})
  list(APPEND _wl_targets ${_wl_target})
  string(APPEND _wl_declared "std::unique_ptr<xcore::Camera> ${_wl_target}(const xcore::BackEndAsked<xcore::kBackEndInterface>&);\n")
  string(APPEND _wl_rows "      {\"${_wl_name}\", \"${_wl_version}\", &${_wl_target}},\n")
endforeach()

if(_wl_names)
  set(_wl_body "  static constexpr BackEnd kAll[] = {\n${_wl_rows}  };\n  return kAll;\n")
else()
  set(_wl_body "  return {};\n")
endif()
# Written only when it differs, so nothing is built again for it.
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/wl_camera_table.cpp @ONLY CONTENT
"// Written by xcore/cmake/backends.cmake when CMake configured.
#include \"xcore/backends.hpp\"

@_wl_declared@
std::span<const xcore::BackEnd> xcore::back_ends() noexcept {
@_wl_body@}
")

# A target of its own: the back ends link xcore, and this links them.
add_library(xcore_backends STATIC ${CMAKE_CURRENT_LIST_DIR}/../src/backends.cpp ${CMAKE_CURRENT_BINARY_DIR}/wl_camera_table.cpp)
add_library(xcore::backends ALIAS xcore_backends)
target_link_libraries(xcore_backends PUBLIC xcore::xcore PRIVATE ${_wl_targets})
target_compile_options(xcore_backends PRIVATE -Wall -Wextra -Wpedantic -Werror)
