#pragma once

#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <array>
#include <cstddef>
#include <optional>
#include <span>

#include "xgaze/live.hpp"

namespace xgaze {

/// The reading end of a datagram socket: each message as it came, or nothing.
class ReadingEnd {
 public:
  explicit ReadingEnd(int fd = -1) : fd_(fd) {}
  ~ReadingEnd() { close(); }
  ReadingEnd(const ReadingEnd&) = delete;
  ReadingEnd& operator=(const ReadingEnd&) = delete;
  void close() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
  }
  /// The oldest message there; nothing if none is, after `wait_s` seconds.
  std::optional<live::Message> take(int wait_s = 0) {
    const timeval wait{wait_s, 0};
    setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    std::array<std::byte, 2 * live::kMaxBytes> bytes;
    const ssize_t got = recv(fd_, bytes.data(), bytes.size(), wait_s == 0 ? MSG_DONTWAIT : 0);
    if (got < 0) return std::nullopt;
    const auto message = live::unpack(std::span(bytes).first(static_cast<std::size_t>(got)));
    EXPECT_TRUE(message) << "a message the format refuses";
    return message;
  }

 protected:
  int fd_;
};

/// Two ends, one to give a `Sender` and one to read what it sent. **It holds few messages** (7 of a tracker's on a Mac), and a `Sender` never
/// waits: it drops what finds no room. So a test reads as it gives, or it loses samples whenever it is slower than the tracker.
class SocketPair : public ReadingEnd {
 public:
  SocketPair() {
    std::array<int, 2> ends{-1, -1};
    EXPECT_EQ(socketpair(AF_UNIX, SOCK_DGRAM, 0, ends.data()), 0);
    other_ = ends[0];
    fd_ = ends[1];
  }
  int give() { return other_; }

 private:
  int other_;
};

/// A UDP socket on this machine, at a port of the system's choice.
class UdpEnd : public ReadingEnd {
 public:
  UdpEnd() : ReadingEnd(socket(AF_INET, SOCK_DGRAM, 0)) {
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    EXPECT_EQ(bind(fd_, reinterpret_cast<const sockaddr*>(&at), sizeof at), 0);
  }
  int port() const {
    sockaddr_in at{};
    socklen_t size = sizeof at;
    getsockname(fd_, reinterpret_cast<sockaddr*>(&at), &size);
    return ntohs(at.sin_port);
  }
  int fd() const { return fd_; }
  std::optional<live::Message> take() { return ReadingEnd::take(10); }
};

}  // namespace xgaze
