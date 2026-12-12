#pragma once

#include <cstdint>
#include <string>

#include "xeyes/record.hpp"

namespace xeyes {

/// Limits on a drive with room for everything, whatever this machine's has.
inline RecordLimits roomy() {
  RecordLimits out;
  out.free_bytes = [](const std::string&) { return std::uint64_t{1} << 60; };
  return out;
}

}  // namespace xeyes
