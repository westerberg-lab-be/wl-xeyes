# A back end that throws what it must not, where it is told to. For tests/test_backends.py; never built by default.
add_library(wl_camera_breaks STATIC breaks.cpp)
target_link_libraries(wl_camera_breaks PRIVATE xcore::xcore)
target_compile_options(wl_camera_breaks PRIVATE -Wall -Wextra -Wpedantic -Werror)
