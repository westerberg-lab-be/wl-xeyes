#pragma once

#include "xcore/control_shape.hpp"

/// Moved to `xcore/include/xcore/control_shape.hpp` (`docs/xcore.md`). Its names are found here as before.
namespace xgaze {
using namespace xcore;

/// How long a question may wait for the tracker before `xgaze-run` answers it in its place, saying so: its `--answer-within`, if left
/// out. The tracker records a silence of its console this long (`console_silent`): every warning shown is recorded (PI, 2026-12-13).
inline constexpr double kAnswerWithinS = 5;

}  // namespace xgaze
