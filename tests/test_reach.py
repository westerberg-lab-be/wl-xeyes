"""How far one lamp reaches: the design's simple numbers, and a ray trace beside them."""

from __future__ import annotations

import math
import re
from dataclasses import replace
from pathlib import Path

import numpy as np
import pytest

from wl_xgaze import reach

RECORDS = Path(__file__).resolve().parent.parent / "docs" / "measurements" / "simulation"
SCREEN = reach.Screen()
EYE = reach.Schematic()


def test_the_simple_reach_is_the_designs():
    assert reach.corneal_angle(0, 0) == pytest.approx(30.0, abs=0.1)
    assert reach.corneal_angle(0, 17) == pytest.approx(47.0, abs=0.1)
    safe, edge = 45.0, 49.0
    assert [reach.to_side(up, safe) for up in (0, 10)] == pytest.approx([35, 21], abs=1)
    assert reach.to_side(17, safe) is None
    assert [reach.to_side(up, edge) for up in (0, 10, 17)] == pytest.approx([40, 29, 14], abs=1)
    assert reach.share(SCREEN, safe) == pytest.approx(0.83, abs=0.02)
    assert reach.share(SCREEN, edge) == pytest.approx(0.94, abs=0.02)


def test_the_trace_moves_p1_and_p4_as_they_must(monkeypatch):
    """With lamp and camera together, straight ahead and far off, P1 sits at the cornea's own middle,
    so it turns on a known lever, and P4's light comes back the way it went in. P4's travel is also
    published: about 4.7 mm for 20 degrees in another four-surface eye (Wu et al. 2023)."""
    for name, value in (("CAMERA_BELOW_DEG", 0.0), ("LAMP_BELOW_DEG", 0.0), ("CAMERA_MM", 1e6)):
        monkeypatch.setattr(reach, name, value)
    p1, p4, angle = reach.trace_gaze(EYE, np.array([0.0, 1.0, 20.0]), 0.0, pupil_mm=8.0)
    assert np.abs([p1[0], p4[0]]).max() < 1e-6 and angle[0] == pytest.approx(0, abs=1e-5)
    assert p1[1, 0] == pytest.approx(-(13.8 - 7.77) * math.sin(math.radians(1)), rel=1e-3), "right is the picture's left"
    assert p4[2, 0] == pytest.approx(-4.7, rel=0.08)

    rays, tilt = reach._Rays(EYE), math.radians(8)
    to_both = np.array([[math.sin(tilt), 0.0, math.cos(tilt)]])
    (_, _, crossed), off = rays.to_camera(rays.p4, -to_both, 1e7 * to_both, np.zeros((1, 2)))
    assert off[0] < 1e-8
    assert crossed[0][0] == pytest.approx(crossed[4][0], abs=1e-4)
    assert crossed[1][0] == pytest.approx(crossed[3][0], abs=1e-4)


def test_a_ball_shaped_cornea_gives_the_simple_answer():
    """With no flattening, the trace's only differences are the camera's nearness and P1's depth."""
    ball = replace(EYE, cornea_front=(7.77, 0.0))
    found = reach.traced(ball, SCREEN, pupil_mm=5.0, step_deg=2.0)
    assert found.p1_angle_deg == pytest.approx(reach.corneal_angle(found.az_deg, found.el_deg), abs=0.8)
    assert found.edge_deg == pytest.approx(math.degrees(math.asin(11.7 / 2 / 7.77)))


def test_light_bends_and_bounces_by_the_book():
    down = np.array([[math.sin(0.5), 0.0, -math.cos(0.5)]])
    flat = np.array([[0.0, 0.0, 1.0]])
    bent = reach._bend(down, flat, np.array([1 / 1.5]))[0]
    assert bent == pytest.approx([math.sin(0.5) / 1.5, 0, -math.sqrt(1 - (math.sin(0.5) / 1.5) ** 2)])
    assert np.isnan(reach._bend(down * [[2, 0, 0.1]], flat, np.array([1.5]))).all(), "light that cannot leave"
    assert reach._bounce(down, flat)[0] == pytest.approx([math.sin(0.5), 0, math.cos(0.5)])


def test_the_lens_bends_light_to_a_focus_on_the_retina():
    """The paper's eye is in focus: its retina is 16.28 mm behind the lens. This passes light through
    all four surfaces and the graded lens, so a wrong index, radius or distance moves the focus."""
    rays = reach._Rays(EYE)
    height = 0.2
    p = rays.enter(np.array([[height, 0.0]]), None)
    d = np.array([[0.0, 0.0, -1.0]])
    d = reach._bend(d, reach._normal(p, *rays.front), np.array([1 / EYE.cornea_n]))
    p = reach._meet(p, d, *rays.inner)
    d = reach._bend(d, reach._normal(p, *rays.inner), np.array([EYE.cornea_n / EYE.aqueous_n]))
    p = reach._meet(p, d, *rays.lens)
    d = reach._bend(d, reach._normal(p, *rays.lens), EYE.aqueous_n / rays._index(p)[0])
    p, d = rays._through_lens(p, d, rays.back)
    d = reach._bend(d, reach._normal(p, *rays.back), rays._index(p)[0] / 1.336)[0]
    focus = -p[0, 2] + p[0, 0] / d[0] * d[2]
    lens_back = 0.55 + 3.15 + 1.44 + 2.16
    assert focus - lens_back == pytest.approx(16.28, abs=0.15)


def test_the_cornea_enlarges_the_pupil_as_traced():
    """Two rays from one point of the pupil's plane, followed out: the camera sees the point where they
    seem to come from."""
    rays, height = reach._Rays(EYE), 0.1
    p = np.array([[height, 0.0, rays.lens[0]]] * 2)
    d = np.array([[slope, 0.0, math.sqrt(1 - slope**2)] for slope in (-0.01, 0.01)])
    p = reach._meet(p, d, *rays.inner)
    d = reach._bend(d, reach._normal(p, *rays.inner), np.full(2, EYE.aqueous_n / EYE.cornea_n))
    p = reach._meet(p, d, *rays.front)
    d = reach._bend(d, reach._normal(p, *rays.front), np.full(2, EYE.cornea_n))
    slope = d[:, 0] / d[:, 2]
    start = p[:, 0] - slope * p[:, 2]
    z = -(start[1] - start[0]) / (slope[1] - slope[0])
    assert (start[0] + slope[0] * z) / height == pytest.approx(EYE.pupil_magnified(), rel=0.002)
    assert EYE.pupil_magnified() == pytest.approx(1.13, abs=0.01)


def test_p4_needs_a_wide_pupil_and_p1_does_not():
    small, wide = (reach.traced(EYE, SCREEN, pupil_mm=mm, step_deg=2.0) for mm in (3.4, 5.0))
    assert (small.p1_seen == wide.p1_seen).all()
    assert (wide.p4_seen | ~small.p4_seen).all() and small.p4_seen.sum() < wide.p4_seen.sum()
    assert np.isnan(wide.p1_mm[~wide.p1_seen]).all() and np.isfinite(wide.p1_mm[wide.p1_seen]).all()
    ahead = reach.trace_gaze(EYE, 0.0, 0.0, 5.0)
    assert ahead[0][1] < ahead[1][1], "P1 is below P4, as the published pictures show"


def test_the_traced_reach_is_reported_beside_the_simple_one():
    """The record exists, says what it is, and holds what the code gives today. **Under 0.75 the work
    stops and the PI hears it**: the design promised about 0.83."""
    records = sorted(RECORDS.glob("*-lamp-reach.md"))
    assert records, "run tools/measure_reach.py"
    text = records[-1].read_text(encoding="utf-8")
    assert "**This is a simulation, not a measurement.**" in text
    row = re.search(r"^\| Safe[^|]*\| ([\d.]+) \| ([\d.]+) \|", text, re.M)
    assert row, "no row with the safe shares, simple then traced"
    simple, traced = float(row[1]), float(row[2])
    assert simple == pytest.approx(reach.share(SCREEN, 45.0), abs=0.005)
    now = reach.traced(EYE, SCREEN, pupil_mm=5.0)
    assert traced == pytest.approx(now.share(now.p1_safe), abs=0.01)
    assert traced >= 0.75
    for mm in (3.4, 5.0):
        near = re.search(rf"^\| {mm} mm \| ([\d.]+) \|", text, re.M)
        now = reach.traced(EYE, SCREEN, pupil_mm=mm)
        assert float(near[1]) == pytest.approx(now.share(now.p4_seen, 10), abs=0.03)
