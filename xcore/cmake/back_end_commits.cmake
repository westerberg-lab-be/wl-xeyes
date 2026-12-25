# Writes OUT with the commit of each camera back end that FOLDERS lists: at every build, and the file only when that differs, so nothing is
# built again for it. "-dirty": something in that checkout had changed, or was new, for a new file may be compiled in too. "not a checkout": git
# does not hold the folder, though it may lie in a checkout of something else.
include(${FOLDERS})

# Git by the folder it runs in alone: a hook that starts a build has these set, for another repository.
set(GIT ${CMAKE_COMMAND} -E env --unset=GIT_DIR --unset=GIT_WORK_TREE --unset=GIT_INDEX_FILE git)

set(text "")
foreach(name IN LISTS NAMES)
  set(folder "${FOLDER_${name}}")
  execute_process(COMMAND ${GIT} ls-files --error-unmatch CMakeLists.txt WORKING_DIRECTORY ${folder} RESULT_VARIABLE not_held OUTPUT_QUIET ERROR_QUIET)
  execute_process(COMMAND ${GIT} rev-parse HEAD WORKING_DIRECTORY ${folder} RESULT_VARIABLE no_commit OUTPUT_VARIABLE commit
                  OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  execute_process(COMMAND ${GIT} status --porcelain --untracked-files=normal WORKING_DIRECTORY ${folder} RESULT_VARIABLE no_status OUTPUT_VARIABLE changed
                  OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(NOT "${not_held}${no_commit}${no_status}" STREQUAL "000")
    set(commit "not a checkout")
  elseif(NOT changed STREQUAL "")
    string(APPEND commit "-dirty")
  endif()
  string(APPEND text "#define WL_CAMERA_COMMIT_${name} \"${commit}\"\n")
endforeach()
set(was "")
if(EXISTS ${OUT})
  file(READ ${OUT} was)
endif()
if(NOT was STREQUAL text)
  file(WRITE ${OUT} "${text}")
endif()
