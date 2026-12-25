#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <limits>
#include <utility>

#include "xcore/camera.hpp"

namespace xcore {
namespace {

/// As many of `size` bytes as the file still has; -1 if it cannot be read.
ssize_t read_all(int file, void* to, std::size_t size) noexcept {
  std::size_t got = 0;
  while (got < size) {
    const ssize_t n = ::read(file, static_cast<char*>(to) + got, size - got);
    if (n == 0) break;
    if (n > 0) got += static_cast<std::size_t>(n);
    if (n < 0 && errno != EINTR) return -1;
  }
  return static_cast<ssize_t>(got);
}

}  // namespace

FileCamera::FileCamera(std::string path, bool paced, CameraFacts facts, Clock& clock)
    : Camera(std::move(facts)), path_(std::move(path)), paced_(paced), clock_(clock) {}

void FileCamera::do_open() {
  Descriptor file(::open(path_.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
  if (!file) throw CameraError(path_ + ": " + std::strerror(errno));
  struct stat about{};
  if (fstat(file.get(), &about) != 0 || !S_ISREG(about.st_mode)) throw CameraError(path_ + ": not a file");

  // The first record, looked at now, so the wrong file or the wrong camera's facts stop the start.
  std::array<std::byte, kImageHeaderBytes> bytes;
  const ssize_t got = pread(file.get(), bytes.data(), bytes.size(), 0);
  if (got >= static_cast<ssize_t>(kImageHeaderLeast) && got >= static_cast<ssize_t>(image_header_bytes(bytes))) {
    const auto header = unpack_image_header(std::span(bytes).first(static_cast<std::size_t>(got)));
    if (const std::string_view why = refuses(header); !why.empty()) {
      std::string error = path_ + ": " + std::string(why);
      if (header) {
        error += ": " + std::to_string(header->width) + " x " + std::to_string(header->height) + ", not " +
                 std::to_string(facts_.width) + " x " + std::to_string(facts_.height);
      }
      throw CameraError(error);
    }
  }
  pixels_.resize(image_bytes());
  file_.reset(file.release());
}

void FileCamera::do_arm() {
  waiting_.reset();
  last_camera_ns_.reset();
  last_arrived_ns_ = 0;
  due_ = clock_.now();
}

Next FileCamera::do_next(std::chrono::nanoseconds wait) noexcept {
  if (!waiting_) {
    // Version 1's header first, which says whether more of it follows.
    std::array<std::byte, kImageHeaderBytes> bytes;
    ssize_t got = read_all(file_.get(), bytes.data(), kImageHeaderLeast);
    if (got < 0) return Lost{"the file cannot be read"};
    if (got == 0) return Ended{"end of file"};
    if (got < static_cast<ssize_t>(kImageHeaderLeast)) return Ended{"cut short"};
    const std::size_t size = image_header_bytes(bytes);
    if (size > kImageHeaderLeast) {
      const ssize_t more = read_all(file_.get(), bytes.data() + kImageHeaderLeast, size - kImageHeaderLeast);
      if (more < 0) return Lost{"the file cannot be read"};
      if (more < static_cast<ssize_t>(size - kImageHeaderLeast)) return Ended{"cut short"};
      got += more;
    }
    const auto header = unpack_image_header(std::span(bytes).first(static_cast<std::size_t>(got)));
    if (const std::string_view why = refuses(header); !why.empty()) return Ended{why};
    waiting_ = header;
    // Its turn: by the times the file says its images arrived, where it says them; else by its camera's times. A camera's clock that
    // was set moves its times, and not when its images came. A step to or from a time the camera did not give says nothing of when.
    const bool by_arrival = last_arrived_ns_ != 0 && header->arrived_ns != 0;
    const bool by_camera = last_camera_ns_ && knows_time(*last_camera_ns_) && knows_time(header->camera_ns);
    if (by_arrival ? header->arrived_ns > last_arrived_ns_ : by_camera && header->camera_ns > *last_camera_ns_) {
      // As unsigned, so that no two times can overflow it; past what `due_` can hold, it waits for good.
      const auto step = by_arrival ? static_cast<std::uint64_t>(header->arrived_ns) - static_cast<std::uint64_t>(last_arrived_ns_)
                                   : static_cast<std::uint64_t>(header->camera_ns) - static_cast<std::uint64_t>(*last_camera_ns_);
      constexpr auto kEnd = std::numeric_limits<std::int64_t>::max();
      due_ = step > static_cast<std::uint64_t>(kEnd - due_) ? kEnd : due_ + static_cast<std::int64_t>(step);
    }
    last_camera_ns_ = header->camera_ns;
    last_arrived_ns_ = header->arrived_ns;
  }
  if (paced_) {
    const std::int64_t until = Camera::until(clock_.now(), wait);
    clock_.wait_until(std::min(due_, until));
    if (due_ > until) return Waited{};
    waiting_->arrived_ns = due_;
  }
  const ssize_t got = read_all(file_.get(), pixels_.data(), pixels_.size());
  if (got < 0) return Lost{"the file cannot be read"};
  if (got < static_cast<ssize_t>(pixels_.size())) return Ended{"cut short"};
  const Image image{pixels_, *waiting_};
  waiting_.reset();
  return image;
}

}  // namespace xcore
