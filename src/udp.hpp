#pragma once

#include <netdb.h>
#include <sys/socket.h>

#include <memory>
#include <stdexcept>
#include <string>

#include "xeyes/camera.hpp"

namespace xeyes {

/// A UDP socket that sends to `address`, "HOST:PORT", and hears nobody else. Throws `std::invalid_argument`.
inline int connected_udp(const std::string& address) {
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

}  // namespace xeyes
