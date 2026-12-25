#pragma once

#include <cstdint>
#include <optional>
#include <string>

/// How long the drives still last, and what is given up as they fill (the design, §7): first what full video has over
/// condensed, then video, then patches. **Measurements never.**
namespace xcore {

/// How much video is kept. From full to condensed at any time; never back, for what was let go is gone.
enum class Keep : std::uint8_t { full, condensed };

/// At which point each step is taken. All are settings (`space_...` in the settings file, `include/xgaze/setup.hpp`).
struct SpaceLimits {
  double warn_hours = 1;         ///< less than this left: said, and written down
  double condense_minutes = 10;  ///< less full video than this left: condensed from then on
  double patches_hours = 4;      ///< video stops when only so many hours of patches and measurements fit,
  double rows_hours = 8;         ///< and so many of measurements alone after that; patches stop when only those do
  double condensed_part = 0.21;  ///< of full video, kept by condensed near losses, at the start and at the end. ASSUMED: 10 blinks a minute, 1.25 s kept for each (the design, §3.6). `Space::Needs::condensed_more` is on top
  double look_s = 1;             ///< how often the drives are looked at

  bool operator==(const SpaceLimits&) const = default;
};

/// What may still be written to the drive a folder is on, in bytes; nothing if the folder is not there. **A Mac's drive with nothing
/// left says less than nothing, which reads as more than any drive holds**: that is none.
std::optional<std::uint64_t> room_in(const std::string& folder);

enum class SpaceState : std::uint8_t { enough, low, condensed, no_video, no_patches };

/// The drives at one moment.
struct Space {
  /// What a session writes, in bytes a second, and what condensed video has on the drive only for now, in bytes.
  struct Needs {
    double video = 0, patches = 0, rows = 0;
    double for_now = 0;
    bool one_drive = true;  ///< whether measurements go where video and patches go
    /// Of full video, what condensed keeps whatever the eye does: one image so often, and a stretch each minute (`Setup::Condensed`).
    /// It comes on top of `SpaceLimits::condensed_part`, and all of it is never more than full video.
    double condensed_more = 0;
  };
  Needs needs;
  SpaceLimits limits;
  double storage_bytes = 0;     ///< free where video and patches go
  double session_bytes = 0;     ///< free where measurements go
  double for_now_there = 0;     ///< of `needs.for_now`, what is written already
  SpaceState state = SpaceState::enough;  ///< what has been given up, or is due

  /// Until video would have to stop, if it is kept like this.
  double hours_left(Keep keep) const noexcept;
  /// What this much room calls for while video is kept like this.
  SpaceState calls_for(Keep keep) const noexcept;

 private:
  double kept_for_rows() const noexcept;
  double kept_for_patches() const noexcept;
  double video_hours(Keep keep) const noexcept;
 public:
  /// Of full video, what condensed keeps in all.
  double condensed_share() const noexcept;
};

}  // namespace xcore
