// A test tool: tests/test_rawvideo.py runs it to see what C++ makes of a file, or of what it pushes.
//     xeyes_raw_echo file|push WIDTH HEIGHT PATH
// Writes each image to stdout as a record again, and why it stopped to stderr.
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <string_view>

#include "xeyes/camera.hpp"

int main(int argc, char** argv) try {
  if (argc != 5) return 2;
  // Only the size matters here. The rest are 1, which is no camera's.
  const xeyes::CameraFacts facts{"test", std::atoi(argv[2]), std::atoi(argv[3]), 1, 1, 1, 1, 8, 1, 1, 1, 1, 1, 1};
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
