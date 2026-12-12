#include "xeyes/send.hpp"

#include <fcntl.h>
#include <netdb.h>
#include <sys/socket.h>

#include <algorithm>
#include <cerrno>
#include <memory>
#include <stdexcept>

namespace xeyes {
namespace {

/// A UDP socket that sends to `address` and nowhere else.
int connected(const std::string& address) {
  const auto fail = [&](const std::string& why) { throw std::invalid_argument(address + ": " + why); };
  const std::size_t colon = address.rfind(':');
  if (colon == std::string::npos || colon == 0 || colon + 1 == address.size()) fail("not HOST:PORT");
  addrinfo wanted{};
  wanted.ai_family = AF_INET;
  wanted.ai_socktype = SOCK_DGRAM;
  addrinfo* found = nullptr;
  const int error = getaddrinfo(address.substr(0, colon).c_str(), address.substr(colon + 1).c_str(), &wanted, &found);
  if (error != 0) fail(gai_strerror(error));
  const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> owner(found, freeaddrinfo);
  Descriptor out(socket(found->ai_family, found->ai_socktype, found->ai_protocol));
  if (!out || connect(out.get(), found->ai_addr, found->ai_addrlen) != 0) fail("cannot be reached");
  return out.release();
}

}  // namespace

Sender::Sender(const std::string& address, const live::Message& header, int repeat)
    : Sender(connected(address), header, repeat) {}

Sender::Sender(int socket, const live::Message& header, int repeat)
    : socket_(socket), message_(header), keep_(static_cast<std::size_t>(repeat) + 1) {
  if (repeat < 0 || keep_ > live::kMaxSamples) throw std::invalid_argument("0 to 4 samples can be repeated");
  if (fcntl(socket_.get(), F_SETFD, FD_CLOEXEC) != 0) throw std::invalid_argument("not a socket");
  message_.count = 0;
}

bool Sender::send(const live::Sample& sample, std::int64_t sent_ns) noexcept {
  const std::array<live::Sample, live::kMaxSamples> before = message_.samples;
  const std::uint8_t count = message_.count;
  std::copy_n(before.begin(), keep_ - 1, message_.samples.begin() + 1);
  message_.samples[0] = sample;
  message_.count = static_cast<std::uint8_t>(std::min<std::size_t>(count + 1U, keep_));
  message_.sent_ns = sent_ns;
  const std::size_t size = live::pack(message_, bytes_);
  if (size == 0) {  // forgotten, or it would stop every message that repeats it
    message_.samples = before;
    message_.count = count;
    ++refused_;
    return false;
  }
  ssize_t sent = ::send(socket_.get(), bytes_.data(), size, MSG_DONTWAIT | MSG_NOSIGNAL);
  // "Refused" is about the message before this one, which found nobody listening; this one was not tried.
  if (sent < 0 && errno == ECONNREFUSED) sent = ::send(socket_.get(), bytes_.data(), size, MSG_DONTWAIT | MSG_NOSIGNAL);
  if (sent == static_cast<ssize_t>(size)) {
    ++sent_;
    return true;
  }
  ++(sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOBUFS) ? full_ : failed_);
  return false;
}

void Sender::new_run(std::uint32_t run) noexcept {
  message_.run = run;
  message_.count = 0;
}

}  // namespace xeyes
