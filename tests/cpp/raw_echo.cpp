// A test tool: tests/test_rawvideo.py runs it to see what C++ makes of a file, or of what it pushes.
//     xeyes_raw_echo file|push WIDTH HEIGHT PATH [PIXEL_FORMAT BITS]
// Writes each image to stdout as a record again, of version 2, and why it stopped to stderr. The camera is of 8 bits unless the
// last two say otherwise.
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <string_view>

#include "xeyes/camera.hpp"

int main(int argc, char** argv) try {
  if (argc != 5 && argc != 7) return 2;
  // Only the size and the pixels matter here. The rest are 1, which is no camera's.
  xeyes::CameraFacts facts{"test", std::atoi(argv[2]), std::atoi(argv[3]), 1, 1, 1, 1, 8, 1, 1, 1, 1, 1, 1};
  if (argc == 7) {
    const auto format = xeyes::pixel_format_named(argv[5]);
    if (!format) return 2;
    facts.pixel_format = *format, facts.bits = std::atoi(argv[6]);
  }
  std::unique_ptr<xeyes::Camera> camera;
  if (std::string_view(argv[1]) == "file") camera = std::make_unique<xeyes::FileCamera>(argv[4], false, facts);
  if (std::string_view(argv[1]) == "push") camera = std::make_unique<xeyes::PushCamera>(argv[4], facts);
  if (!camera) return 2;
  camera->open();
  camera->arm();
  for (int waits = 0; waits < 100;) {  // 10 s with nothing: the test beside us is gone
    const xeyes::Next next = camera->next(std::chrono::milliseconds(100));
    if (const auto* image = std::get_if<xeyes::Image>(&next)) {
      std::array<std::byte, xeyes::kImageHeaderBytes> header;
      if (xeyes::pack(image->header, header) == 0) return 3;
      std::fwrite(header.data(), 1, header.size(), stdout);
      std::fwrite(image->pixels.data(), 1, image->pixels.size(), stdout);
      waits = 0;
    } else if (const auto* ended = std::get_if<xeyes::Ended>(&next)) {
      std::fprintf(stderr, "%.*s\n", static_cast<int>(ended->why.size()), ended->why.data());
      return 0;
    } else {
      ++waits;
    }
  }
  return 4;
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
