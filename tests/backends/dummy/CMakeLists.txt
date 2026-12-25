# A camera back end from outside, as xcore's WL_CAMERA_BACKENDS takes one (docs/xcore.md). For tests/test_backends.py; never built by default.
add_library(wl_camera_dummy STATIC dummy.cpp)
target_link_libraries(wl_camera_dummy PRIVATE xcore::xcore xcore::toml)
target_compile_options(wl_camera_dummy PRIVATE -Wall -Wextra -Wpedantic -Werror)
