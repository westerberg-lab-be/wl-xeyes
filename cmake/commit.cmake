# Writes OUT with the commit this build is made from, and whether files git knows had changed: at every build, and the file
# only when that differs, so nothing is built again for it. Outside a git checkout both are empty: not known.
execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY ${SOURCE} OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE
                RESULT_VARIABLE failed ERROR_QUIET)
set(dirty "")
if(failed)
  set(commit "")
else()
  execute_process(COMMAND git status --porcelain --untracked-files=no WORKING_DIRECTORY ${SOURCE} OUTPUT_VARIABLE changed
                  OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(changed STREQUAL "")
    set(dirty "no")
  else()
    set(dirty "yes")
  endif()
endif()
set(text "#define XEYES_COMMIT \"${commit}\"\n#define XEYES_DIRTY \"${dirty}\"\n")
if(EXISTS ${OUT})
  file(READ ${OUT} was)
endif()
if(NOT was STREQUAL text)
  file(WRITE ${OUT} "${text}")
endif()
