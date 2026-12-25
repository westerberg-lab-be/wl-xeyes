#pragma once

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <zmq.hpp>

#include "xcore/control_shape.hpp"

/// Where a console connects, the same for `xgaze-track` and for `xgaze-run` in front of it.
namespace xcore {

class ConsoleSocket {
 public:
  /// Listens at "tcp://HOST:PORT". Throws `std::invalid_argument`.
  ConsoleSocket(zmq::context_t& context, const std::string& address) : socket_(context, zmq::socket_type::router) {
    try {
      socket_.set(zmq::sockopt::maxmsgsize, std::int64_t{1} << 20);  // what is longer than a request may be is told so; this ends the connection
      socket_.set(zmq::sockopt::rcvhwm, 100);
      socket_.set(zmq::sockopt::sndhwm, 2000);
      socket_.set(zmq::sockopt::linger, 0);
      socket_.set(zmq::sockopt::sndtimeo, 0);
      socket_.bind(address);
      bound_ = socket_.get(zmq::sockopt::last_endpoint);
    } catch (const zmq::error_t& e) {
      throw std::invalid_argument(address + ": " + e.what());
    }
  }

  const std::string& address() const noexcept { return bound_; }
  zmq::socket_t& socket() noexcept { return socket_; }

  /// Who asks, in as many parts as their kind of socket puts there.
  using Who = std::vector<zmq::message_t>;
  /// One request and who asks, if one is there. `bytes` is empty, which is refused like any other, if it had too many parts.
  struct Request {
    Who who;
    std::vector<std::uint8_t> bytes;
  };
  bool take(Request& to) {
    Who parts(1);
    bool too_many = false;
    while (true) {
      if (!socket_.recv(parts.back(), zmq::recv_flags::dontwait)) return false;
      if (!parts.back().more()) break;
      if (parts.size() < kMostParts) parts.emplace_back();
      else too_many = true;
    }
    if (parts.size() < 2) return false;
    const auto* const data = parts.back().data<std::uint8_t>();
    to.bytes.assign(data, data + (too_many ? 0 : parts.back().size()));
    parts.pop_back();
    to.who = std::move(parts);
    return true;
  }
  /// To one who has gone: nowhere.
  void answer(Who& who, std::span<const std::uint8_t> bytes) {
    for (zmq::message_t& part : who) socket_.send(part, zmq::send_flags::sndmore | zmq::send_flags::dontwait);
    socket_.send(zmq::buffer(bytes.data(), bytes.size()), zmq::send_flags::dontwait);
  }

 private:
  static constexpr std::size_t kMostParts = 8;  // of one message: who asks, and the request
  zmq::socket_t socket_;
  std::string bound_;
};

}  // namespace xcore
