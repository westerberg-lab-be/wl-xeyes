#!/usr/bin/env python3
"""The behavioral comparison's cases, measured on simulated eyes by the numpy finder and judge.

    python tools/measure_comparison.py [--only c2,blur] [--out FILE.json]

Each case is drawn the same way every time (fixed seeds), so the same code gives the same numbers on any machine. Run it
on the code before a fix and after it: the record `docs/measurements/simulation/2026-12-21-comparison-fixes.md` holds
both. **Simulated eyes only: no number here is a measurement of a rig.** The numpy finder is the judge; the C++ one is
held to it picture by picture by `tests/test_agreement.py`.

- **c2** (XY-090): P4 missing (or 4 noises, too dim), one bright pixel 5 to 100 noises high, 0.1 to 0.25 mm from where P4
  should be. How often fine is good, which it never should be; and, beside it, how often a real P4 is still good.
- **a1** (XY-091): a dark place beside the eye: a black corner of the image 4.2 mm square (an occluder), a black band
  over the lower part of it, and a disc as dark as the pupil and as large as one, 1 mm beyond its edge, all there from
  the first image; and the disc with a glint of its own as bright as P1, from the fifth. The eye drifts and jumps; how
  many images give the pupil where it is, elsewhere, or not at all.
- **b2** (XY-037): P1 as the lamp die's image, a square 68 um wide (16.7 mrad, design §3.2, at the traced cornea's 4.07
  mm a radian), blurred and saturated, moved across a pixel in steps of 0.05: the worst mean error over 20 places, in px
  and in arcmin of P1 - P4 for the simulated person (0.144 mm a degree).
- **d1** (XY-020): the upper lid resting over 30, 35 and 40% of the pupil's edge, P1 and P4 in plain view below it, for
  a second at 1000/s. How much of the fine signal is kept, and how far off it is.
- **d1b** (XY-020): real blinks, the other way round: every blink of five simulated minutes at 500/s, each with 0.2 s of open
  eye before it and 0.15 s after. How many images of them give a fine signal under a lid that is not open; none may with the
  pupil's middle covered; and how far off that signal is.

The comparison's second list, of weaknesses A1 to A8 (its A1 is not the case a1 above), by what each is about:

- **blur** (A1): the eye turning at an even speed while the image is exposed, so that P1 is drawn over 0 to 0.12 mm and P4 over
  2.6 times that; in four directions, each image just after one in which the eye was 0.6 of the streak behind. How often each signal is good, and P1's and P4's worst distance from
  where they were at the exposure's middle.
- **dim** (A2): P1's peak from 120 to 7200 DN, of 255, each image alone; P1 growing dimmer by a tenth from image to image, with
  P4 and without, and the dimmest at which it was still good; and P1 hidden with P4 in view, where no P1 may be given.
- **two** (A3): a second spot just like P1, 0.2 to 1 mm beside it, from the first image on: 500 images with no P4, then 100 with P4. How
  many give a coarse signal, from which image, and how many of the last 100 give the true P1.
- **split** (A7): P4 as two peaks, 1 to 2 of its widths apart (one is 0.032 mm), the second as high as the first, half or a third: how
  many of 40 images give a good fine signal, and how far it is from the first peak's. 0 widths is an ordinary P4.
- **focus** (A4): the same eye with more and more blur: how wide P1 and P4 are, how many images are good, and whether the console's rule
  (src/watch.hpp) warns.
- **slide** (A5): how far the eye's place in the image, with gaze taken out as `src/track.cpp` does, is from where it was, for an eye that
  looks 10 degrees each way, that slides, and that does both.
- **size** (A6): how far off joined gaze is, degrees, at the end of 3 s on coarse alone in which the pupil grows to 6 mm, told its size or
  not, after a minute with both signals in which it varied by 0.1 to 0.4 mm (SD).
- **gap** (A8): after 0.2 s without P1 one value 1 mm off and then true ones: whether the wrong one is called good, and how many true ones
  are refused before the first good one; and the same with no wrong one.
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from dataclasses import replace
from pathlib import Path

import numpy as np

from wl_xeyes import cameras, finder, join, simeyes, simmotion, validity
from wl_xeyes.live import Mark
from wl_xeyes.simeyes import Eye, State
from wl_xeyes.validity import Limits

ROOT = Path(__file__).resolve().parent.parent
EXAMPLE = cameras.load(ROOT / "cameras" / "example.toml")
UM = EXAMPLE.um_per_px
ARCMIN_PER_PX = UM / 1000 / Eye().gain_mm_per_deg * 60


def camera(width: int, height: int):
    return replace(EXAMPLE, width_px=width, height_px=height)


def judged(pictures, rate_hz: float = 1000.0, alone: bool = False):
    """Found and judged, in order, as one eye's; `alone`, each as the first ever seen."""
    judge, before, out = validity.Judge(validity.Limits(), rate_hz), None, []
    for pulse, picture in enumerate(pictures):
        if alone:
            judge, before = validity.Judge(validity.Limits(), rate_hz), None
        before = finder.find(picture, UM, finder.Settings(), before, judge.p1_held(pulse))
        out.append((before, judge.judge(before, UM, pulse)))
    return out


# ------------------------------------------------------------------------------------- c2


def c2(n: int = 300) -> dict:
    rng = np.random.default_rng(90)
    cam, eye = camera(220, 220), Eye()
    noise_dn = simeyes.pupil_noise_e(cam, eye) * cam.dn_per_e
    near, far = (mm * 1000 / UM for mm in (0.1, 0.25))
    pictures = []
    for k in range(n):
        state = State(*rng.uniform(-3, 3, 2), pupil_mm=4.0, lid_upper_mm=5.0, lid_lower_mm=-5.0, p4_snr=(0.0, 4.0)[k % 2])
        picture, truth = simeyes.render(cam, eye, state, rng)
        out, turn = rng.uniform(near, far), rng.uniform(0, 2 * math.pi)
        x, y = round(truth.p4[0] + out * math.cos(turn)), round(truth.p4[1] + out * math.sin(turn))
        picture[y, x] = min(255, int(picture[y, x]) + round(rng.uniform(5, 100) * noise_dn))
        pictures.append(picture)
    spikes = judged(pictures, alone=True)
    real = {}
    for snr in (8.0, 10.0, 24.0, 45.0):
        shots = [simeyes.render(cam, eye, State(*rng.uniform(-3, 3, 2), pupil_mm=4.0, lid_upper_mm=5.0, lid_lower_mm=-5.0,
                                                 p4_snr=snr), rng)[0] for _ in range(n // 3)]
        real[f"{snr:g}"] = sum(e.fine_mark == Mark.GOOD for _, e in judged(shots, alone=True)) / len(shots)
    return {"spike_images": n, "spike_fine_good": sum(e.fine_mark == Mark.GOOD for _, e in spikes),
            "real_p4_fine_good_share_by_snr": real}


# ------------------------------------------------------------------------------------- a1


def _darken(light: np.ndarray, where: np.ndarray, level_e: float) -> np.ndarray:
    out = light.copy()
    out[where] = level_e
    return out


def a1(frames: int = 60) -> dict:
    cam, eye = camera(400, 340), Eye()
    y, x = np.mgrid[0 : cam.height_px, 0 : cam.width_px]
    px = 1000 / UM
    results = {}
    for name, level_e in (("corner", 0.0), ("band", 0.0), ("disc", eye.pupil_level_e), ("lit disc", eye.pupil_level_e)):
        rng = np.random.default_rng(91)
        right = right_of = wrong = lost = 0
        before = None
        judge = validity.Judge(validity.Limits(), 1000.0)
        for k in range(frames):
            az = -2.0 + 4.0 * k / frames + (1.5 if k >= frames // 2 else 0.0)  # a drift, then a jump of 1.5 degrees
            state = State(az, 0.5, pupil_mm=5.0, lid_upper_mm=3.6, lid_lower_mm=-4.0)
            truth = simeyes.truth(cam, eye, state)
            if name == "corner":
                where = (x > cam.width_px - 4.2 * px) & (y < 4.2 * px)
            elif name == "band":
                where = y > truth.pupil[1] + 4.0 * px
            elif name == "disc" or k >= 4:  # the lit disc comes while the eye is followed
                where = np.hypot(x - (truth.pupil[0] + (2.5 + 1.0 + 1.5) * px), y - truth.pupil[1]) < 1.5 * px
            else:
                where = np.zeros(x.shape, dtype=bool)
            light = _darken(simeyes.light(cam, eye, state), where, level_e)
            if name == "lit disc" and k >= 4:  # with a glint of its own, as bright as P1
                (rows, columns), bell = simeyes.spot(light.shape, truth.pupil[0] + 4.7 * px, truth.pupil[1] + 0.4 * px, 32 / UM)
                light[rows, columns] += 30 * cam.well_e * bell
            picture = simeyes.expose(cam, light, rng)
            before = finder.find(picture, UM, finder.Settings(), before, judge.p1_held(k))
            judge.judge(before, UM, k)
            if not math.isfinite(before.pupil[0]):
                lost += 1
            elif math.hypot(before.pupil[0] - truth.pupil[0], before.pupil[1] - truth.pupil[1]) <= 1.0:
                right += 1
                right_of += math.isfinite(before.p1[0])
            else:
                wrong += 1
        results[name] = {"images": frames, "pupil_right": right, "pupil_right_with_p1": right_of, "pupil_elsewhere": wrong,
                         "pupil_lost": lost}
    return results


# ------------------------------------------------------------------------------------- b2


def _square_axis(center: float, side_px: float, blur_px: float, size: int) -> np.ndarray:
    """A square's side, blurred by a bell, averaged over each pixel: per axis, exactly."""
    from math import erf, exp, pi, sqrt

    def integral(t):  # of the bell's cumulative, from far left to t
        z = t / blur_px
        return blur_px * (z * 0.5 * (1 + erf(z / sqrt(2))) + exp(-z * z / 2) / sqrt(2 * pi))

    out = np.empty(size)
    for k in range(size):
        a, b = k - 0.5 - center, k + 0.5 - center
        out[k] = (integral(b + side_px / 2) - integral(a + side_px / 2) - integral(b - side_px / 2) + integral(a - side_px / 2))
    return out / side_px


def b2(per_place: int = 12) -> dict:
    cam, eye = camera(220, 220), replace(Eye(), p1_over_p4=0.0)
    full_e = (255 - simeyes.black_dn(cam)) / cam.dn_per_e
    results = {}
    for blur_um in (8.0, 15.0, 25.0):
        for over in (3.0, 30.0):
            rng = np.random.default_rng(37)
            errors, found_at_all, tried = [], 0, 0
            for step in range(21):
                state = State(0.0, 0.0, pupil_mm=4.0, lid_upper_mm=5.0, lid_lower_mm=-5.0, p4_snr=0.0)
                truth = simeyes.truth(cam, eye, state)
                at = (round(truth.p1[0]) + step / 20, round(truth.p1[1]) + step / 40)
                square = np.outer(_square_axis(at[1], 68.0 / UM, blur_um / UM, cam.height_px),
                                  _square_axis(at[0], 68.0 / UM, blur_um / UM, cam.width_px))
                light = simeyes.light(cam, eye, state) + over * full_e * square / square.max()
                misses = []
                for _ in range(per_place):
                    found = finder.find(simeyes.expose(cam, light, rng), UM, finder.Settings())
                    tried += 1
                    if math.isfinite(found.p1[0]):
                        found_at_all += 1
                        misses.append((found.p1[0] - at[0], found.p1[1] - at[1]))
                if misses:
                    errors.append(np.mean(misses, 0))
            worst = float(np.max(np.abs(errors))) if errors else math.nan
            results[f"blur {blur_um:g} um, {over:g} x full"] = {
                "p1_found_share": round(found_at_all / tried, 4),
                "worst_mean_error_px": round(worst, 4), "worst_mean_error_arcmin": round(worst * ARCMIN_PER_PX, 2),
            }
    return results


# ------------------------------------------------------------------------------------- d1


def d1(seconds: float = 1.0) -> dict:
    cam, eye = camera(400, 340), Eye()
    results = {}
    for part in (0.30, 0.35, 0.40):
        rng = np.random.default_rng(20)
        # The pupil's half height as the camera sees it, from how much of it a lid 1 mm up covers; and the lid that hides
        # `part` of its edge, as the judge counts it.
        half = 1.0 / (1 - 2 * simeyes.covered(cam, eye, State(0.0, 0.0, 5.0, 1.0, -4.0)))
        lid = half * math.cos(part * math.pi)
        states = [State(0.0, 0.0, 5.0, 3.6 - (3.6 - lid) * min(1.0, k / 400), -4.0) for k in range(400)]  # 0.4 s down: no blink
        states += [State(0.0, 0.0, 5.0, lid, -4.0)] * round(1000 * seconds)
        out = judged((simeyes.render(cam, eye, s, rng)[0] for s in states))
        resting = out[400:]
        truth = simeyes.truth(cam, eye, states[-1])
        fine = np.array([e.fine for _, e in resting if e.fine_mark == Mark.GOOD])
        true_fine = np.subtract(truth.p1, truth.p4)
        results[f"{part:.2f}"] = {
            "images": len(resting),
            "fine_good_share": round(len(fine) / len(resting), 4),
            "coarse_marks": sorted({int(e.coarse_mark) for _, e in resting}),
            "fine_mean_error_px": None if not len(fine) else [round(float(v), 4) for v in fine.mean(0) - true_fine],
            "fine_sd_px": None if not len(fine) else [round(float(v), 4) for v in fine.std(0)],
        }
    return results


def d1b(seconds: float = 300.0, rate_hz: float = 500.0) -> dict:
    cam, eye, rng = camera(400, 340), Eye(), np.random.default_rng(21)
    trace = simmotion.trace(seconds, rate_hz, rng)
    down = np.array([s.lid_upper_mm for s in trace]) < simmotion.LID_UPPER_MM - 1e-9
    starts = np.flatnonzero(down & ~np.r_[False, down[:-1]])
    ends = np.flatnonzero(down & ~np.r_[down[1:], False])
    before, after = round(0.2 * rate_hz), round(0.15 * rate_hz)
    blinks = images = middle_covered = good_covered = 0
    each, off, open_off = [], [], []
    for start, end in zip(starts.tolist(), ends.tolist(), strict=True):
        if start < before or end + after >= len(trace):
            continue
        states = trace[start - before : end + after]
        blinks += 1
        kept = 0
        for k, (s, (_, e)) in enumerate(zip(states, judged((simeyes.render(cam, eye, s, rng)[0] for s in states), rate_hz), strict=True)):
            truth = simeyes.truth(cam, eye, s)
            error = np.subtract(e.fine, np.subtract(truth.p1, truth.p4))
            if not before <= k < before + end - start + 1:
                if e.fine_mark == Mark.GOOD:
                    open_off.append(error)
                continue
            images += 1
            covered = s.lid_upper_mm <= 0
            middle_covered += covered
            if e.fine_mark == Mark.GOOD:
                good_covered += covered
                if e.coarse_mark == Mark.PUPIL_LOST:
                    kept += 1
                    off.append(error)
        each.append(kept)
    return {
        "blinks": blinks, "images_lid_moving_or_down": images, "pupil_middle_covered": middle_covered,
        "fine_good_with_middle_covered": good_covered, "kept_fine_under_the_lid": sum(each), "most_in_one_blink": max(each),
        "their_error_sd_px": None if not off else [round(float(v), 4) for v in np.std(off, 0)],
        "their_worst_error_px": None if not off else round(float(np.abs(off).max()), 4),
        "open_eye_error_sd_px": [round(float(v), 4) for v in np.std(open_off, 0)],
    }


def blur(each: int = 20) -> dict:
    cam, eye, rng = camera(300, 280), Eye(), np.random.default_rng(30)
    results = {}
    for p1_mm in (0.0, 0.03, 0.06, 0.08, 0.10, 0.12):
        for snr in (24.0, 45.0):
            coarse = fine = 0
            p1_off, p4_off = [0.0], [0.0]
            for way in range(0, 180, 45):
                over, state = p1_mm / 0.091, State(0.3, 0.2, 5.0, 3.6, -4.0, p4_snr=snr)
                parts = [(k + 0.5) / 25 - 0.5 for k in range(25)]
                light = sum(simeyes.light(cam, eye, replace(
                    state, az_deg=state.az_deg + t * over * math.cos(math.radians(way)),
                    el_deg=state.el_deg + t * over * math.sin(math.radians(way)))) for t in parts) / 25
                truth = simeyes.truth(cam, eye, state)
                # Each just after an image in which the eye was on its way here: by 0.6 of the streak, for a streak is only one if P1 moved.
                was = simeyes.light(cam, eye, replace(state, az_deg=state.az_deg - 0.6 * over * math.cos(math.radians(way)),
                                                      el_deg=state.el_deg - 0.6 * over * math.sin(math.radians(way))))
                for found, e in (judged([simeyes.expose(cam, one, rng) for one in (was, light)], 500.0)[1] for _ in range(each)):
                    if e.coarse_mark == Mark.GOOD:
                        coarse += 1
                        p1_off.append(math.dist(found.p1, truth.p1))
                    if e.fine_mark == Mark.GOOD:
                        fine += 1
                        p4_off.append(math.dist(found.p4, truth.p4))
            results[f"p1_{p1_mm:.2f}mm_snr{snr:.0f}"] = {
                "images": 4 * each, "coarse_good": coarse, "fine_good": fine,
                "p1_worst_px": round(max(p1_off), 3), "p4_worst_px": round(max(p4_off), 3)}
    return results


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--only", default=",".join(CASES))
    parser.add_argument("--out", type=Path)
    args = parser.parse_args(argv)
    answer = {}
    for name in args.only.split(","):
        answer[name] = CASES[name]()
        print(name, json.dumps(answer[name]), flush=True)
    if args.out:
        args.out.write_text(json.dumps(answer, indent=1) + "\n", encoding="utf-8")
    return 0


def _p1_at(cam, eye: Eye, state: State, peak_dn: float) -> np.ndarray:
    light, truth = simeyes.light(cam, replace(eye, p1_over_p4=0.0), state), simeyes.truth(cam, eye, state)
    (rows, columns), spot = simeyes.spot(light.shape, *truth.p1, eye.p1_sigma_um / cam.um_per_px)
    under = light[round(truth.p1[1]), round(truth.p1[0])] * cam.dn_per_e + simeyes.black_dn(cam)
    light[rows, columns] += (peak_dn - under) / cam.dn_per_e * spot / spot.max()
    return light


def dim(each: int = 40) -> dict:
    cam, eye, rng = camera(300, 280), Eye(), np.random.default_rng(31)
    state, results = State(0.0, 0.0, 5.0, 3.6, -4.0), {}
    truth = simeyes.truth(cam, eye, state)
    for peak in (120, 140, 160, 200, 255, 300, 400, 700, 7200):
        light = _p1_at(cam, eye, state, peak)
        out = judged((simeyes.expose(cam, light, rng) for _ in range(each)), alone=True)
        off = [math.dist(f.p1, truth.p1) for f, e in out if e.coarse_mark == Mark.GOOD]
        results[f"peak_{peak}"] = {"images": each, "coarse_good": len(off), "fine_good": sum(e.fine_mark == Mark.GOOD for _, e in out),
                                   "p1_worst_px": round(max(off, default=0.0), 3)}
    for snr in (45.0, 0.0):  # P1 dims from image to image, with P4 and without
        fading = [7200 * 0.9**k for k in range(40)]
        out = judged(simeyes.expose(cam, _p1_at(cam, eye, replace(state, p4_snr=snr), max(p, 45.0)), rng) for p in fading)
        results[f"fading_snr{snr:.0f}_dimmest_peak_good"] = round(min(p for p, (_, e) in zip(fading, out, strict=True) if e.coarse_mark == Mark.GOOD))
    hidden = []  # P1 hidden, P4 in view: just after an image that shows both, and again
    for k in range(5 * each):
        s = State(rng.uniform(-10, 10), rng.uniform(-8, 8), rng.uniform(2, 7), 3.6, -4.0, p4_snr=float(rng.choice([12, 45, 90, 180])))
        one = replace(eye, texture_seed=k % 20)
        shown = [simeyes.render(cam_all, o, s, rng)[0] for cam_all in (camera(440, 400),) for o in (one, *[replace(one, p1_over_p4=0.0)] * 2)]
        hidden += [e.coarse_mark == Mark.GOOD for _, e in judged(shown)[1:]]
    results["p1_hidden_p4_seen"] = {"images": len(hidden), "coarse_good": sum(hidden)}
    return results


def two(seconds: float = 1.0) -> dict:
    cam, eye, results = camera(300, 280), Eye(), {}
    still = State(0.0, 0.0, 5.0, 3.6, -4.0, p4_snr=0.0)
    truth, per_p1 = simeyes.truth(cam, eye, still), eye.p1_over_p4 * 45 * simeyes.pupil_noise_e(cam, eye)
    for apart in (0.2, 0.4, 0.7, 1.0):
        rng = np.random.default_rng(32)
        lights = []
        for state in (still, replace(still, p4_snr=45.0)):
            light = simeyes.light(cam, eye, state)
            (rows, columns), spot = simeyes.spot(light.shape, truth.p1[0] - apart * 1000 / cam.um_per_px, truth.p1[1], eye.p1_sigma_um / cam.um_per_px)
            light[rows, columns] += per_p1 * spot
            lights.append(light)
        hidden = round(500 * seconds)
        out = judged((simeyes.expose(cam, lights[k >= hidden], rng) for k in range(hidden + 100)), 500.0)
        good = [e.coarse_mark == Mark.GOOD for _, e in out]
        results[f"{apart:.1f}mm"] = {
            "images_without_p4": hidden, "coarse_good": sum(good[:hidden]), "first_good": good.index(True) if any(good) else None,
            "images_then_with_p4": 100, "the_true_p1_good": sum(g and math.dist(f.p1, truth.p1) < 1 for g, (f, _) in zip(good[hidden:], out[hidden:], strict=True))}
    return results


def split(images: int = 40) -> dict:
    cam, eye, results = camera(300, 280), Eye(), {}
    state = State(0.2, 0.1, 5.0, 3.6, -4.0)
    truth, sigma = simeyes.truth(cam, eye, state), eye.p4_sigma_um / cam.um_per_px
    for apart, part in ((0.0, 0.0), (1.0, 1.0), (1.25, 1.0), (1.5, 1.0), (1.5, 0.5), (2.0, 1.0), (2.0, 0.5), (2.0, 1 / 3)):
        rng = np.random.default_rng(71)
        light = simeyes.light(cam, eye, state)
        (rows, columns), spot = simeyes.spot(light.shape, truth.p4[0] + apart * sigma, truth.p4[1], sigma)
        light[rows, columns] += part * state.p4_snr * simeyes.pupil_noise_e(cam, eye) * spot
        out = judged((simeyes.expose(cam, light, rng) for _ in range(images)), 500.0)
        off = [math.dist(e.fine, np.subtract(truth.p1, truth.p4)) * ARCMIN_PER_PX for _, e in out if e.fine_mark == Mark.GOOD]
        results[f"{apart:g}widths_{part:.2f}high"] = {
            "images": images, "fine_good": len(off), "arcmin_off_the_first_peak": round(float(np.median(off)), 1) if off else None}
    return results


def _wide(found, k: int) -> float:
    sigma, smear = ((found.p1_sigma_px, found.p1_smear_px), (found.p4_sigma_px, found.p4_smear_px))[k]
    return math.sqrt(max(sigma**2 - smear**2 / 24, 0.0)) * UM / 1000


def focus(images: int = 100) -> dict:
    cam, results, usual = camera(300, 280), {}, None
    for blur_um in (0, 10, 15, 20, 25, 30, 35, 40, 50):
        rng, soft = np.random.default_rng(41), Eye()
        soft = replace(soft, p1_sigma_um=math.hypot(soft.p1_sigma_um, blur_um), p4_sigma_um=math.hypot(soft.p4_sigma_um, blur_um))
        # The same light over a wider spot: P4 is dimmer by as much as it is larger.
        state = State(0.2, 0.1, 5.0, 3.6, -4.0, p4_snr=45.0 * (Eye().p4_sigma_um / soft.p4_sigma_um) ** 2)
        light = simeyes.light(cam, soft, state)
        out = judged((simeyes.expose(cam, light, rng) for _ in range(images)), 500.0)
        wide = [float(np.nanmean([_wide(f, k) for f, _ in out])) for k in (0, 1)]
        usual = usual or wide
        results[f"{blur_um}um"] = {
            "images": images, "p1_wide_mm": round(wide[0], 4), "p4_wide_mm": round(wide[1], 4),
            "fine_good": sum(e.fine_mark == Mark.GOOD for _, e in out), "coarse_good": sum(e.coarse_mark == Mark.GOOD for _, e in out),
            # src/watch.hpp's rule: half of the way from what is usual to the limit.
            "warned": any(is_ - was >= 0.5 * (most - was) for is_, was, most in zip(wide, usual, (Limits().p1_widest_mm, Limits().p4_widest_mm), strict=True))}
    return results


def slide(images: int = 20) -> dict:
    cam, results = camera(500, 400), {}
    eye = Eye()

    def place(az: float, el: float, across_mm: float) -> tuple[np.ndarray, int]:
        rng = np.random.default_rng(51)
        light = np.roll(simeyes.light(cam, eye, State(az, el, 5.0, 4.6, -5.0)), round(across_mm * 1000 / UM), 1)
        out = [f for f, e in judged((simeyes.expose(cam, light, rng) for _ in range(images)), 500.0) if e.coarse_mark == Mark.GOOD]
        return np.mean([np.array(f.p1) + 1.02 * np.subtract(f.p1, f.pupil) for f in out], 0) * UM / 1000, len(out)

    home, _ = place(0.0, 0.0, 0.0)
    for name, (az, el, across) in {"looks_10_right": (10, 0, 0), "looks_10_left": (-10, 0, 0), "looks_10_up": (0, 10, 0), "looks_10_down": (0, -10, 0),
                                   "slid_0.5mm": (0, 0, 0.51), "slid_1mm": (0, 0, 1.02), "slid_3mm": (0, 0, 3.0), "slid_1mm_looks_10_right": (10, 0, 1.02)}.items():
        at, good = place(az, el, across)
        results[name] = {"images": images, "good": good, "moved_mm": [round(float(v), 3) for v in at - home]}
    return results


def size(rate: int = 500) -> dict:
    """Fine for 60 s while the pupil goes on as pupils do, then P4 gone while it grows from 3 to 6 mm in 3 s: gaze from the joiner."""
    results = {}
    for name, per_mm in (("average_person", 0.56), ("worst_of_ten", 1.40), ("none", 0.0)):
        for learned_sd in (0.1, 0.2, 0.4):
            rng, off = np.random.default_rng(61), {}
            seconds = np.arange(60 * rate) / rate
            sizes = 3.0 + math.sqrt(2) * learned_sd * np.sin(2 * np.pi * seconds / 7.3)
            gaze = np.repeat(rng.uniform(-8, 8, (200, 2)), 60 * rate // 200, 0)  # a new place every 0.3 s
            for told in (False, True):
                joiner, noise = join.Joiner(), np.random.default_rng(62)
                # The two maps do not agree exactly: 1% of gaze, and coarse is noisier.
                for t, mm, at in zip(seconds, sizes, gaze, strict=True):
                    coarse = 1.01 * at + (per_mm * mm, 0.0) + noise.normal(0, 0.05, 2)
                    joiner.step(t, tuple(at + noise.normal(0, 0.0065, 2)), tuple(coarse), mm if told else None)
                for k in range(3 * rate):
                    mm = sizes[-1] + (6.0 - sizes[-1]) * (k + 1) / (3 * rate)
                    x, y, _ = joiner.step(60 + k / rate, None, tuple(1.01 * gaze[-1] + (per_mm * mm, 0.0) + noise.normal(0, 0.05, 2)), mm if told else None)
                off["corrected" if told else "as_before"] = round(math.dist((x, y), gaze[-1]), 2)
            results[f"{name}_learned_over_{learned_sd}mm"] = off | {"grew_by_mm": round(float(6 - sizes[-1]), 2)}
    return results


def gap(gap_ms: float = 200.0) -> dict:
    """What a judge is given, made up: an eye that stands still, no P1 for a while, one value 1 mm off, and the true ones again."""
    nothing, results = (math.nan, math.nan), {}
    well = finder.Found(
        pupil=(200.0, 170.0), axes_px=(167.0, 137.0), angle_rad=0.0, rays_used=64, p1=(194.6, 197.5), p1_height=7200.0, p1_sigma_px=1.33,
        p1_misfit=1.1, p4=(218.9, 156.5), p4_height=90.0, p4_sigma_px=1.07, p4_misfit=1.0, noise_dn=2.0, lid_upper_mm=3.6, lid_lower_mm=-4.0)
    off = replace(well, p1=(well.p1[0] + 1000 / UM, well.p1[1]))
    for rate in (500, 1000):
        before = [well] * rate + [replace(well, p1=nothing)] * round(gap_ms * rate / 1000)
        for name, first in (("one_wrong_value", [off]), ("none_wrong", [])):
            judge = validity.Judge(Limits(), rate)
            marks = [judge.judge(f, UM, k).fine_mark for k, f in enumerate([*before, *first, *[well] * 50])][len(before) :]
            results[f"{name}_{rate}hz"] = {
                "wrong_values_called_good": sum(m == Mark.GOOD for m in marks[: len(first)]),
                "true_images_until_good": marks[len(first) :].index(Mark.GOOD), "ms": marks[len(first) :].index(Mark.GOOD) * 1000 / rate}
    return results


CASES = {"c2": c2, "a1": a1, "b2": b2, "d1": d1, "d1b": d1b, "blur": blur, "dim": dim, "two": two, "split": split, "focus": focus, "slide": slide, "size": size, "gap": gap}

if __name__ == "__main__":
    sys.exit(main())
