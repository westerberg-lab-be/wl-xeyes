#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "xeyes/camera.hpp"
#include "xeyes/live.hpp"

/// Puts samples on the cable, by `docs/contracts/live-sample.md`.
namespace xeyes {

/// **One message a sample, each with the samples before it, and never a wait.** What could not be sent is
/// counted, never kept for later: the next messages repeat it. One thread sends; nothing allocates once built.
class Sender {
 public:
  struct Counts {
    std::uint64_t sent = 0;
    std::uint64_t refused = 0;  ///< samples the format forbids: never sent, nor repeated
    std::uint64_t full = 0;     ///< messages the socket had no room for
    std::uint64_t failed = 0;   ///< messages the system would not take, as when nobody listens
  };

  /// To `address`, "HOST:PORT", by UDP. `header` is everything a message says about the tracker: its run
  /// number, scales, rate and so on. `repeat` is how many samples go along again, 4 at most. Throws
  /// `std::invalid_argument` for an address it cannot use.
  Sender(const std::string& address, const live::Message& header, int repeat = 4);
  /// On a datagram socket already connected, which it now owns.
  Sender(int socket, const live::Message& header, int repeat = 4);

  /// Whether a message with this sample went out.
  bool send(const live::Sample& sample, std::int64_t sent_ns) noexcept;

  /// The pulse count has started over: a new run number, and nothing from before goes along.
  void new_run(std::uint32_t run) noexcept;

  /// Other settings from the next sample on. One message has one settings number, so nothing from before goes along.
  void new_settings(std::uint32_t number) noexcept;

  /// What every message starts with. For the thread that sends.
  const live::Message& header() const noexcept { return message_; }

  /// From any thread.
  Counts counts() const noexcept { return {sent_, refused_, full_, failed_}; }

 private:
  Descriptor socket_;
  live::Message message_;  // with the samples to send, newest first
  std::size_t keep_;
  std::array<std::byte, live::kMaxBytes> bytes_;
  std::atomic<std::uint64_t> sent_{0}, refused_{0}, full_{0}, failed_{0};
};

}  // namespace xeyes
