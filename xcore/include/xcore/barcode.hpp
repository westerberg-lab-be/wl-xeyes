#pragma once

#include <cstdint>

/// What the images and the sent signals share: how the sync box's barcode line stood, and an error nobody can give.
namespace xcore {

inline constexpr std::uint32_t kErrorUnknown = 0xFFFFFFFF;

enum class Barcode : std::uint8_t { low = 0, high = 1, unknown = 2 };

}  // namespace xcore
