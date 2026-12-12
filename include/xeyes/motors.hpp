#pragma once

#include <cstdint>
#include <string>

/// **The slides carry cameras in front of an animal's head** (the design, §3.4; welfare item 4). This file and
/// `src/motors.cpp` are all there is that asks them to move.
namespace xeyes {

enum class Slide : std::uint8_t { focus_left, focus_right, sideways };

struct Move {
  Slide slide;
  std::int32_t um;  ///< how far, and which way by its sign
};

/// The farthest one request may go, in µm. The hard ends on the rail are what really stops a slide.
inline constexpr std::int32_t kFarthestMoveUm = 5'000;

class Motors {
 public:
  virtual ~Motors() = default;
  /// Empty if it moves, or why it does not.
  virtual std::string move(const Move& move) = 0;
  /// Why there are none to ask; empty if there are.
  virtual std::string absent() const { return {}; }
};

/// None are built yet.
class NoMotors final : public Motors {
 public:
  std::string move(const Move&) override { return absent(); }
  std::string absent() const override { return "no motors"; }
};

/// What a request to move comes to: empty if it moves, or why not. **Never while a session is recorded, and never without
/// a person at the rig who has said so for this very move.**
std::string ask_to_move(Motors& motors, const Move& move, bool recording, bool person_at_rig);

}  // namespace xeyes
