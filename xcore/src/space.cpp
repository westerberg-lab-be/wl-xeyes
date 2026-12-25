#include "xcore/space.hpp"

#include <algorithm>
#include <filesystem>

namespace xcore {
namespace {
constexpr double kHour = 3600;
}

std::optional<std::uint64_t> room_in(const std::string& folder) {
  std::error_code error;
  const auto is = std::filesystem::space(folder, error);
  if (error) return std::nullopt;
  return is.available > is.capacity ? 0 : is.available;
}

double Space::kept_for_rows() const noexcept {
  if (needs.one_drive) return needs.rows * limits.rows_hours * kHour;
  // On a drive of their own, patches have nobody to make room for: they stop a minute before they would be cut.
  return limits.rows_hours > 0 ? 60 * needs.patches : 0;
}

double Space::kept_for_patches() const noexcept { return kept_for_rows() + needs.patches * limits.patches_hours * kHour; }

double Space::condensed_share() const noexcept { return std::min(1.0, limits.condensed_part + needs.condensed_more); }

double Space::video_hours(Keep keep) const noexcept {
  const bool full = keep == Keep::full;
  const double writes = needs.video * (full ? 1 : condensed_share()) + needs.patches + (needs.one_drive ? needs.rows : 0);
  const double to_come = full ? 0 : std::max(0.0, needs.for_now - for_now_there);
  return std::max(0.0, storage_bytes - kept_for_patches() - to_come) / writes / kHour;
}

double Space::hours_left(Keep keep) const noexcept {
  const double hours = video_hours(keep);
  return needs.one_drive ? hours : std::min(hours, session_bytes / needs.rows / kHour);
}

SpaceState Space::calls_for(Keep keep) const noexcept {
  if (storage_bytes < kept_for_rows()) return SpaceState::no_patches;
  if (storage_bytes < kept_for_patches()) return SpaceState::no_video;
  if (keep == Keep::full && video_hours(keep) * 60 < limits.condense_minutes) return SpaceState::condensed;
  return hours_left(keep) < limits.warn_hours ? SpaceState::low : SpaceState::enough;
}

}  // namespace xcore
