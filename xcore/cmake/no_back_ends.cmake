# The check that whatever makes a release must call: it fails if the program has a camera back end from elsewhere built in, or cannot say.
#
#     cmake -DPROGRAM=build/xgaze-track -P xcore/cmake/no_back_ends.cmake
#
# It asks the program itself (--back-ends), not the build's settings, which may have changed since it was built.
if(NOT PROGRAM)
  message(FATAL_ERROR "say which program: -DPROGRAM=PATH")
endif()
get_filename_component(PROGRAM "${PROGRAM}" ABSOLUTE)
execute_process(COMMAND "${PROGRAM}" --back-ends RESULT_VARIABLE ended OUTPUT_VARIABLE there ERROR_QUIET)
# One line, "none", and nothing else will do: silence is no answer.
if(NOT ended STREQUAL "0" OR there STREQUAL "")
  message(FATAL_ERROR "${PROGRAM} does not say which camera back ends it has (it ended with ${ended}): NOT to be released")
endif()
if(NOT there STREQUAL "none\n")
  message(FATAL_ERROR "${PROGRAM} has camera back ends from elsewhere built in: NOT to be released\n${there}")
endif()
message(STATUS "${PROGRAM}: no camera back end from elsewhere")
