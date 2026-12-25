#include "xgaze/motors.hpp"

namespace xgaze {

std::string ask_to_move(Motors& motors, const Move& move, bool recording, bool person_at_rig) {
  if (recording) return "nothing moves while a session is being recorded";
  if (!person_at_rig) return "a person at the rig must confirm every move";
  if (move.um == 0 || move.um < -kFarthestMoveUm || move.um > kFarthestMoveUm) {
    return "one move is 1 to " + std::to_string(kFarthestMoveUm) + " um, either way";
  }
  return motors.move(move);
}

}  // namespace xgaze
