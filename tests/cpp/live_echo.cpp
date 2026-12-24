// A test tool: tests/test_live.py sends messages, this unpacks each and packs it again.
// In and out, each is a 32-bit size in this machine's order, then that many bytes. Size 0 out: refused.
#include "xgaze/live.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>

int main() {
  std::uint32_t size = 0;
  while (std::fread(&size, sizeof size, 1, stdin) == 1) {
    std::vector<std::byte> in(size);
    if (std::fread(in.data(), 1, size, stdin) != size) return 2;
    std::array<std::byte, xgaze::live::kMaxBytes> out;
    const auto message = xgaze::live::unpack(in);
    const auto written = static_cast<std::uint32_t>(message ? xgaze::live::pack(*message, out) : 0);
    std::fwrite(&written, sizeof written, 1, stdout);
    std::fwrite(out.data(), 1, written, stdout);
  }
  return 0;
}
