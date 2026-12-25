#!/usr/bin/env python3
"""Time the C++ finder and judge on simulated pictures, and write the record.

    python tools/measure_find.py --machine dev-mac [--images 100000] [--date YYYY-MM-DD]

Build first, optimized (README). It draws 1000 pictures of the example camera, whole size, out of a
simulated minute with saccades, blinks, glints, tears and lashes; `xgaze-find --time` then holds them all
in memory, far more than any cache, and goes through them again and again, timing each picture.
Writes `docs/measurements/<machine>/<date>-find.md`, and beside it every time taken, counted in steps
of 5 us. **What it says is about that machine only.**

    python tools/measure_find.py --machine dev-mac --against OTHER/build/xgaze-find

times this build beside another on a machine that other work shares: the two take turns, and each picture counts by its
fastest pass, which other work slows least. It prints, and writes nothing. `--against` can be given more than once. With
`--worst`, instead of the ordinary pictures, ones made to take long: eight reflections around the pupil, round, long or dim;
streaks beside a P1 on its way, three or more; an eye shut; and six dark places and no eye.
"""

from __future__ import annotations

import argparse
import datetime
import os
import platform
import subprocess
from dataclasses import replace
from pathlib import Path

import numpy as np

from wl_xgaze import cameras, simeyes, simmotion
from wl_xgaze.simeyes import Eye, Lashes, LidGlint, State, Tear

ROOT = Path(__file__).resolve().parent.parent
DISTINCT = 1000
STEP_US = 5
#: The plan's: for one eye's picture, finding and judging, on the tracker PC.
TARGET_MS = {50.0: 0.4, 99.9: 0.7}


def pictures(camera, rng):
    """Ten runs of 100 pictures in a row, half of them where the lid moves."""
    trace = simmotion.trace(60.0, camera.rate_hz, rng)
    lid = np.array([s.lid_upper_mm for s in trace])
    moving = np.flatnonzero(lid[:-200] < simmotion.LID_UPPER_MM)
    for run in range(DISTINCT // 100):
        start = int(rng.choice(moving)) if run % 2 else int(rng.integers(len(trace) - 100))
        extras = (LidGlint(1.5), Tear(), Lashes(seed=run))[: run % 4]
        for state in trace[start : start + 100]:
            state = replace(state, pupil_mm=rng.uniform(3, 6) if run % 3 else 5.0)
            yield simeyes.render(camera, Eye(), state, rng, extras)[0]


def worst(camera, rng, each: int = 20) -> dict[str, list]:
    """Pictures that take long, `each` of a kind."""
    eye, px = Eye(), 1000 / camera.um_per_px
    state = State(0.0, 0.0, 5.0, 3.6, -4.0)
    truth, height = simeyes.truth(camera, eye, state), eye.p1_over_p4 * 45 * simeyes.pupil_noise_e(camera, eye)

    def lit(places, long_mm: float = 0.0, part: float = 1.0, out: bool = True):
        light = simeyes.light(camera, eye, state)
        for x, y in places:
            turn = np.arctan2(y - truth.pupil[1], x - truth.pupil[0]) if out else 0.0
            for along in np.linspace(-0.5, 0.5, 9) * long_mm * px:
                where, bell = simeyes.spot(light.shape, x + along * np.cos(turn), y + along * np.sin(turn), eye.p1_sigma_um / camera.um_per_px)
                light[where] += part * height / 9 * bell
        return light

    ring = [(truth.pupil[0] + 1.5 * px * np.cos(a), truth.pupil[1] + 1.5 * px * np.sin(a)) for a in np.arange(8) * np.pi / 4 + 0.3]
    near = [(truth.p1[0] + dx * px, truth.p1[1] + dy * px) for dx, dy in ((-0.6, 0.3), (0.6, 0.3), (-0.6, -0.4), (0.6, -0.4), (0, 0.6), (0, -0.6), (0.3, 0.9))]
    dark = np.full((camera.height_px, camera.width_px), 1050.0)
    y, x = np.mgrid[: camera.height_px, : camera.width_px]
    for k in range(6):
        dark[(np.abs(x - (120 + 260 * (k % 3))) < 60) & (np.abs(y - (150 + 300 * (k // 3))) < 60)] = 300.0
    plain = simeyes.light(camera, eye, state)
    kinds = {
        "8 round reflections": [lit(ring)], "8 long ones": [lit(ring, 0.12)], "8 dim ones": [lit(ring, part=0.02)],
        "2 streaks beside P1, after a plain eye": [plain, lit(near[:2], 0.12, out=False)],
        "7 streaks beside P1, after a plain eye": [plain, lit(near, 0.12, out=False)],
        "an eye shut": [simeyes.light(camera, eye, replace(state, lid_upper_mm=-3.0, lid_lower_mm=-3.0))],
        "six dark places, no eye": [dark],
    }
    return {name: [simeyes.expose(camera, lights[k % len(lights)], rng) for k in range(each)] for name, lights in kinds.items()}


def time_them(program: Path, camera, images: int, data: bytes | None = None, distinct: int = DISTINCT) -> np.ndarray:
    """The ms each picture took, in the order they ran."""
    data = data or b"".join(p.tobytes() for p in pictures(camera, np.random.default_rng(0)))
    command = [
        program, "--width", str(camera.width_px), "--height", str(camera.height_px), "--um-per-px",
        str(camera.um_per_px), "--time", str(-(-images // distinct)),
    ]
    out = subprocess.run(command, input=data, capture_output=True, check=True).stdout
    return np.array(out.split()[1:], dtype=float)[:images] / 1e6


def side_by_side(programs: list[Path], camera, shown, turns: int = 8, passes: int = 5) -> np.ndarray:
    """Each program's fastest pass over each picture, in ms: programs by pictures."""
    shown = [p.tobytes() for p in shown]
    data, count = b"".join(shown), len(shown)
    best = np.full((len(programs), count), np.inf)
    for _ in range(turns):
        for k, program in enumerate(programs):
            took = time_them(program, camera, passes * count, data, count).reshape(passes, count)
            best[k] = np.minimum(best[k], took.min(0))
    return best


def _read(*command: str) -> str:
    return subprocess.run(command, capture_output=True, text=True, cwd=ROOT).stdout.strip()


def _build(build: Path) -> str:
    lines = (build / "CMakeCache.txt").read_text(encoding="utf-8").splitlines()
    cache = dict(line.split("=", 1) for line in lines if "=" in line)
    if cache.get("XGAZE_SANITIZE:BOOL") == "ON":
        raise SystemExit("this build has the sanitizers on: its speed means nothing")
    return cache["CMAKE_BUILD_TYPE:STRING"]


def report(ms: np.ndarray, camera, machine: str, date: str, build: str, load: tuple[float, float]) -> str:
    rows = []
    for name, at in (("Middle", 50.0), ("99%", 99.0), ("99.9%", 99.9), ("99.99%", 99.99), ("Longest", 100.0)):
        target = f"{TARGET_MS[at]:g} ms" if at in TARGET_MS else ""
        rows.append(f"| {name} | {np.percentile(ms, at):.3f} ms | {target} |")
    changed = _read("git", "status", "--porcelain", "--", "src", "include", "xcore", "CMakeLists.txt")
    commit = _read("git", "rev-parse", "--short", "HEAD") + (" and the changes committed with this record" if changed else "")
    size, megabytes = f"{camera.width_px} x {camera.height_px}", DISTINCT * camera.width_px * camera.height_px / 1e6
    chip = _read("sysctl", "-n", "machdep.cpu.brand_string") or platform.processor()
    return f"""# How long finding and judging one picture takes ({date}, {machine})

**On a development machine, with nothing done to keep it quiet. This is not the tracker PC, and says nothing of a
rig.** The TARGET is the plan's, for the tracker PC (XY-001).

| One eye's picture | Here | TARGET there |
|---|---|---|
{chr(10).join(rows)}

- **What:** `Finder::find` and `Judge::judge`, one after the other on one thread, timed with a steady clock around both.
  Getting the picture and sending the sample are not in it.
- **Pictures:** {len(ms):,} timed, going round and round {DISTINCT} different ones: {size} pixels, simulated, with
  saccades, blinks, glints, tears and lashes. Together they are {megabytes:.0f} MB, so no picture is still in a cache when
  it comes round.
- **Machine:** {chip}, {os.cpu_count()} cores, {platform.system()} {platform.machine()}. Load over the last minute:
  {load[0]:.1f} before, {load[1]:.1f} after; **other work shared it**, so the long tail is partly theirs.
- **Build:** {build}, commit {commit}. **Script:** `tools/measure_find.py`. Every time, in steps of {STEP_US} us:
  `{date}-find.csv`.
"""


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--machine", required=True, help="the kind of machine, never its name: dev-mac, linux-bench")
    parser.add_argument("--images", type=int, default=100_000)
    parser.add_argument("--against", type=Path, action="append", help="another build's xgaze-find, to time this one beside")
    parser.add_argument("--worst", action="store_true", help="with --against: pictures that take long")
    parser.add_argument("--date", default=datetime.date.today().isoformat())
    args = parser.parse_args()
    camera = cameras.load(ROOT / "cameras" / "example.toml")
    build = Path(os.environ.get("XGAZE_BUILD", ROOT / "build"))
    if args.against:
        rng, programs = np.random.default_rng(0), [build / "xgaze-find", *args.against]
        for kind, shown in (worst(camera, rng) if args.worst else {"ordinary": pictures(camera, rng)}).items():
            for program, ms in zip(programs, side_by_side(programs, camera, shown, passes=20 if args.worst else 5), strict=True):
                print(f"{kind}, {program}:", *(f"{at:g}%: {np.percentile(ms, at):.3f} ms" for at in (50, 99, 100)), flush=True)
        print("load", *(f"{v:.1f}" for v in os.getloadavg()))
        return
    kind, before = _build(build), os.getloadavg()[0]
    ms = time_them(build / "xgaze-find", camera, args.images)
    folder = ROOT / "docs" / "measurements" / args.machine
    folder.mkdir(parents=True, exist_ok=True)
    (folder / f"{args.date}-find.md").write_text(
        report(ms, camera, args.machine, args.date, kind, (before, os.getloadavg()[0])), encoding="utf-8")
    steps, counts = np.unique((ms * 1000 // STEP_US).astype(int) * STEP_US, return_counts=True)
    rows = "".join(f"{step},{count}\n" for step, count in zip(steps.tolist(), counts.tolist(), strict=True))
    (folder / f"{args.date}-find.csv").write_text("from_us,pictures\n" + rows, encoding="utf-8")
    print(folder / f"{args.date}-find.md")


if __name__ == "__main__":
    main()
