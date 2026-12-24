"""Suggested settings on ten simulated eyes, through `xgaze-find --suggest`: the same C++ as the console's `suggest`.

Each eye has its own pupil, its own P4 (where it lies, how bright it is) and its own looks, and starts with the settings
every new animal starts with. What is suggested from five seconds of it is then tried on images it has not seen.
"""

from __future__ import annotations

import math
import subprocess
import tomllib
from dataclasses import fields, replace

import numpy as np
import pytest
from pictures import both, camera, look, program

from wl_xgaze import finder, simeyes, validity
from wl_xgaze.live import Mark
from wl_xgaze.simeyes import Eye, State

CAMERA = camera(440, 400)
PER_SECOND = 25  # what the program looks at, of 500 or 1000 that come
SHUT = 8  # images of a blink, among the 125

#: Pupil mm, P4's SNR: the brief's ranges, each end of both, small pupils with dim reflections among them.
EYES = [(2.0, 20), (2.6, 90), (3.1, 28), (3.7, 67), (4.2, 36), (4.8, 82), (5.3, 20), (5.9, 59), (6.4, 44), (7.0, 90)]


def an_eye(number: int) -> Eye:
    """Its P4 lies 0.35 to 0.5 mm from where the starting settings look for it, as after another lamp, camera or lens
    (ASSUMED; the design gives no spread), and still behind its own pupil."""
    rng = np.random.default_rng([10, number])
    base = Eye.macaque() if number % 2 else Eye()
    while True:
        far, way = rng.uniform(0.35, 0.5), rng.uniform(0, 2 * math.pi)
        eye = replace(
            base,
            p4_from_pupil_mm=(base.p4_from_pupil_mm[0] + far * math.cos(way), base.p4_from_pupil_mm[1] + far * math.sin(way)),
            p1_from_pupil_mm=tuple(at + rng.uniform(-0.15, 0.15) for at in base.p1_from_pupil_mm),
            p4_sigma_um=rng.uniform(28, 38), iris_level_e=rng.uniform(650, 900), texture_seed=number,
        )
        if seen(eye, State(0, 0, EYES[number][0], 3.6, -4.0)):
            return eye


def seen(eye: Eye, state: State) -> bool:
    """P4 inside the pupil by more than the 0.15 mm it must be, and clear of P1. Elsewhere it is cut by the pupil's edge or
    drowned by P1 (pitfall P20), and no settings may believe it."""
    smaller = replace(state, pupil_mm=state.pupil_mm - 2 * 0.25)
    truth = simeyes.truth(CAMERA, eye, smaller)
    return truth.p1_visible and truth.p4_visible and math.dist(truth.p4, truth.p1) * CAMERA.um_per_px / 1000 > 0.5


def images(number: int, count: int, seed: int, shut: int = 0) -> list[np.ndarray]:
    """Looks within 10 degrees across and 8 up and down, a new one every 8 images, with a pupil that breathes. The eye holds
    still for 4 images; each has its own noise."""
    eye, (pupil, snr) = an_eye(number), EYES[number]
    rng = np.random.default_rng([seed, number])
    out, gaze = [], (0.0, 0.0)
    for k in range(count):
        size = pupil + 0.05 * math.sin(k // 4 / 3)
        while k % 8 == 0:
            gaze = tuple(rng.uniform(-1, 1, 2) * (10, 8))
            if seen(eye, State(*gaze, size, 3.6, -4.0)):
                break
        if k % 4 == 0:
            upper, lower = (-3.9, -4.0) if 60 <= k < 60 + shut else (3.6, -4.0)
            state = State(gaze[0] + rng.normal(0, 0.05), gaze[1] + rng.normal(0, 0.05), size, upper, lower, p4_snr=snr)
            light = simeyes.light(CAMERA, eye, state)
        out.append(simeyes.expose(CAMERA, light, rng))
    return out


def suggest(pictures: list[np.ndarray], folder) -> tuple[finder.Settings, validity.Limits, str]:
    high, wide = pictures[0].shape
    run = subprocess.run(
        [program("xgaze-find"), "--width", str(wide), "--height", str(high), "--um-per-px", repr(CAMERA.um_per_px),
         "--rate-hz", str(PER_SECOND), "--suggest"],
        input=b"".join(p.tobytes() for p in pictures), capture_output=True, check=True)
    text = run.stdout.decode()
    values = {name: tuple(value) if isinstance(value, list) else value for name, value in tomllib.loads(text).items()}

    def of(kind):
        return kind(**{f.name: values[f.name] for f in fields(kind)})

    return of(finder.Settings), of(validity.Limits), text


def good(pictures, settings, limits, folder, engine="cpp") -> float:
    """Percent of these, all of an open eye, with both signals good."""
    _, judged = look(pictures, engine, rate_hz=PER_SECOND, settings=settings, limits=limits, tmp=folder)
    return 100 * np.mean([j.fine_mark == Mark.GOOD and j.coarse_mark == Mark.GOOD for j in judged])


@pytest.mark.parametrize("number", range(len(EYES)))
def test_suggested_settings_find_the_eye(number, tmp_path):
    settings, limits, text = suggest(images(number, 125, seed=1, shut=SHUT), tmp_path)
    fresh = images(number, 100, seed=2)
    before = good(fresh, finder.Settings(), validity.Limits(), tmp_path)
    after = good(fresh, settings, limits, tmp_path)
    print(f"eye {number}: pupil {EYES[number][0]} mm, P4 at {EYES[number][1]}: {before:.0f}% good before, {after:.0f}% after\n{text}")
    assert after >= 98
    assert after >= before
