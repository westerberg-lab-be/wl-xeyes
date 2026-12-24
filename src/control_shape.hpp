#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace xgaze {

/// The longest request, and how deep one may go: lists in maps in a map, and no further.
inline constexpr std::size_t kLongestRequest = 64 * 1024;
inline constexpr std::size_t kDeepest = 8;
/// How long a question may wait for the tracker before `xgaze-run` answers it in its place, saying so: its `--answer-within`, if left
/// out. The tracker records a silence of its console this long (`console_silent`): every warning shown is recorded (PI, 2026-12-13).
inline constexpr double kAnswerWithinS = 5;

/// Whether these bytes are one whole msgpack value, and nothing more. **Asked before anything unpacks them:** a reader
/// that calls itself for every level can be made to run out of stack by a few thousand bytes that say "a list of a list
/// of...", and one that believes a length can be made to ask for all the memory there is. This one does neither.
/// The format is msgpack's own (github.com/msgpack/msgpack, spec.md).
inline bool one_msgpack_value(std::span<const std::uint8_t> bytes) noexcept {
  std::array<std::uint64_t, kDeepest + 1> left{1};  // values still to come, at each depth
  std::size_t depth = 0, at = 0;
  const auto number = [&](std::size_t size, std::uint64_t& out) {
    if (bytes.size() - at < size) return false;
    out = 0;
    for (std::size_t k = 0; k < size; ++k) out = out << 8 | bytes[at++];
    return true;
  };
  while (true) {
    while (left[depth] == 0) {
      if (depth == 0) return at == bytes.size();
      --depth;
    }
    --left[depth];
    if (at == bytes.size()) return false;
    const std::uint8_t type = bytes[at++];
    std::uint64_t skip = 0, inside = 0;
    bool holds = false, ok = true;
    if (type <= 0x7F || type >= 0xE0) {                   // small whole numbers
    } else if (type <= 0x8F) {
      holds = true, inside = 2 * (type & 0x0F);
    } else if (type <= 0x9F) {
      holds = true, inside = type & 0x0F;
    } else if (type <= 0xBF) {
      skip = type & 0x1F;
    } else {
      switch (type) {
        case 0xC0: case 0xC2: case 0xC3: break;           // nil, false, true
        case 0xC4: case 0xD9: ok = number(1, skip); break;  // bytes, text
        case 0xC5: case 0xDA: ok = number(2, skip); break;
        case 0xC6: case 0xDB: ok = number(4, skip); break;
        case 0xCC: case 0xD0: skip = 1; break;
        case 0xCD: case 0xD1: skip = 2; break;
        case 0xCA: case 0xCE: case 0xD2: skip = 4; break;
        case 0xCB: case 0xCF: case 0xD3: skip = 8; break;
        case 0xDC: holds = true, ok = number(2, inside); break;
        case 0xDD: holds = true, ok = number(4, inside); break;
        case 0xDE: holds = true, ok = number(2, inside), inside *= 2; break;
        case 0xDF: holds = true, ok = number(4, inside), inside *= 2; break;
        default: return false;                            // extensions, and what is not msgpack
      }
    }
    if (!ok || bytes.size() - at < skip || inside > bytes.size() - at) return false;  // a value takes a byte at least
    at += skip;
    if (holds) {
      if (depth == kDeepest) return false;
      left[++depth] = inside;
    }
  }
}

}  // namespace xgaze
