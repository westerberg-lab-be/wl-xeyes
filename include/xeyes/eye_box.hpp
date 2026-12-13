#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>

/// **The eye box** (the design, §3.3): it makes the pulse that starts both cameras, counts it, and counts both cameras' exposures
/// against it. What it says goes into the files, for nobody else sees it: a missed trigger told from an image lost on the way, and
/// how far apart the two cameras' exposures began. None is built yet (XY-003): the simulation's stands in.
namespace xeyes {

inline constexpr std::uint32_t kBoxPulseUnknown = std::numeric_limits<std::uint32_t>::max();
inline constexpr std::int16_t kApartUnknown = std::numeric_limits<std::int16_t>::min();

/// What the box says of one pulse.
struct BoxPulse {
  std::uint32_t pulse = kBoxPulseUnknown;  ///< its own count, from when it was started; it wraps before 4294967295, which is "not known"
  /// The right camera's exposure began so long after the left's, in 0.1 µs; `kApartUnknown` not known. Beyond ±3.2767 ms it stops there.
  std::int16_t apart_100ns = kApartUnknown;
};

/// Its counts since it was started.
struct BoxCounts {
  std::uint64_t pulses = 0;
  std::array<std::uint64_t, 2> exposures{};  ///< left, right: exposures it saw begin
  std::uint64_t mismatches = 0;              ///< pulses on which one camera's exposure did not begin, or began twice
};

/// What it is, as it says.
struct BoxReport {
  std::string read{};  ///< how it was read, or why nothing is known
  std::optional<std::string> maker{}, model{}, serial{}, firmware{};
};

class EyeBox {
 public:
  virtual ~EyeBox() = default;
  virtual BoxReport report() const = 0;
  /// What it says of that pulse. From the recorder's own thread, once a row, in the rows' order. Never waits.
  virtual BoxPulse at(std::uint64_t pulse) noexcept = 0;
  /// Its counts now. From the recorder's own thread, once a second. Nothing: it has none to tell.
  virtual std::optional<BoxCounts> counts() noexcept = 0;
};

/// None is built (XY-003): every row says "not known", and no count is written.
class NoEyeBox final : public EyeBox {
 public:
  BoxReport report() const override { return {.read = "none is built yet (XY-003)"}; }
  BoxPulse at(std::uint64_t) noexcept override { return {}; }
  std::optional<BoxCounts> counts() noexcept override { return std::nullopt; }
};

/// The simulation's: **it made every pulse that has a row**, and both cameras began an exposure on each, the right one `apart_ns`
/// after the left. So an image that has no row's place in the video was lost on the way, never untriggered. Its count is the
/// cameras' pulse count, as the simulated cameras take theirs from it.
class SimEyeBox final : public EyeBox {
 public:
  explicit SimEyeBox(std::int64_t apart_ns = 0) noexcept;
  BoxReport report() const override;
  BoxPulse at(std::uint64_t pulse) noexcept override;
  std::optional<BoxCounts> counts() noexcept override { return counts_; }

 private:
  std::int16_t apart_;
  BoxCounts counts_;
};

}  // namespace xeyes
