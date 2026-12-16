"""The simulated pictures agree with their truth. The finder is judged by both, so the truth is exact.

The noise and brightness tests use a small picture of the same camera: the numbers are per pixel.
"""

from __future__ import annotations

import hashlib
import math
from dataclasses import replace
from pathlib import Path

import numpy as np
import pytest

from wl_xeyes import cameras, simeyes
from wl_xeyes.simeyes import Eye, State

CAMERA = cameras.load(Path(__file__).resolve().parent.parent / "cameras" / "example.toml")
SMALL = replace(CAMERA, width_px=200, height_px=160)
AHEAD = State(0.0, 0.0, pupil_mm=5.0, lid_upper_mm=3.6, lid_lower_mm=-4.0)
#: An eye of flat patches with no reflections, to see its edges alone.
PLAIN = Eye(p1_over_p4=0.0, iris_texture_e=0.0, skin_texture_e=0.0)


def _center_of_mass(picture):
    y, x = np.indices(picture.shape)
    return (picture * x).sum() / picture.sum(), (picture * y).sum() / picture.sum()


def _signal(eye, az, el):
    t = simeyes.truth(CAMERA, eye, replace(AHEAD, az_deg=az, el_deg=el))
    return np.subtract(t.p1, t.p4)


# ------------------------------------------------------------------------------------- places


def test_a_spot_is_exact_between_pixels():
    """Both reflections, in the whole picture, at 25 places between pixels."""
    eye = Eye()
    dark = simeyes.light(SMALL, replace(eye, p1_over_p4=0.0), replace(AHEAD, p4_snr=0.0))
    places = set()
    for right in range(5):
        for down in range(5):
            # P4 is pushed by fifths of a pixel; P1 only moves with the eye.
            state = replace(AHEAD, p4_extra_um=(right * 6.0, down * 6.0))
            truth = simeyes.truth(SMALL, eye, state)
            places.add(tuple(round(at % 1, 3) for at in truth.p4))
            p4 = simeyes.light(SMALL, replace(eye, p1_over_p4=0.0), state) - dark
            assert _center_of_mass(p4) == pytest.approx(truth.p4, abs=1e-3)

            moved = replace(AHEAD, az_deg=right * 0.2 * 30 / 91, el_deg=down * 0.2 * 30 / 91, p4_snr=0.0)
            truth = simeyes.truth(SMALL, eye, moved)
            p1 = simeyes.light(SMALL, eye, moved) - simeyes.light(SMALL, replace(eye, p1_over_p4=0.0), moved)
            assert _center_of_mass(p1) == pytest.approx(truth.p1, abs=1e-3)
    assert len(places) == 25


def test_one_degree_moves_the_signal_as_the_model_says():
    eye = Eye()
    ahead = _signal(eye, 0, 0)
    across, up = _signal(eye, 1, 0) - ahead, _signal(eye, 0, 1) - ahead
    assert np.abs(across) == pytest.approx([4.80, 0.0], abs=0.02)
    assert np.abs(up) == pytest.approx([0.0, 3.93], abs=0.02)
    macaque = _signal(Eye.macaque(), 1, 0) - _signal(Eye.macaque(), 0, 0)
    assert macaque == pytest.approx(0.85 * across, abs=1e-9)


def test_looking_right_and_up_moves_p1_minus_p4_the_documented_way():
    """The camera faces the subject and the picture is not mirrored: the subject's right is the
    picture's left. P4 moves farther than P1, so P1 − P4 goes the other way. y is down."""
    eye = Eye()

    def at(az, el):
        return simeyes.truth(CAMERA, eye, replace(AHEAD, az_deg=az, el_deg=el))

    ahead, right, up = at(0, 0), at(5, 0), at(0, 5)
    for part in ("p1", "p4", "pupil"):
        assert getattr(right, part)[0] < getattr(ahead, part)[0], f"looking right, {part} goes left"
        assert getattr(up, part)[1] < getattr(ahead, part)[1], f"looking up, {part} goes up"
    signal = [np.subtract(t.p1, t.p4) for t in (ahead, right, up)]
    assert signal[1][0] - signal[0][0] > 0, "looking right, P1 − P4 grows in x"
    assert signal[2][1] - signal[0][1] > 0, "looking up, P1 − P4 grows in y"


@pytest.mark.parametrize("az, el", [(0, 0), (10, 8), (-25, 12), (20, -15)])
def test_the_pupil_is_where_and_as_wide_as_the_truth_says(az, el):
    state = replace(AHEAD, az_deg=az, el_deg=el, lid_upper_mm=20.0, lid_lower_mm=-20.0, p4_snr=0.0)
    truth = simeyes.truth(CAMERA, PLAIN, state)
    picture = simeyes.light(CAMERA, PLAIN, state)
    near = np.hypot(*(np.indices(picture.shape)[::-1] - np.reshape(truth.pupil, (2, 1, 1)))) < 110
    dark = np.where(near, (PLAIN.iris_level_e - picture) / (PLAIN.iris_level_e - PLAIN.pupil_level_e), 0.0)
    assert _center_of_mass(dark) == pytest.approx(truth.pupil, abs=0.01)
    y, x = np.indices(dark.shape)
    spread = np.cov(np.stack([x.ravel(), y.ravel()]), aweights=np.clip(dark, 0, None).ravel(), ddof=0)
    sizes, directions = np.linalg.eigh(spread)
    short, long = 4 * np.sqrt(sizes) * CAMERA.um_per_px / 1000
    assert long == pytest.approx(truth.pupil_mm, rel=0.005)
    # How flat a disc looks: the cosine between where the eye looks and the camera, 35 degrees below.
    a, e, c = np.radians([az, el, 35])
    leaning = math.cos(e) * math.cos(a) * math.cos(c) - math.sin(e) * math.sin(c)
    assert short / long == pytest.approx(leaning, abs=0.005)
    # It is narrowed along the way the eye points in the picture: left when looking right, and up.
    points = np.array([-math.cos(e) * math.sin(a), -math.sin(e) * math.cos(c) - math.cos(e) * math.cos(a) * math.sin(c)])
    assert abs(directions[:, 0] @ points) / np.linalg.norm(points) == pytest.approx(1.0, abs=1e-3)


# ------------------------------------------------------------------------------------- light


def test_noise_is_the_cameras():
    rng = np.random.default_rng(2)
    dark = np.stack([simeyes.expose(SMALL, np.zeros((50, 60)), rng) for _ in range(1000)]).astype(float)
    # Read noise, then rounding. The bell is narrower than one step, so its spread after rounding is
    # summed step by step; the usual shortcut, adding 1/12, is 2% too wide here.
    black, sd = simeyes.black_dn(CAMERA), CAMERA.read_noise_e * CAMERA.dn_per_e
    steps = np.arange(-12, 13)
    edges = np.array([0.5 * math.erf((k - 0.5) / (sd * math.sqrt(2))) for k in range(-12, 14)])
    expected = math.sqrt(np.sum(np.diff(edges) * steps**2))
    assert dark.mean() == pytest.approx(black, abs=0.005), "the noise is cut off at zero"
    assert dark.std() == pytest.approx(expected, rel=0.02)

    levels = np.array([200.0, 600.0, 1000.0, 1400.0, 1800.0])
    variance = [
        np.var(np.stack([simeyes.expose(SMALL, np.full((100, 100), e), rng) for _ in range(40)]).astype(float))
        for e in levels
    ]
    slope = np.polyfit(levels, np.array(variance) / CAMERA.dn_per_e**2, 1)[0]
    assert slope == pytest.approx(1.0, rel=0.03)


@pytest.mark.parametrize("snr", [24.0, 45.0, 90.0])
def test_p4s_brightness_is_what_was_asked(snr):
    """Measured as defined, on the pictures: the brightest pixel of 500, less its background, over the
    noise of one dark pixel. Each P4 sits at another place between pixels."""
    rng = np.random.default_rng(3)
    eye = Eye(p1_over_p4=0.0)
    height, dark = [], []
    for right, down in rng.uniform(-15, 15, (500, 2)):
        state = replace(AHEAD, p4_extra_um=(right, down), p4_snr=snr)
        picture, truth = simeyes.render(SMALL, eye, state, rng)
        column, row = round(truth.p4[0]), round(truth.p4[1])
        patch = picture[row - 20:row + 21, column - 20:column + 21].astype(float)
        beside = np.r_[patch[:12].ravel(), patch[-12:].ravel()]
        dark.append(beside)
        height.append(patch[20, 20] - beside.mean())  # the nearest pixel is the brightest
    assert np.mean(height) / np.std(dark) == pytest.approx(snr, rel=0.03)


def test_p1_is_bright_enough_to_fill_its_pixels_and_does_not_dim_with_p4():
    rng = np.random.default_rng(4)
    for snr in (45.0, 5.0):
        picture, truth = simeyes.render(SMALL, Eye(), replace(AHEAD, p4_snr=snr), rng)
        assert (picture == 255).sum() > 40
        assert picture[round(truth.p1[1]), round(truth.p1[0])] == 255


def test_the_same_seed_gives_the_same_images():
    def ten(seed):
        rng = np.random.default_rng(seed)
        everything = (simeyes.Lashes(), simeyes.LidGlint(), simeyes.Tear(), simeyes.ModelEyeSpot())
        digest = hashlib.sha256()
        for n in range(10):
            picture, _ = simeyes.render(CAMERA, Eye(), replace(AHEAD, az_deg=n, lid_upper_mm=3.6 - n / 4), rng, everything)
            assert picture.shape == (620, 800) and picture.dtype == np.uint8
            digest.update(picture.tobytes())
        return digest.hexdigest()

    assert ten(5) == ten(5)
    assert ten(5) != ten(6)


# ------------------------------------------------------------------------------------- what hides what


def test_a_half_closed_lid_covers_the_pupil_from_above():
    state = replace(AHEAD, lid_upper_mm=0.0)
    truth = simeyes.truth(CAMERA, PLAIN, state)
    assert simeyes.covered(CAMERA, PLAIN, state) == pytest.approx(0.5)
    assert truth.blinking and not simeyes.truth(CAMERA, PLAIN, AHEAD).blinking
    picture = simeyes.light(CAMERA, PLAIN, state)
    x, y = (round(v) for v in truth.pupil)
    assert picture[y - 30, x] == pytest.approx(PLAIN.skin_level_e, rel=0.01)
    assert picture[y + 30, x] == pytest.approx(PLAIN.pupil_level_e, rel=0.01)


def test_each_lid_crosses_the_pupils_middle_line_where_the_truth_says():
    state = replace(AHEAD, az_deg=12, el_deg=5, pupil_mm=2.0, lid_upper_mm=2.5, lid_lower_mm=-3.0)
    eye = replace(PLAIN, iris_radius_mm=9.0)
    camera = replace(CAMERA, width_px=801)
    truth = simeyes.truth(camera, eye, state)
    column = simeyes.light(camera, eye, state)[:, round(truth.pupil[0])]
    middle = (eye.skin_level_e + eye.iris_level_e) / 2
    crossings = [
        y + (middle - column[y]) / (column[y + 1] - column[y])
        for y in range(len(column) - 1) if (column[y] - middle) * (column[y + 1] - middle) < 0
    ]
    heights = [(truth.pupil[1] - y) * CAMERA.um_per_px / 1000 for y in crossings if abs(y - truth.pupil[1]) > 50]
    assert heights == pytest.approx([truth.lid_upper_mm, truth.lid_lower_mm], abs=0.01)


def test_p1_is_gone_past_the_corneas_edge():
    """At 49 degrees from the cornea's center: looking 17 degrees up, 14 to the side is kept and 16 lost."""
    eye = Eye()
    for az, seen in ((14.0, True), (16.0, False), (-16.0, False)):
        state = State(az, 17.0, 5.0, 3.6, -4.0)
        assert simeyes.truth(CAMERA, eye, state).p1_visible is seen
        drawn = simeyes.light(CAMERA, eye, state).max() > 10 * eye.skin_level_e
        assert bool(drawn) is seen


def test_a_reflection_under_a_lid_or_behind_the_iris_is_not_seen():
    eye = Eye()
    plain = simeyes.truth(CAMERA, eye, AHEAD)
    assert plain.p1_visible and plain.p4_visible
    # P4 is above the pupil's middle and P1 below it, so a half-closed lid takes P4 first.
    half = simeyes.truth(CAMERA, eye, replace(AHEAD, lid_upper_mm=0.0))
    assert half.p1_visible and not half.p4_visible
    shut = simeyes.truth(CAMERA, eye, replace(AHEAD, lid_upper_mm=-3.9))
    assert not shut.p1_visible and not shut.p4_visible
    small = replace(AHEAD, pupil_mm=1.2)
    assert not simeyes.truth(CAMERA, eye, small).p4_visible
    off = simeyes.light(CAMERA, eye, small) - simeyes.light(CAMERA, eye, replace(small, p4_snr=0.0))
    assert np.abs(off).max() == 0
    assert not simeyes.truth(CAMERA, eye, replace(AHEAD, p4_snr=0.0)).p4_visible
    narrow = replace(CAMERA, width_px=20)
    assert not simeyes.truth(narrow, eye, AHEAD).p4_visible


@pytest.mark.parametrize("extra, where, brighter", [
    (simeyes.LidGlint(x_mm=1.0), (1.0, -3.6), True),
    (simeyes.Tear(x_mm=0.5), (0.5, 4.0), True),
    (simeyes.ModelEyeSpot(x_mm=-0.9, y_mm=-0.6), (-0.9, -0.6), True),
    (simeyes.Lashes(), (0.0, -3.3), False),
])
def test_each_extra_changes_its_place_and_never_the_truth(extra, where, brighter):
    """`where` is mm to the picture's right of, and below, the pupil's center."""
    eye = Eye()
    change = simeyes.light(CAMERA, eye, AHEAD, (extra,)) - simeyes.light(CAMERA, eye, AHEAD)
    assert (change.max() > 300) if brighter else (change.min() < -300 and change.max() <= 0)
    truth = simeyes.truth(CAMERA, eye, AHEAD)
    if brighter:
        x, y = _center_of_mass(np.abs(change))
        expected = np.add(truth.pupil, np.multiply(where, 1000 / CAMERA.um_per_px))
        assert (x, y) == pytest.approx(tuple(expected), abs=1.0)
    else:
        rows = np.nonzero(change[:, 340:460].any(axis=1))[0]  # above the pupil, where the lid is level
        lid = truth.pupil[1] - AHEAD.lid_upper_mm * 1000 / CAMERA.um_per_px
        assert lid - 2 <= rows.min() and rows.max() < lid + 40
    assert simeyes.render(CAMERA, eye, AHEAD, np.random.default_rng(0), (extra,))[1] == truth
