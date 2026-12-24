#!/usr/bin/env python3
"""Play a simulated session of wl-xcon's search task twice with the same animal: its gaze as wl-xcon's own
simulation states it, and as our tracker finds it in pictures. Prints how the two compare.

    python tools/try_session.py --xcon PATH [--trials 20] [--seed 7] [--camera FILE]

Build the program first (README). `--xcon` is a checkout of wl-xcon, or set `WLXE_XCON`. Simulation only: it
says how well the parts fit together, and nothing about a rig's precision or speed.
"""

from __future__ import annotations

import argparse
import os
import runpy
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

#: The search task's settings, near wl-xcon's own tests' (`_sessions.SEARCH_VALUES`), its object windows 2 degrees.
VALUES = {"fix_acquisition": 4.0, "fix_hold": 0.3, "response_deadline": 0.6, "target_hold": 0.2, "fix_window": 2.0,
          "object_window": 2.0, "array_eccentricity": 8.0, "set_size": 6, "target_index": 1, "array_rotation": 0.0,
          "fix_luminance": 40.0}
#: An animal that errs in every way it can, so that outcomes differ from trial to trial.
ANIMAL = {"accuracy": 0.8, "rt_median_s": 0.2, "early_rate": 0.15, "engagement": 0.9}


def search(xcon: Path):
    """wl-xcon's visual-search reference task, and the values a trial of it is run with."""
    trial = runpy.run_path(str(xcon / "tasks" / "visual_search.py"))["search"]
    looks = {p.name: p.choices[0] for p in trial.params if p.unit == "appearance"}
    return trial, {**VALUES, **looks}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.partition("\n\n")[0])
    parser.add_argument("--xcon", type=Path, default=os.environ.get("WLXE_XCON"))
    parser.add_argument("--trials", type=int, default=20)
    parser.add_argument("--seed", type=int, default=7)
    parser.add_argument("--camera", type=Path, default=ROOT / "cameras" / "example.toml")
    asked = parser.parse_args()
    if asked.xcon is None:
        parser.error("say where a checkout of wl-xcon is: --xcon PATH")
    program = Path(os.environ.get("XGAZE_BUILD", ROOT / "build")) / "xgaze-track"
    sys.path.insert(0, str(Path(asked.xcon).resolve()))
    from wl_xcon import simeye

    from wl_xgaze import xconsim

    trial, values = search(Path(asked.xcon))
    own = xconsim.play(simeye.Eye(seed=asked.seed, **ANIMAL), trial, values, asked.trials)
    with xconsim.ImagedEye(asked.camera, asked.seed, program=program, **ANIMAL) as eye:
        with xconsim.through(xconsim.calibrate(eye)):
            seen = xconsim.play(eye, trial, values, asked.trials)
    print(xconsim.compared(own, seen))
    print(eye.said, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
