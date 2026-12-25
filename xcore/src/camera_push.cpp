#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <limits>
#include <utility>

#include "xcore/bytes.hpp"
#include "xcore/camera.hpp"

namespace xcore {
namespace {

bool prepare(int fd) noexcept {
  return fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 && fcntl(fd, F_SETFL, O_NONBLOCK) == 0;
}

bool nothing_yet() noexcept { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == ECONNABORTED; }

}  // namespace

PushCamera::PushCamera(std::string path, CameraFacts facts) : Camera(std::move(facts)), path_(std::move(path)) {}

void PushCamera::do_open() {
  const auto fail = [this](const std::string& why) { throw CameraError(path_ + ": " + why); };
  sockaddr_un at{};
  at.sun_family = AF_UNIX;
  if (path_.size() >= sizeof at.sun_path) {
    fail("too long for a socket's name, " + std::to_string(sizeof at.sun_path - 1) + " at most");
  }
  std::memcpy(at.sun_path, path_.data(), path_.size());
  const auto* address = reinterpret_cast<const sockaddr*>(&at);

  struct stat there{};
  if (lstat(path_.c_str(), &there) == 0) {
    if (!S_ISSOCK(there.st_mode)) fail("there, and not a socket");
    // A program that was killed leaves its socket's name behind. Only one that nobody answers is taken.
    const Descriptor probe(socket(AF_UNIX, SOCK_STREAM, 0));
    if (connect(probe.get(), address, sizeof at) == 0) fail("in use by another program");
    if (errno != ECONNREFUSED) fail(std::strerror(errno));
    if (unlink(path_.c_str()) != 0) fail(std::strerror(errno));
  }
  Descriptor listener(socket(AF_UNIX, SOCK_STREAM, 0));
  if (!listener || !prepare(listener.get())) fail(std::strerror(errno));
  if (bind(listener.get(), address, sizeof at) != 0) fail(std::strerror(errno));
  listener_.reset(listener.release());  // from here `do_stop` takes the name away again
  if (listen(listener_.get(), 1) != 0) {
    const int error = errno;
    do_stop();
    fail(std::strerror(error));
  }
  record_.resize(kImageHeaderBytes + image_bytes());
  head_ = kImageHeaderBytes;
  got_ = 0;
}

Next PushCamera::do_next(std::chrono::nanoseconds wait) noexcept {
  if (unanswered_ && !answer()) return Lost{"the sender takes no answers"};
  const std::int64_t until = Camera::until(real_clock().now(), wait);
  // Every turn takes bytes of this one image, or waits for some; past `until`, it waits no more.
  for (;;) {
    if (!sender_) {
      const int fd = accept(listener_.get(), nullptr, nullptr);
      if (fd >= 0) {
        sender_.reset(fd);
        if (!prepare(fd)) return Lost{"the socket failed"};
        continue;
      }
      if (!nothing_yet()) return Lost{"the socket failed"};
    } else {
      // Version 1's header first, which says how long the header is; then the rest of it and the pixels.
      const std::size_t whole = got_ < kImageHeaderLeast ? kImageHeaderLeast : got_ < head_ ? head_ : head_ + image_bytes();
      const ssize_t n = recv(sender_.get(), record_.data() + got_, whole - got_, 0);
      // A sender that left without reading its answers is reported as a reset, not as an end.
      if (n == 0 || (n < 0 && errno == ECONNRESET)) return Ended{got_ == 0 ? "the sender closed" : "cut short"};
      if (n > 0) {
        got_ += static_cast<std::size_t>(n);
        if (got_ == kImageHeaderLeast) {
          head_ = image_header_bytes(std::as_bytes(std::span(record_)));
          if (head_ == 0) return Ended{refuses(std::nullopt)};
        }
        if (got_ == head_) {
          const auto header = unpack_image_header(std::as_bytes(std::span(record_)).first(head_));
          if (const std::string_view why = refuses(header); !why.empty()) return Ended{why};
          header_ = *header;
        }
        if (got_ < kImageHeaderLeast || got_ < head_ + image_bytes()) continue;
        got_ = 0;
        unanswered_ = true;
        if (header_.arrived_ns == 0) header_.arrived_ns = real_clock().now();
        return Image{std::span<const std::uint8_t>(record_).subspan(head_, image_bytes()), header_};
      }
      if (!nothing_yet()) return Lost{"the socket failed"};
    }
    const std::int64_t left = until - real_clock().now();
    if (left <= 0) return Waited{};
    const std::int64_t ms = std::min<std::int64_t>(left / 1'000'000 + 1, std::numeric_limits<int>::max());
    pollfd ready{sender_ ? sender_.get() : listener_.get(), POLLIN, 0};
    poll(&ready, 1, static_cast<int>(ms));
  }
}

/// False if the answer is stuck: the sender has read none for a long time. One that is gone is not a
/// fault here, for what it sent may still be there to read.
bool PushCamera::answer() noexcept {
  unanswered_ = false;
  std::array<std::byte, 8> bytes;
  ByteWriter(bytes.data()).put(header_.frame);
  // To a sender that is gone, an error and not the signal that would end the program.
  const ssize_t sent = send(sender_.get(), bytes.data(), bytes.size(), MSG_NOSIGNAL);
  return sent == static_cast<ssize_t>(bytes.size()) || (sent < 0 && (errno == EPIPE || errno == ECONNRESET));
}

void PushCamera::do_stop() noexcept {
  if (unanswered_) answer();
  sender_.reset();
  if (listener_) unlink(path_.c_str());
  listener_.reset();
}

}  // namespace xcore
