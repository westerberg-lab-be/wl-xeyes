#!/usr/bin/env python3
"""Try the joining and the fast saccade rule on simulated gaze, and write their golden traces.

    python tools/try_joining.py [YYYY-MM-DD]      write docs/measurements/simulation/<date>-joining.md
    python tools/try_joining.py --golden          write tests/golden/join-v1/
    python tools/try_joining.py --golden --check  change nothing; exit 1 and name every file that differs

Arithmetic on simulated eyes, the same on every machine. No eye, camera or rig was involved. The record
takes some minutes: it runs the reference itself over an hour of samples for each number of false starts.
"""

from __future__ import annotations

import argparse
import datetime
import json
import math
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

from wl_xgaze import join, simmotion
from wl_xgaze.reach import CAMERA_BELOW_DEG
from wl_xgaze.simeyes import Eye, State

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "docs" / "measurements" / "simulation"
GOLDEN = ROOT / "tests" / "golden" / "join-v1"

NOISE_DEG = 0.0065  # on each axis of each sample: the design's 0.39 arcmin
NOISES = (1, 2, 3, 4)  # times that
SPEEDS = (40.0, 60.0, 80.0, 100.0, 120.0)
SIZES_DEG = (0.7, 0.9, 2.0, 5.0, 10.0, 20.0)
#: How far the pupil's center moves in the eye for 1 mm of pupil width. Wildenmann and Schaeffel 2013: 0.05 mm on
#: average in ten people; over 1.5° in some, which at their 12° a mm is 0.125 mm.
CENTER_MM_PER_MM = (("average person", 0.05), ("the worst of ten people", 0.125))
PUPIL_CHANGES_MM = (0.5, 1.0, 2.0)
MISSED = (0.001, 0.003, 0.01, 0.03)


# ------------------------------------------------------------------------------------- simulated gaze


def fine_gaze(states: list[State], eye: Eye = Eye()) -> np.ndarray:
    """What P1 − P4 says of each state after a perfect map, degrees, `(n, 2)`: gaze, less P4's own trembling."""
    gaze = np.array([(s.az_deg, s.el_deg) for s in states])
    extra_mm = np.array([s.p4_extra_um for s in states]) / 1000
    up = math.cos(math.radians(CAMERA_BELOW_DEG))
    return gaze - extra_mm / (eye.gain_mm_per_deg * np.array([1.0, up]))


def coarse_mm_per_deg(eye: Eye = Eye()) -> float:
    """How far pupil − P1 moves sideways for 1°."""
    return eye.pupil_mm_per_deg - (eye.p4_mm_per_deg - eye.gain_mm_per_deg)


def fixation(seconds: float, rate: float, noise_deg: float, seed: int) -> list[tuple[float, float]]:
    """Fine gaze with the eye fixating: drift, P4's trembling, and noise on each axis of each sample."""
    for_eye, for_noise = np.random.default_rng(seed).spawn(2)
    gaze = fine_gaze(simmotion.trace(seconds, rate, for_eye, saccades=False, blinks=False))
    return [tuple(at) for at in (gaze + for_noise.normal(0, noise_deg, gaze.shape)).tolist()]


def saccade(degrees: float, seconds: float, rate: float, begins: float = 0.0) -> list[tuple[float, float, float]]:
    """`(t, x, y)` of a smooth (minimum-jerk) saccade to the right, without noise, until 20 ms after it."""
    times = np.arange(math.ceil((begins + seconds + 0.02) * rate)) / rate
    s = np.clip((times - begins) / seconds, 0, 1)
    return [(t, x, 0.0) for t, x in zip(times.tolist(), (degrees * s**3 * (10 - 15 * s + 6 * s**2)).tolist())]


# ------------------------------------------------------------------------------------- the trials


def false_starts(points: list[tuple[float, float]], rate: float, speed_deg_s: float) -> int:
    """How often the fast rule fires on these. The eye never left fixation, so each is false."""
    rule = join.Fast(speed_deg_s)
    return sum(rule.step(n / rate, x, y) is not None for n, (x, y) in enumerate(points))


def _ten_minutes(job: tuple[int, int, int]) -> list[int]:
    rate, times, seed = job
    points = fixation(600, rate, times * NOISE_DEG, seed)
    return [false_starts(points, rate, speed) for speed in SPEEDS]


def false_start_table(rate: int) -> list[str]:
    """False starts in an hour, six pieces of ten minutes."""
    jobs = [(rate, times, seed) for times in NOISES for seed in range(6)]
    with ProcessPoolExecutor(2) as pool:
        counts = np.array(list(pool.map(_ten_minutes, jobs))).reshape(len(NOISES), 6, len(SPEEDS)).sum(axis=1)
    lines = [f"| Noise, each axis | {' | '.join(f'above {s:g}°/s' for s in SPEEDS)} |", "|---" * (len(SPEEDS) + 1) + "|"]
    for times, row in zip(NOISES, counts):
        lines.append(f"| {times} × {NOISE_DEG}° | {' | '.join(f'{n:,}' for n in row.tolist())} |")
    return lines


def soonest_table() -> list[str]:
    """How long after a saccade begins the fast rule fires, over twenty places of its start between two samples."""
    lines = ["| Saccade | lasts | top speed | fires at 1000/s | fires at 500/s |", "|---|---|---|---|---|"]
    for size in SIZES_DEG:
        lasts = 0.021 + 0.0022 * size
        cells = []
        for rate in (1000, 500):
            after = []
            for begins in np.arange(20) / 20 / rate:
                rule = join.Fast()
                after += [1000 * (t - begins) for t, x, y in saccade(size, lasts, rate, begins) if rule.step(t, x, y)]
            cells.append(f"{min(after):.1f}-{max(after):.1f} ms" if len(after) == 20 else
                         f"{len(after)} in 20" if after else "never")
        lines.append(f"| {size:g}° | {1000 * lasts:.0f} ms | {1.875 * size / lasts:.0f}°/s | {' | '.join(cells)} |")
    return lines


def coarse_errors(deg_per_mm: float, change_mm: float, before_mm_s: float = 0.0) -> tuple[float, float, float]:
    """The eye stands still. P4 goes after a second, with the pupil's width already changing at `before_mm_s`;
    it then changes by `change_mm` in a second. How far off gaze is, in degrees: the first coarse sample,
    the last one, and the first fine one after P4 is back."""
    joiner, off, names = join.Joiner(), [], []
    for n in range(2200):
        t = n / 1000
        since = min(max(t - 1, 0), 1)
        wide_mm = before_mm_s * (min(t, 1) - 1) + change_mm * since**2 * (3 - 2 * since)
        x, _, name = joiner.step(t, None if 1 <= t < 2 else (0.0, 0.0), (-2.0 + deg_per_mm * wide_mm, 0.0))
        off.append(x)
        names.append(name)
    coarse = [n for n, name in enumerate(names) if name == "coarse"]
    return off[coarse[0]], off[coarse[-1]], off[coarse[-1] + 1]


def pupil_table() -> list[str]:
    head = " | ".join(f"after {mm:g} mm more" for mm in PUPIL_CHANGES_MM)
    lines = [
        f"| Pupil's center | in gaze | {head} | at once, if already changing 1 mm/s |",
        "|---" * (len(PUPIL_CHANGES_MM) + 3) + "|",
    ]
    for eye_name, eye in (("person's eye", Eye()), ("macaque-size eye, ASSUMED", Eye.macaque())):
        for name, moves in CENTER_MM_PER_MM:
            per_mm = moves / coarse_mm_per_deg(eye)
            ends = " | ".join(f"{coarse_errors(per_mm, mm)[1]:.2f}°" for mm in PUPIL_CHANGES_MM)
            lines.append(f"| {moves} mm per mm, {name}; {eye_name} | {per_mm:.2f}° per mm | {ends} "
                         f"| {coarse_errors(per_mm, 1.0, before_mm_s=1.0)[0]:.2f}° |")
    return lines


def lost_table() -> list[str]:
    """What P4 missed in single images, at random, costs: the share of samples that are coarse, over ten minutes."""
    lines = [f"| P4 missed in | {' | '.join(f'{100 * p:g}% of images' for p in MISSED)} |", "|---" * (len(MISSED) + 1) + "|"]
    for rate in (1000, 500):
        cells = []
        for p in MISSED:
            joiner, missed = join.Joiner(), np.random.default_rng(1).random(600 * rate) < p
            names = [joiner.step(n / rate, None if m else (0.0, 0.0), (0.0, 0.0))[2] for n, m in enumerate(missed.tolist())]
            cells.append(f"{100 * names.count('coarse') / len(names):.0f}%")
        lines.append(f"| on coarse, at {rate}/s | {' | '.join(cells)} |")
    return lines


def record(date: str) -> str:
    return "\n".join([
        f"# Joining fine and coarse gaze, and the fast saccade rule ({date})",
        "",
        "**This is a simulation, not a measurement.** No eye, camera or rig was involved, and nothing here says how",
        "precise or how quick a rig is. Script: `tools/try_joining.py`, which runs `wl_xgaze/join.py` itself. The rules:",
        "`docs/contracts/joining.md`.",
        "",
        "## How soon the fast rule fires",
        "",
        "3 speeds running above 60°/s. Smooth saccades without noise, each begun at twenty places between two samples;",
        "they last 21 + 2.2 ms for each degree (ASSUMED). From the eye's first movement to the middle of the exposure the",
        "rule fires on. The tracker's own delay and the wait for a refresh come on top.",
        "",
        *soonest_table(),
        "",
        "**A saccade under about 0.8° is not above 60°/s for long enough, so this rule does not see it.**",
        "",
        "## False starts in an hour of fixation",
        "",
        "Every firing counts: the eye only drifts, and P4 trembles by 1.5 µm on each axis (about 0.010° across, 0.013°",
        f"up). Noise is drawn anew for each sample and each axis; {NOISE_DEG}° is the design's 0.39 arcmin. The trembling is",
        "the eye's own and does not grow with the noise. 0 in an hour means fewer than about 3 an hour, at 95%.",
        "",
        "At 1000/s:",
        "",
        *false_start_table(1000),
        "",
        "At 500/s, where the same noise in a sample is half the speed:",
        "",
        *false_start_table(500),
        "",
        "## How far off coarse gaze is when the pupil changes size",
        "",
        "The pupil's center moves in the eye as it opens and closes, and coarse gaze cannot tell that from the eye turning.",
        "The shift is set when P4 goes and stands still, so whatever the pupil does afterward goes straight into gaze:",
        "",
        *pupil_table(),
        "",
        "- The center's movement is from ten people ([Wildenmann and Schaeffel 2013](https://doi.org/10.1111/opo.12086), its",
        "  abstract; a correction to the paper was not read). It differed in size and direction from person to person.",
        "- A macaque's error with another video tracker was 0.2 to 1° over about a second, and up to 2°",
        "  ([Kimmel, Mammo and Newsome 2012](https://doi.org/10.3389/fnbeh.2012.00049)). In people it was 0.3 to 5.2° from a",
        "  black to a white screen, 2.6° on average ([Drewes et al. 2014](https://doi.org/10.1371/journal.pone.0111197)).",
        "- The last column is the jump left when P4 goes while the pupil is changing: the mean is of the last 0.5 s, so it",
        "  is 0.25 s old. With a steady pupil there is none.",
        "- When fine comes back, gaze goes to it in one step, as large as coarse's error was.",
        "",
        "## What a P4 missed now and then costs",
        "",
        "Each miss means 50 ms on coarse, so misses scattered one at a time cost far more than their number. A whole",
        "image lost, both signals with it, costs only itself.",
        "",
        *lost_table(),
        "",
        "## What it leaves out",
        "",
        "How well either map fits; how noisy coarse is; P4's wobble and the pupil's as a saccade ends; saccades that are not",
        "smooth; a P4 or a pupil that is wrongly called good. Real recordings come with the first animal.",
        "",
    ])


# ------------------------------------------------------------------------------------- golden traces

COARSE_OFF = (-1.5, 0.8)
LINE = (5.0, 0.0, 1.0, 0.0)


def _still(seconds: float, rate: int, seed: int = 1, at=(3.0, 2.0), noise_deg: float = NOISE_DEG) -> list[list]:
    """Steps `[t, fine, coarse]` of an eye in fixation, coarse off by a fixed amount and noisier."""
    fine = np.array(fixation(seconds, rate, noise_deg, seed)) + at
    noise = np.random.default_rng(seed + 100).normal(0, 2 * noise_deg, fine.shape)
    return [[n / rate, tuple(f), tuple(c)] for n, (f, c) in enumerate(zip(fine.tolist(), (fine + COARSE_OFF + noise).tolist()))]


def _lose(steps: list[list], start: float, end: float, fine: bool = True, coarse: bool = False) -> None:
    for step in steps:
        if start <= step[0] < end:
            step[1] = None if fine else step[1]
            step[2] = None if coarse else step[2]


def _p4_lost_and_back(rate: int) -> list[list]:
    steps = _still(0.9, rate)
    _lose(steps, 0.6, 0.7)
    _lose(steps, 0.72, 0.73)  # P4 for 20 ms, then gone again
    return steps


def _fine_never_seen() -> list[list]:
    steps = _still(0.2, 1000)
    _lose(steps, 0, 0.1)
    return steps


def _blink_and_lost_image() -> list[list]:
    steps = _still(0.5, 1000)
    _lose(steps, 0.1, 0.101, coarse=True)
    _lose(steps, 0.2, 0.35, coarse=True)
    return steps


def _pupil_changes() -> list[list]:
    """The pupil's center moves coarse by 0.6° while P4 is gone."""
    steps = _still(0.8, 1000)
    _lose(steps, 0.3, 0.7)
    return [[t, f, (c[0] + 0.6 * min(max(t - 0.3, 0) / 0.4, 1), c[1])] for t, f, c in steps]


def _saccades(rate: int) -> list[list]:
    """10° right at 0.1 s, and 10° back at 0.25 s. The image before the one the fast rule would fire on is
    lost. P4 is gone past 9°."""
    steps, there = _still(0.4, rate, at=(0.0, 0.0)), lambda t: float(np.clip(t / 0.045, 0, 1))
    for step in steps:
        out, back = there(step[0] - 0.1), there(step[0] - 0.25)
        x = 10 * (out**3 * (10 - 15 * out + 6 * out**2) - back**3 * (10 - 15 * back + 6 * back**2))
        step[1], step[2] = ((p[0] + x, p[1]) for p in step[1:])
        if step[1][0] > 9:
            step[1] = None
    fires = 0.108 if rate == 1000 else 0.112
    _lose(steps, fires - 1.5 / rate, fires - 0.5 / rate, coarse=True)
    return steps


def _bad_times_and_numbers() -> list[list]:
    steps = _still(0.12, 1000)
    nan, inf = math.nan, math.inf
    for at, (t, fine, coarse) in {
        20: (0.019, (9.0, 9.0), (9.0, 9.0)), 30: (0.010, (9.0, 9.0), (9.0, 9.0)), 40: (nan, (9.0, 9.0), (9.0, 9.0)),
        50: (inf, (9.0, 9.0), (9.0, 9.0)), 60: (0.060, (nan, 2.0), steps[60][2]), 115: (0.115, (3.0, inf), (nan, 1.0)),
    }.items():
        steps[at] = [t, fine, coarse]
    return steps + [[0.5 + t, f, c] for t, f, c in steps[:3]] + steps[:3]  # the clock set back by 0.5 s and more


def swinging(rate: int, noise_deg: float = NOISE_DEG) -> tuple[list[list], list[tuple[float, float]]]:
    """Steps `[t, fine, coarse, settling]` of 10° right at 0.2 s and back at 0.45 s, and where the eye was. **The swing is made up** (ours):
    in a saccade of 45 ms fine lags by up to 0.8°, and then it rings, 1° at 40 a second, a third of it left every 15 ms. Coarse has none.
    Settling is told 8 ms after a saccade began, as a detector would, until 60 ms after its end."""
    steps, truth = _still(0.7, rate, at=(0.0, 0.0), noise_deg=noise_deg), []
    for step in steps:
        x, swing, settling = 0.0, 0.0, False
        for begins, way in ((0.2, 1), (0.45, -1)):
            since = step[0] - begins
            s = min(max(since / 0.045, 0.0), 1.0)
            x += way * 10 * s**3 * (10 - 15 * s + 6 * s**2)
            swing -= way * 0.8 * 16 * s**2 * (1 - s) ** 2
            if since > 0.045:
                swing += way * math.exp(-(since - 0.045) / 0.015) * math.sin(2 * math.pi * 40 * (since - 0.045))
            settling = settling or 0.008 - 1e-9 < since < 0.105 - 1e-9
        truth.append((step[1][0] + x, step[1][1]))
        step[1], step[2] = (truth[-1][0] + swing, truth[-1][1]), (step[2][0] + x, step[2][1])
        step.append(settling)
    return steps, truth


def _settling_and_losses() -> list[list]:
    """The losses, left-out words and new clock that `TRACES` names."""
    steps = _still(0.8, 1000)
    _lose(steps, 0.002, 0.005, fine=False, coarse=True)
    _lose(steps, 0.150, 0.170)
    _lose(steps, 0.300, 0.302, coarse=True)
    _lose(steps, 0.380, 0.390)
    _lose(steps, 0.560, 0.600)
    told = [(0, 0.010, True), (0.010, 0.140, False), (0.140, 0.200, True), (0.200, 0.290, False), (0.290, 0.390, True),
            (0.390, 0.450, False), (0.450, 0.451, True), (0.451, 0.470, None), (0.470, 0.480, False), (0.480, 0.490, True),
            (0.490, 0.500, False), (0.500, 0.550, None), (0.550, 0.620, False), (0.620, 0.630, True), (0.630, 0.780, False),
            (0.780, 0.801, True)]
    for step in steps:
        step.append(next(word for start, end, word in told if start <= step[0] < end))
    steps[700] = [0.690, (9.0, 9.0), (9.0, 9.0), True]  # refused, so nothing of it is told
    return steps + [[t, f, c, n < 20] for n, (t, f, c, _) in enumerate(steps[:100])]  # the clock set back while settling


def _in_turn(*parts: tuple, starts: float = 0.0, exact: bool = False) -> list[list]:
    """Steps `[t, fine, coarse, settling]` at 1000/s of a still eye: `(samples, fine, coarse, told)` one part after the other. `fine` is True, None or a
    false P4's place. A part of `(ms,)` is time without a step. `exact`: no noise."""
    still = _still(sum(part[0] for part in parts) / 1000, 1000)
    steps, n = [], 0
    for many, *what in parts:
        for t, fine, coarse in still[n:n + many] if what else []:
            if exact:
                fine, coarse = (3.0, 2.0), (3.0 + COARSE_OFF[0], 2.0 + COARSE_OFF[1])
            steps.append([starts + t, fine if what[0] is True else what[0], coarse if what[1] else None, what[2]])
        n += many
    return steps


FALSE_P4 = (9.0, 9.0)


def _false_p4() -> list[list]:
    return _in_turn((300, True, True, False), (20, None, True, False), (45, FALSE_P4, True, False), (20, None, True, False),
                    (80, True, True, False), (20, None, True, False), exact=True)


def _false_p4_pushes_out() -> list[list]:
    return _in_turn((15, True, True, False), (601, None, True, False), (25, FALSE_P4, True, False), (5, None, True, False),
                    (51, True, False, False), (20, None, True, False), exact=True)


def _p4_proven_inside() -> list[list]:
    """P4 is back for 51 ms, 31 of them before settling, and gone again; then for 50 ms, which is one sample short of proof."""
    def once(good: int) -> tuple:
        return ((100, True, True, False), (50, None, True, False), (31, (3.5, 1.5), True, False), (good - 31, True, True, True),
                (10, None, True, True), (60, True, True, True), (1, True, True, False), (10, None, True, False), (60, True, True, False))
    return _in_turn(*once(51), *once(50), (10, None, True, False))


def _lost_image_before() -> list[list]:
    return _in_turn((300, True, True, False), (1, None, False, False), (5, True, True, False), (10, True, True, True),
                    (60, True, True, False), (20, None, True, False))


def _what_waits() -> list[list]:
    """The edges of the 20 ms. Which of these times lie just under 20 ms apart as floating-point numbers, and which just over, is chance: so three
    losses, and three times that settling is told, a sample apart."""
    parts = [(100, True, True, False), (6,), (30, True, True, True), (60, True, True, False), (20, None, True, False)]  # told after 6 ms without a step
    for more in range(3):
        parts += [(90 + more, True, True, False), (10, None, True, False)]
        parts += [(90 + more, True, True, False), (10, True, True, True)]
    # A flicker while the samples from before the loss still wait; then settling is told with P4 gone, when they have counted.
    parts += [(80, True, True, False), (5, None, True, False), (5, FALSE_P4, True, False), (25, None, True, False), (10, None, True, True),
              (70, True, True, False), (10, None, True, False)]
    return _in_turn(*parts)


def _clock_set_back() -> list[list]:
    return [
        *_in_turn((100, True, True, False), (10, True, True, True), starts=30.0),
        *_in_turn((10, True, True, None), (60, None, True, None), (70, True, True, False), starts=20.0),  # the old word: settling
        *_in_turn((10, True, True, None), (10, None, True, None), (60, True, True, False), starts=10.0),  # the old word: not; and what waited
        *_in_turn((40, True, True, False), (10, None, True, False)),
        [0.045, (3.0, 2.0), (1.5, 2.8), True],  # refused, so not told
        *_in_turn((60, True, True, None), (10, None, True, None), starts=0.05),
    ]


def _pupil_and_settling() -> list[list]:
    """Steps `[t, fine, coarse, pupil_mm, settling]`. Coarse moves by 0.6° across and −0.2° up for each mm. 50 ms apart at first, the most that
    counts toward the 10 s that are learned from; then at 1000/s."""
    def pupil(t: float) -> float:
        return 3.0 + 0.4 * math.sin(2 * math.pi * t / 3)

    slow = [n / 20 for n in range(240)]  # 12 s
    # P4 gone at 9 s; at 10.1 s, when less than 10 s were learned from, a gap counting as 50 ms; and at 11 s, when more were.
    given = [(t, None if n in (*range(180, 184), *range(202, 204), *range(220, 224)) else True, None) for n, t in enumerate(slow)]
    t, fast = 12.0, [(100, True, False), (10, FALSE_P4, False), (70, FALSE_P4, True), (100, True, False), (60, None, False), (30, FALSE_P4, False),
                     (20, None, False), (90, True, False), (60, True, True), (60, True, False), (60, None, False)]
    for many, fine, told in fast:
        given += [(t + n / 1000, fine, told) for n in range(many)]
        t += many / 1000
    steps = []
    for n, (t, fine, told) in enumerate(given):
        mm = pupil(t)
        coarse = 3.0 + COARSE_OFF[0] + 0.6 * (mm - 3), 2.0 + COARSE_OFF[1] - 0.2 * (mm - 3)
        steps.append([t, (3.0, 2.0) if fine is True else fine, coarse, None if n % 50 == 49 else mm, told])
    return steps


TRACES = {
    "p4_lost_and_back": (1000, "P4 goes at 0.6 s, flickers for 20 ms, and is back for good at 0.73 s",
                         lambda: _p4_lost_and_back(1000)),
    "p4_lost_and_back_500": (500, "the same at 500/s", lambda: _p4_lost_and_back(500)),
    "fine_never_seen": (1000, "coarse alone, unshifted; fine from 0.1 s", _fine_never_seen),
    "blink_and_lost_image": (1000, "one image lost at 0.1 s, a blink from 0.2 to 0.35 s", _blink_and_lost_image),
    "pupil_changes_on_coarse": (1000, "P4 is gone from 0.3 to 0.7 s, and the pupil moves coarse by 0.6°", _pupil_changes),
    "saccades": (1000, "10° right at 0.1 s with one image lost as it starts, 10° back at 0.25 s; P4 gone past 9°",
                 lambda: _saccades(1000)),
    "saccades_500": (500, "the same at 500/s", lambda: _saccades(500)),
    "bad_times_and_numbers": (1000, "times that repeat, go back or are none; numbers that are none; a clock set back",
                              _bad_times_and_numbers),
    "settling_saccades": (1000, "10° right at 0.2 s and back at 0.45 s; fine swings in each and after it (made up), settling told from 8 ms "
                          "after its start to 60 ms after its end", lambda: swinging(1000)[0]),
    "settling_saccades_500": (500, "the same at 500/s", lambda: swinging(500)[0]),
    "settling_and_losses": (1000, "settling from the first sample; fine, coarse or both lost inside it; P4 back late in it; told on some steps "
                            "only; begun again 10 ms after it ended; a sample refused; the clock set back while settling", _settling_and_losses),
    "settling_false_p4": (1000, "a false P4 for 45 ms, then the true one, lost again: nothing of the false one is in the shift. No noise", _false_p4),
    "settling_false_p4_pushes_out": (1000, "a false P4 half a second after the only good differences: they are gone, and so is the false one, so there is no "
                                     "shift. No noise", _false_p4_pushes_out),
    "settling_p4_proven_inside": (1000, "a P4 good for 50 ms inside settling and lost there, and one a sample short of that", _p4_proven_inside),
    "settling_lost_image_before": (1000, "one image lost whole 5 ms before settling of 10 ms: the 50 ms begin after that image. Its "
                                   "settle_wait_s is 35 ms, not 20", _lost_image_before),
    "settling_what_waits": (1000, "settling told after 6 ms without a step; P4 lost, and settling told, where differences are just 20 ms old; a flicker while "
                            "good ones wait; settling told with P4 gone", _what_waits),
    "settling_clock_set_back": (1000, "the clock set back while settling, and while differences wait, with nothing told on the new clock; settling told "
                                "with a sample that is refused", _clock_set_back),
    "settling_pupil": (1000, "the pupil's size told; 50 ms apart until 12 s, then 1000/s; settling not told, then told; P4 lost before and after 10 s were "
                       "learned from; a false P4 before and in settling, and one that waits. No noise", _pupil_and_settling),
}


#: Another `settle_wait_s` than the reference's, s: a live version with 20 ms built in fails that trace.
WAITS_S = {"settling_lost_image_before": 0.035}


def _plain(value):
    """As JSON can hold it: a lost signal null, a number that is none its name."""
    if isinstance(value, tuple):
        return [_plain(v) for v in value]
    if isinstance(value, float):
        return round(value, 6) if math.isfinite(value) else str(value)
    return value


def golden() -> dict[str, bytes]:
    files = {}
    for name, (rate, says, make) in TRACES.items():
        steps = make()
        # What a step holds: the traces from before settling was told stay as they are, byte for byte.
        more = {3: [], 4: ["settling"], 5: ["pupil_mm", "settling"]}[len(steps[0])]
        joiner = join.Joiner(**({"settle_wait_s": WAITS_S[name]} if name in WAITS_S else {}))
        fast, crossed = join.Fast(), join.Crossed(join.Line(*LINE))
        head = {
            "format": 1, "says": says, "simulated": True, "rate_hz": rate, "keep_s": joiner.keep_s, "back_s": joiner.back_s,
            **({"settle_wait_s": joiner.settle_wait_s} if more else {}),
            "speed_deg_s": fast.speed_deg_s, "speed_samples": fast.samples, "line": list(LINE), "line_samples": crossed.samples,
            "columns": ["t", "fine", "coarse", *more, "x", "y", "signal", "fast", "crossed"],
        }
        rows = []
        for step in steps:
            t, fine, coarse, *rest = given = [_plain(v) for v in step]
            pairs = [None if p is None else tuple(map(float, p)) for p in (fine, coarse)]
            x, y, signal = joiner.step(float(t), *pairs, **dict(zip(more, rest)))
            at = [None if math.isnan(v) else round(v, 9) for v in (x, y)]
            rows.append(json.dumps([*given, *at, signal, fast.step(float(t), x, y), crossed.step(float(t), x, y)],
                                   allow_nan=False))
        top = json.dumps(head, indent=1, ensure_ascii=False)[:-2]
        files[f"{name}.json"] = (top + ',\n "steps": [\n  ' + ",\n  ".join(rows) + "\n ]\n}\n").encode()
    return files


def check(made: dict[str, bytes], folder: Path) -> list[str]:
    there = {path.name: path.read_bytes() for path in folder.iterdir()} if folder.is_dir() else {}
    wrong = [f"missing: {name}" for name in made.keys() - there.keys()]
    wrong += [f"not one of ours: {name}" for name in there.keys() - made.keys()]
    return sorted(wrong + [f"differs: {name}" for name in made.keys() & there.keys() if made[name] != there[name]])


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Try the joining rules on simulated gaze.")
    parser.add_argument("date", nargs="?", default=datetime.date.today().isoformat(), help="the record's date")
    parser.add_argument("--golden", action="store_true", help="write the golden traces, not the record")
    parser.add_argument("--check", action="store_true", help="with --golden: change nothing; exit 1 if a file differs")
    parser.add_argument("--dir", type=Path, default=GOLDEN, help="where the golden traces are")
    args = parser.parse_args(argv)
    if not args.golden:
        OUT.mkdir(parents=True, exist_ok=True)
        path = OUT / f"{args.date}-joining.md"
        path.write_text(record(args.date), encoding="utf-8")
        print(path.relative_to(ROOT))
        return 0
    made = golden()
    if args.check:
        wrong = check(made, args.dir)
        print("\n".join(wrong) or f"{len(made)} files as the code writes them")
        return 1 if wrong else 0
    args.dir.mkdir(parents=True, exist_ok=True)
    for name, data in made.items():
        (args.dir / name).write_bytes(data)
    print(f"wrote {len(made)} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
