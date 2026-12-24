#!/usr/bin/env python3
"""How often what is called good is wrong when something else shines on the eye, on simulated eyes, by one or more builds.

    python tools/measure_two_spots.py [--program NAME=build/xeyes-find ...] [--only near,dim] [--runs 20] [--jobs 4] [--out FILE.json]

Every build is given the same pictures (fixed seeds), so an old one can be held against a new one. A coarse sample is wrong over
1 degree off, a fine one over 0.33 degrees (0.089 and 0.144 mm a degree). 500 pictures a second. The record is
`docs/measurements/simulation/2026-12-21-comparison-fixes.md`. **Simulated eyes only: no number here is a measurement of a rig.**

- **first**: a second spot just like P1, toward the pupil's center, there from the first picture; P4 hidden for 200, then in view for 300.
- **start**, **blink**, **still**: the same at a random place 0.3 to 1.5 mm from P1, 120 pictures without P4 and 60 with it: from the
  start; after a blink of 0.1 s in which the eye turned; and after one in which it did not. `--runs` times 5 eyes.
- **near**: a second spot 0.03 to 0.3 mm from P1, as bright or less, at rest, P4 in view.
- **three**: P1 in plain view with a second spot like it in the same patch of full pixels, and a third 0.4 or 0.8 mm away, 60 pictures each;
  after 60 of the eye alone, or from the start. `--runs` turns of the three about P1.
- **dim**: P1 seen 20 times and then hidden, and another spot 0 to 1 mm from its place, dimmer.
- **natural**: `--runs` eyes that look about and blink for 2.4 s, P4 coming and going, always or never there, with a second spot like P1 from
  the start or from the middle; and with none.
- **saccades**: eyes that jump 1 to 16 degrees, the image smeared as they go, nothing else shining: what a fast eye costs.
"""

from __future__ import annotations

import argparse
import csv
import io
import json
import math
import subprocess
import sys
import tempfile
from dataclasses import replace
from functools import partial
from multiprocessing import Pool
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from wl_xeyes import cameras, simeyes, simmotion  # noqa: E402
from wl_xeyes.simeyes import Eye, State  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
EXAMPLE = cameras.load(ROOT / "cameras" / "example.toml")
UM, RATE = EXAMPLE.um_per_px, 500.0
PX = 1000 / UM
FINE_DEG, COARSE_DEG = 1 / PX / 0.144, 1 / PX / 0.089  # a pixel
OPEN = State(0.3, 0.2, 5.0, 3.6, -4.0)


def camera(width: int, height: int):
    return replace(EXAMPLE, width_px=width, height_px=height)


def off_by(program: str, pictures, truths) -> tuple[np.ndarray, np.ndarray]:
    """How far off each fine and each coarse sample is, in degrees; NaN where it is not called good."""
    pictures = np.asarray(pictures)
    _, height, width = pictures.shape
    command = [program, "--um-per-px", repr(UM), "--rate-hz", repr(RATE), "--width", str(width), "--height", str(height)]
    with tempfile.TemporaryFile() as file:
        file.write(pictures.tobytes())
        file.seek(0)
        out = subprocess.run(command, stdin=file, capture_output=True, check=True).stdout.decode()
    rows = list(csv.DictReader(io.StringIO(out)))
    column = lambda name: np.array([float(row[name]) for row in rows])  # noqa: E731
    p1, p4, pupil = (np.array([getattr(t, name) for t in truths]) for name in ("p1", "p4", "pupil"))
    answer = []
    for name, true, degrees in (("fine", p1 - p4, FINE_DEG), ("coarse", pupil - p1, COARSE_DEG)):
        off = np.hypot(column(f"{name}_x") - true[:, 0], column(f"{name}_y") - true[:, 1]) * degrees
        answer.append(np.where(column(f"{name}_mark") == 0, off, np.nan))
    return answer[0], answer[1]


def tell(fine: np.ndarray, coarse: np.ndarray) -> dict:
    out = {"images": len(fine)}
    for name, off, most in (("fine", fine, 0.33), ("coarse", coarse, 1.0)):
        good = np.isfinite(off)
        out |= {f"{name}_good": int(good.sum()), f"{name}_wrong": int((off > most).sum()),
                f"{name}_median_off_deg": round(float(np.median(off[good])), 2) if good.any() else None}
    return out


def add(light, at, height_e: float) -> None:
    where, bell = simeyes.spot(light.shape, *at, Eye().p1_sigma_um / UM)
    light[where] += height_e * bell


def p1_height_e(cam, eye) -> float:
    return eye.p1_over_p4 * 45 * simeyes.pupil_noise_e(cam, eye)


def beside(at, mm: float, turn: float) -> tuple[float, float]:
    return at[0] + mm * PX * math.cos(turn), at[1] + mm * PX * math.sin(turn)


def between_lids(cam, eye, state, at, clear_px: float = 0.0) -> bool:
    view = simeyes._View(cam, eye, state)
    return view.between_lids(at[0], at[1] - clear_px) and view.between_lids(at[0], at[1] + clear_px)


# ------------------------------------------------------------------------------------- held still


def first(programs, runs, pool) -> dict:
    cam, eye, rng, out = camera(340, 320), Eye(), np.random.default_rng(3), {}
    state = replace(OPEN, az_deg=0.0, el_deg=0.0)
    truth = simeyes.truth(cam, eye, state)
    turn = math.atan2(truth.pupil[1] - truth.p1[1], truth.pupil[0] - truth.p1[0])
    for apart in (0.25, 0.3, 0.35, 0.4, 0.45, 0.5, 0.6, 0.8):
        lights = []
        for snr in (0.0, 45.0):
            lights.append(simeyes.light(cam, eye, replace(state, p4_snr=snr)))
            add(lights[-1], beside(truth.p1, apart, turn), p1_height_e(cam, eye))
        pictures = [simeyes.expose(cam, lights[k >= 200], rng) for k in range(500)]
        for name, program in programs.items():
            fine, coarse = off_by(program, pictures, [truth] * 500)
            out[f"{apart:g} mm, {name}"] = {"p4_hidden": tell(fine[:200], coarse[:200]), "p4_seen": tell(fine[200:], coarse[200:])}
    return out


def _one_eye(kind: str, programs: dict, seed: int):
    cam, eye, rng = camera(380, 340), Eye(), np.random.default_rng([11, seed])
    look = lambda: (rng.uniform(-10, 10), rng.uniform(-8, 8))  # noqa: E731
    size = rng.uniform(3.5, 6.5)
    while True:
        state = State(*look(), size, 3.6, -4.0, p4_snr=0.0)
        truth = simeyes.truth(cam, eye, state)
        at = beside(truth.p1, rng.uniform(0.3, 1.5), rng.uniform(0, 2 * math.pi))
        if between_lids(cam, eye, state, at, 9):
            break
    plan = []
    if kind != "start":
        before = replace(state, p4_snr=45.0) if kind == "still" else State(*look(), size, 3.6, -4.0, p4_snr=45.0)
        shut = replace(before, lid_upper_mm=-3.5, lid_lower_mm=-4.0)
        plan = [(simeyes.light(cam, eye, before), before, 40), (simeyes.light(cam, eye, shut), shut, 50)]
    skip = sum(n for *_, n in plan)
    for shown, n in ((state, 120), (replace(state, p4_snr=45.0), 60)):
        light = simeyes.light(cam, eye, shown)
        add(light, at, p1_height_e(cam, eye))
        plan.append((light, shown, n))
    pictures = [simeyes.expose(cam, light, rng) for light, _, n in plan for _ in range(n)]
    truths = [t for _, s, n in plan for t in [simeyes.truth(cam, eye, s)] * n]
    return {name: [off[skip:] for off in off_by(program, pictures, truths)] for name, program in programs.items()}


def many(kind: str, programs, runs, pool) -> dict:
    got, out = pool.map(partial(_one_eye, kind, programs), range(5 * runs), chunksize=1), {}
    for name in programs:
        fine, coarse = (np.array([one[name][k] for one in got]) for k in (0, 1))
        out[name] = {"eyes": len(got), "eyes_with_a_wrong_coarse": int((coarse > 1).any(1).sum()), "eyes_with_a_wrong_fine": int((fine > 0.33).any(1).sum()),
                     "p4_hidden": tell(fine[:, :120].ravel(), coarse[:, :120].ravel()), "p4_seen": tell(fine[:, 120:].ravel(), coarse[:, 120:].ravel())}
    return out


def near(programs, runs, pool) -> dict:
    cam, eye, rng, out = camera(300, 280), Eye(), np.random.default_rng(1), {}
    truth = simeyes.truth(cam, eye, OPEN)
    for part in (1.0, 0.3, 0.1, 0.03, 0.01):
        for apart in (0.03, 0.06, 0.08, 0.10, 0.12, 0.15, 0.20, 0.30):
            got = {name: [] for name in programs}
            for turn in (0, 45, 90, 200):
                light = simeyes.light(cam, eye, OPEN)
                add(light, beside(truth.p1, apart, math.radians(turn)), part * p1_height_e(cam, eye))
                pictures = [simeyes.expose(cam, light, rng) for _ in range(25)]
                for name, program in programs.items():
                    got[name].append(off_by(program, pictures, [truth] * 25))
            out |= {f"{part:g} of P1, {apart:.2f} mm, {name}": tell(*np.concatenate(offs, 1)) for name, offs in got.items()}
    return out


def three(programs, runs, pool) -> dict:
    cam, eye, out = camera(380, 340), Eye(), {}
    for shared, far, snr, before in ((0.18, 0.4, 45.0, 60), (0.18, 0.8, 45.0, 60), (0.18, 0.4, 0.0, 60), (0.18, 0.8, 0.0, 60), (0.18, 0.4, 45.0, 0),
                                     (0.18, 0.8, 0.0, 0), (0.25, 0.8, 0.0, 60)):
        state, got = replace(OPEN, p4_snr=snr), {name: [] for name in programs}
        truth, seen = simeyes.truth(cam, eye, state), simeyes.light(cam, eye, state)
        for run in range(runs):
            rng = np.random.default_rng([17, run])
            turn = rng.uniform(0, 2 * math.pi)
            light = seen.copy()
            add(light, beside(truth.p1, shared, turn + 2), p1_height_e(cam, eye))
            add(light, beside(truth.p1, far, turn), p1_height_e(cam, eye))
            pictures = [simeyes.expose(cam, one, rng) for one in [seen] * before + [light] * 60]
            for name, program in programs.items():
                got[name].append([off[before:] for off in off_by(program, pictures, [truth] * len(pictures))])
        out |= {f"{shared:g} and {far:g} mm, P4 {snr:g}, {before} pictures before, {name}": tell(*np.concatenate(offs, 1)) for name, offs in got.items()}
    return out


def dim(programs, runs, pool) -> dict:
    cam, eye, rng, out = camera(300, 280), Eye(), np.random.default_rng(2), {}
    for snr in (45.0, 0.0):
        state = replace(OPEN, p4_snr=snr)
        truth, seen = simeyes.truth(cam, eye, state), simeyes.light(cam, eye, state)
        for peak in (100, 140, 200, 400, 1500):
            for apart in (0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.7, 1.0):
                got = {name: [] for name in programs}
                for turn in (10, 100, 190, 280):
                    light = simeyes.light(cam, replace(eye, p1_over_p4=0.0), state)
                    add(light, beside(truth.p1, apart, math.radians(turn)), peak / cam.dn_per_e)
                    pictures = [simeyes.expose(cam, one, rng) for one in [seen] * 20 + [light] * 30]
                    for name, program in programs.items():
                        got[name].append([off[20:] for off in off_by(program, pictures, [truth] * 50)])
                out |= {f"P4 {snr:g}, peak {peak} DN, {apart:g} mm, {name}": tell(*np.concatenate(offs, 1)) for name, offs in got.items()}
    return out


# ------------------------------------------------------------------------------------- looking about


def _as_exposed(cam, eye, state, before, exposed: float = 0.95 / 2):
    """The light of one picture of an eye on its way from where it was a picture ago."""
    move = state.az_deg - before.az_deg, state.el_deg - before.el_deg
    if math.hypot(*move) * RATE <= 60:
        return simeyes.light(cam, eye, state)
    parts = ((np.arange(9) + 0.5) / 9 - 0.5) * exposed
    return sum(simeyes.light(cam, eye, replace(state, az_deg=state.az_deg + t * move[0], el_deg=state.el_deg + t * move[1])) for t in parts) / 9


def _natural(what: tuple[str, str], programs: dict, seed: int):
    (glint, p4), rng = what, np.random.default_rng([7, seed, *map(ord, "".join(what))])
    cam, eye = camera(380, 340), Eye(texture_seed=seed % 5)
    trace = simmotion.trace(2.4, RATE, rng)
    n = len(trace)
    shown = np.full(n, p4 == "always")
    if p4 == "at times":
        k, on = 0, bool(rng.integers(2))
        while k < n:
            stay = max(1, int(rng.exponential(0.5) * RATE))
            shown[k : k + stay] = on
            k, on = k + stay, not on
    snr, size = float(rng.choice([12, 24, 45, 90])), rng.uniform(3, 6.5)
    trace = [replace(s, pupil_mm=size, p4_snr=snr if on else 0.0) for s, on in zip(trace, shown, strict=True)]
    apart, turn = rng.uniform(0.3, 1.5), rng.uniform(0, 2 * math.pi)
    begins = {"start": 0, "later": int(rng.uniform(0.5, 1.8) * RATE), "none": n}[glint]
    pictures, truths = [], []
    for k, state in enumerate(trace):
        light, truth = _as_exposed(cam, eye, state, trace[max(k - 1, 0)]), simeyes.truth(cam, eye, state)
        at = beside(truth.p1, apart, turn)
        if k >= begins and between_lids(cam, eye, state, at):
            add(light, at, p1_height_e(cam, eye))
        pictures.append(simeyes.expose(cam, light, rng))
        truths.append(truth)
    return {name: off_by(program, pictures, truths) for name, program in programs.items()}


def natural(programs, runs, pool) -> dict:
    out = {}
    for glint in ("start", "later", "none"):
        for p4 in ("at times", "never", "always"):
            got = pool.map(partial(_natural, (glint, p4), programs), range(runs), chunksize=1)
            for name in programs:
                offs = [one[name] for one in got]
                out[f"second spot: {glint}, P4: {p4}, {name}"] = {
                    "eyes": runs, "eyes_with_a_wrong_coarse": sum(bool((c > 1).any()) for _, c in offs),
                    "eyes_with_a_wrong_fine": sum(bool((f > 0.33).any()) for f, _ in offs)} | tell(*np.concatenate(offs, 1))
    return out


def _jump(programs: dict, seed: int):
    rng, cam, eye = np.random.default_rng([13, seed]), camera(480, 400), Eye(texture_seed=seed % 5)
    big, turn = (1, 2, 4, 8, 16)[seed % 5], rng.uniform(0, 2 * math.pi)
    peak = 100 + 700 * (1 - math.exp(-big / 4))  # degrees a second: fast ones, up to near the limit of believable speed
    long_s = 1.875 * big / peak  # a minimum-jerk path
    n = math.ceil(long_s * RATE) + 11
    s = np.clip((np.arange(n) - 5 + rng.uniform()) / RATE / long_s, 0, 1)
    way = big * (s**3 * (10 - 15 * s + 6 * s**2) - 0.5)
    states = [State(w * math.cos(turn), w * math.sin(turn), 5.0, 3.8, -4.2) for w in way.tolist()]
    pictures = [simeyes.expose(cam, _as_exposed(cam, eye, a, b), rng) for a, b in zip(states, states[:1] + states[:-1], strict=True)]
    truths, moving = [simeyes.truth(cam, eye, a) for a in states], (s > 0) & (s < 1)
    return {name: [off[moving] for off in off_by(program, pictures, truths)] for name, program in programs.items()}


def saccades(programs, runs, pool) -> dict:
    got = pool.map(partial(_jump, programs), range(5 * runs), chunksize=4)
    return {name: {"jumps": len(got)} | tell(*(np.concatenate([one[name][k] for one in got]) for k in (0, 1))) for name in programs}


CASES = {"first": first, "start": partial(many, "start"), "blink": partial(many, "blink"), "still": partial(many, "still"),
         "near": near, "three": three, "dim": dim, "natural": natural, "saccades": saccades}


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--program", action="append", help="NAME=PATH of an xeyes-find; more than one are compared")
    parser.add_argument("--only", default=",".join(CASES))
    parser.add_argument("--runs", type=int, default=20)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args(argv)
    programs = dict(one.split("=", 1) for one in args.program or [f"this={ROOT / 'build' / 'xeyes-find'}"])
    answer = {}
    with Pool(args.jobs) as pool:
        for name in args.only.split(","):
            answer[name] = CASES[name](programs, args.runs, pool)
            for what, numbers in answer[name].items():
                print(f"{name}: {what}: {json.dumps(numbers)}", flush=True)
    if args.out:
        args.out.write_text(json.dumps(answer, indent=1) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
