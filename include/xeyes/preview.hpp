#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "xeyes/camera.hpp"
#include "xeyes/finder.hpp"
#include "xeyes/live.hpp"

namespace xeyes {

/// One image out of many, and what was found in that very image.
struct Taken {
  std::vector<std::uint8_t> pixels;  ///< width x height
  ImageHeader header;
  Found found;
  live::EyeSample said;
};

/// **A few pictures a second of each eye, for a person to look at.** By `docs/contracts/control.md`: a ZeroMQ publisher of
/// msgpack, each picture shrunk, with what was found as numbers. A finding thread copies an image out when one is due and
/// goes on; a thread of this class's own does the rest. **A reader that has stopped costs only the reader:** what does not
/// fit on the way to it is dropped, and the pictures' numbers show the gap.
class Preview {
 public:
  struct Options {
    /// "tcp://HOST:PORT", with port 0 for any that is free. This machine alone unless told otherwise.
    std::string address = "tcp://127.0.0.1:0";
    double per_second = 5;  ///< of each eye
    int shrink = 4;         ///< a small picture's pixel is the mean of so many by so many
    std::function<void()> at_thread_start = nullptr;
    Clock* clock = nullptr;  ///< the images' own, to say how old one is; none: `real_clock()`
  };
  /// Both cameras' images are of one size, and of no other from then on. Throws `std::invalid_argument` for an address it
  /// cannot have.
  Preview(const CameraFacts& camera, Options options);
  ~Preview();
  Preview(const Preview&) = delete;
  Preview& operator=(const Preview&) = delete;

  /// What a finding thread has just found (`Tracker::Options::look`), each eye's on one thread. Copies the image if a
  /// picture is due. Never waits or allocates.
  void seen(const ImageHeader& header, std::span<const std::uint8_t> pixels, const Found& found,
            const live::EyeSample& said) noexcept;

  // From one thread.
  /// Gives `each`, on this class's thread, `per_second` images of each eye; until `collect_no_more`, which waits until no
  /// call of it is under way. The pictures go on as before.
  void collect(double per_second, std::function<void(const Taken&)> each);
  void collect_no_more() noexcept;

  /// Where it publishes, with the port it has.
  std::string address() const;
  /// The topics, as a reader subscribes to them: small pictures of one eye, and full ones.
  static constexpr std::string_view kTopics[] = {"left/small", "right/small", "left/full", "right/full"};

  /// Images copied out that this class's own thread came too late for. From any thread.
  std::uint64_t passed_over() const noexcept;

 private:
  struct Work;
  std::unique_ptr<Work> work_;
};

}  // namespace xeyes
