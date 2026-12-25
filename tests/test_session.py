"""wl-xcon's simulated sessions through pictures, finder, program and cable (`wl_xgaze/xconsim.py`).

They need the program, built, and a checkout of wl-xcon (`conftest.py`); on CI both are there."""

from __future__ import annotations

import importlib
import math
import runpy
from dataclasses import replace

import numpy as np
import pytest
from pictures import ROOT, program

from wl_xgaze.bridge import REASON
from wl_xgaze.live import Mark

try_session = runpy.run_path(str(ROOT / "tools" / "try_session.py"))
ANIMAL = try_session["ANIMAL"]

CAMERA = ROOT / "cameras" / "example.toml"
BEST = {"accuracy": 1.0, "rt_median_s": 0.2, "early_rate": 0.0}


@pytest.fixture(scope="module")
def sim(xcon):
    return importlib.import_module("wl_xgaze.xconsim")


@pytest.fixture(scope="module")
def simeye(xcon):
    return importlib.import_module("wl_xcon.simeye")


@pytest.fixture(scope="module")
def search(xcon):
    """The reference task, and the values a trial of it is run with."""
    return try_session["search"](xcon)


@pytest.fixture(scope="module")
def seen(sim):
    """An imaged eye and its map, for what needs no session."""
    with sim.ImagedEye(CAMERA, 3, program=program("xgaze-track"), **BEST) as eye:
        mapping = sim.calibrate(eye)
        yield eye, mapping


def by_eye() -> bool:
    """Whether this wl-xcon judges each eye by itself, as it does since its calibration block."""
    return hasattr(importlib.import_module("wl_xcon.eye"), "lost")


def look(eye, x: float, y: float) -> None:
    """Look there. A rest of a second goes by in which no picture comes, and so no signal: a loss of 10 ms or more. The first value after it waits
    for the next to agree (weakness A8; the PI, 2026-12-23), wherever the eye looks. That one picture, and no other, gives wl-xcon
    a sample with both eyes lost, by our word; before its calibration block, no sample."""
    eye.look_at(x, y)
    sample = eye.poll(0.0)
    if by_eye():
        for side in (sample.left, sample.right):
            assert (side.valid, side.why, side.said_by) == (False, REASON[Mark.NOT_BELIEVABLE], "tracker")
    else:
        assert sample is None
    for side in (eye.newest.left, eye.newest.right):
        assert side.fine_mark is side.coarse_mark is Mark.NOT_BELIEVABLE


def test_looking_right_and_up_reads_right_and_up(seen):
    eye, mapping = seen
    raw = {}
    for dot in ((0.0, 0.0), (5.0, 3.0)):
        look(eye, *dot)
        samples = [eye.poll(0.0) for _ in range(10)]
        for side in ("left", "right"):
            raw[side, dot] = np.mean([getattr(s, side).dpi() for s in samples], axis=0)
            for s in samples:
                x, y = mapping.degrees(side, getattr(s, side).dpi())
                assert math.hypot(x - dot[0], y - dot[1]) < 0.1
    # Before any map, too: P1 - P4 grows as gaze goes right, and as it goes up, as the design's section 5 says.
    for side, mm_per_deg in (("left", 0.144), ("right", 0.9 * 0.144)):
        right, up = raw[side, (5.0, 3.0)] - raw[side, (0.0, 0.0)]
        assert right == pytest.approx(5 * mm_per_deg * 1000 / 30, rel=0.05), "and neither eye is the other"
        assert up > 0.5 * right * 3 / 5


def test_calibrating_leaves_the_animal_as_it_was(sim, simeye, seen):
    eye, _ = seen
    eye.look_at(1.0, -2.0)
    before = (eye._samples, eye._rng.getstate(), eye._noise.getstate())
    mapping = sim.calibrate(eye)
    assert (eye._x, eye._y) == (1.0, -2.0) and before == (eye._samples, eye._rng.getstate(), eye._noise.getstate())
    assert mapping.targets == sim.DOTS and mapping.left.n_points == mapping.right.n_points == 9
    own = simeye.MAPPING
    with pytest.raises(ZeroDivisionError), sim.through(mapping):
        assert simeye.MAPPING is mapping
        raise ZeroDivisionError
    assert simeye.MAPPING is own


@pytest.mark.parametrize("out, mark", [
    ({"lid_upper_mm": -2.5}, Mark.P1_LOST),  # shut at once, which no blink is
    ({"p4_snr": 0.0}, Mark.P4_LOST),
])
def test_one_eye_lost(xcon, seen, out, mark):
    """wl-xcon keeps the other eye; before its calibration block it had no sample then."""
    eye, mapping = seen
    look(eye, 5.0, 3.0)
    for lost, other in (("left", "right"), ("right", "left")):
        eye.change = None
        assert eye.poll(0.0) is not None
        eye.change = lambda side, state: replace(state, **out) if side == lost else state  # noqa: B023
        samples = [eye.poll(0.0) for _ in range(5)]
        eye.change = None
        assert getattr(eye.newest, lost).fine_mark is mark and getattr(eye.newest, other).fine_mark is Mark.GOOD
        # Lost for 20 ms, the eye that is back waits one image too (weakness A8), and the other eye does not.
        eye.poll(0.0)
        assert getattr(eye.newest, lost).fine_mark is Mark.NOT_BELIEVABLE and getattr(eye.newest, other).fine_mark is Mark.GOOD
        if not by_eye():
            assert samples == [None] * 5
            continue
        for sample in samples:
            assert (getattr(sample, lost).valid, getattr(sample, lost).why) == (False, REASON[mark])
            x, y = mapping.degrees(other, getattr(sample, other).dpi())
            assert math.hypot(x - 5, y - 3) < 0.1


@pytest.mark.parametrize("patient", [False, True])
def test_a_blink_in_a_fixation_is_lost_signal_not_a_jump(sim, search, patient):
    """An animal that does all it should, and blinks while it holds the fixation point. wl-xcon ends the trial as
    it does when a tracker is lost; told to forgive a loss this long, it plays the whole blink through."""
    trial, values = search
    values = {**values, "fix_hold": 1.0}
    if patient:
        trial = replace(trial, tolerances=replace(trial.tolerances, tracker_lost=1.0))
    held, blink = 0, []

    def change(side, state):
        """Down in 60 ms, the pupil covered for 38, up in 120 (`simmotion`), 200 ms into the hold."""
        nonlocal held
        if side == "left":
            held = held + 1 if math.hypot(state.az_deg, state.el_deg) < 1e-9 else 0
        ms = (held - 48) * 1000 / 240
        if not 0 <= ms <= 218 or len(blink) > 2 * 53:
            return state
        blink.append(len(played.read))
        return replace(state, lid_upper_mm=float(np.interp(ms, [0, 60, 98, 218], [3.6, -2.5, -2.5, 3.6])))

    played = sim.Played()
    with sim.ImagedEye(CAMERA, 5, program=program("xgaze-track"), **BEST) as eye:
        mapping = sim.calibrate(eye)
        eye.change = change
        with sim.through(mapping):
            sim.play(eye, trial, values, 1, played)
    away = np.hypot(*np.array(played.read).T)[blink[0]:blink[-1] + 1]
    assert not np.any(away > 1.0), "a position that is not where the eye was"
    assert played.outcomes == ["correct" if patient else "tracker_lost"]
    if patient:
        assert len(away) == 53
        assert np.isnan(away).sum() >= 10
        assert np.isfinite(np.array(played.read)[blink[-1] + 20:]).all(), "back once the eye is open"


@pytest.mark.parametrize("trials", [5, pytest.param(20, marks=pytest.mark.long)])
def test_a_whole_session_through_images(sim, simeye, search, trials):
    """The same animal twice: where it looks as wl-xcon's own simulation states it, and as our tracker measures it."""
    trial, values = search
    own = sim.play(simeye.Eye(seed=7, **ANIMAL), trial, values, trials)
    with sim.ImagedEye(CAMERA, 7, program=program("xgaze-track"), **ANIMAL) as eye:
        mapping = sim.calibrate(eye)
        with sim.through(mapping):
            seen = sim.play(eye, trial, values, trials)
    print(sim.compared(own, seen))
    assert len(own.outcomes) == len(seen.outcomes) == trials
    assert "hang" not in own.outcomes + seen.outcomes
    assert len(set(own.outcomes)) >= (2 if trials == 5 else 3), "a session of one outcome compares little"
    same = sum(a == b for a, b in zip(own.outcomes, seen.outcomes))
    assert same >= (trials if trials == 5 else 19)
    assert np.nanmedian(seen.errors()) < 0.1
    assert np.isfinite(seen.errors()).mean() > 0.99, "a median of few frames says little"
    assert "late 0, 0; same pulse twice 0, 0;" in eye.said and "refused 0, socket full 0, failed 0; new runs 0" in eye.said
