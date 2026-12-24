"""Pupil, P1 and P4 in one picture, by both finders: numpy's, the judge, and C++'s, which runs.

Each is held to the simulated truth. P4 is held to the best any fit could do (`fitbound`) at its own
brightness and its own place between pixels. Every day there are fewer pictures than the plan's, and
where a mean or a spread is tested the chance error of that many is allowed for.
"""

from __future__ import annotations

import math
from dataclasses import replace

import numpy as np
import pytest
from pictures import UM, both, camera, count, cpp_defaults, is_nothing, look, p1_at_peak, sizes, smeared, two_p1s

from wl_xeyes import finder, simeyes
from wl_xeyes.finder import Found, Settings
from wl_xeyes.fitbound import bound
from wl_xeyes.live import Mark
from wl_xeyes.simeyes import Eye, LidGlint, ModelEyeSpot, State, Tear
from wl_xeyes.validity import Limits


#: Just the pupil and what lies around it.
CLOSE = camera(220, 220)
EYE = Eye()
GAZE = [(az, el) for az in (-10, -5, 0, 5, 10) for el in (-8, 0, 8)]
OPEN = State(0.0, 0.0, pupil_mm=4.0, lid_upper_mm=5.0, lid_lower_mm=-5.0)
HALF_PX = 3  # P4's patch at the example camera: 7 pixels of 0.03 mm
NOISE_E = simeyes.pupil_noise_e(CLOSE, EYE)


def _shots(cam, state, n, rng, eye=EYE, extras=()):
    """`n` pictures of one instant, each with its own noise, and their truth."""
    light = simeyes.light(cam, eye, state, extras)
    return (simeyes.expose(cam, light, rng) for _ in range(n)), simeyes.truth(cam, eye, state)


def _misses(found, truth, what):
    """How far off each is on each axis, `(n, 2)`; every one must be there."""
    misses = np.subtract([getattr(f, what) for f in found], getattr(truth, what))
    assert np.isfinite(misses).all(), f"{what} was not found in every picture"
    return misses


def _mean_is_near(misses, limit):
    chance = 0 if len(misses) >= 2000 else 3.5 * misses.std(0) / math.sqrt(len(misses))
    return (np.abs(misses.mean(0)) <= limit + chance).all()


# ------------------------------------------------------------------------------------- P4 and P1


@both
@sizes
@pytest.mark.parametrize("snr", [24.0, 45.0, 90.0])
def test_p4_is_as_good_as_a_fit_can_be(engine, full, snr):
    rng = np.random.default_rng(int(snr))
    sigma = EYE.p4_sigma_um / UM
    n = count(engine, full, 2000, 1000, 40)
    for right, down in ((0, 0), (6, 3), (12, 15), (18, 24), (27, 9)):  # um: up to 0.9 px
        state = replace(OPEN, p4_snr=snr, p4_extra_um=(right, down))
        shots, truth = _shots(CLOSE, state, n, rng)
        misses = _misses(look(shots, engine)[0], truth, "p4")
        assert _mean_is_near(misses, 0.005)
        x, y = (at - round(at) for at in truth.p4)
        best = np.array([bound(snr, sigma, HALF_PX, NOISE_E, at) for at in ((x, y), (y, x))])
        few = 1.0 if n >= 2000 else 1 + 3 / math.sqrt(2 * n)
        assert (misses.std(0) <= 1.15 * best * few).all(), misses.std(0) / best


@both
@sizes
def test_no_steps_between_pixels(engine, full):
    """P2 of the pitfalls: a threshold steps from pixel to pixel; a fit must not."""
    rng = np.random.default_rng(2)
    n = count(engine, full, 2000, 400, 12)
    for step in range(21):
        state = replace(OPEN, p4_snr=90.0, p4_extra_um=(3.0 * step, 1.5 * step))
        shots, truth = _shots(CLOSE, state, n, rng)
        assert _mean_is_near(_misses(look(shots, engine)[0], truth, "p4"), 0.005), step


@both
@sizes
def test_p1_is_found_though_saturated(engine, full):
    rng = np.random.default_rng(3)
    for az in (0.0, 0.08, 0.16, 0.24):  # P1 moves about 3 px for a degree
        shots, truth = _shots(CLOSE, replace(OPEN, az_deg=az, el_deg=az / 2), count(engine, full, 2000, 500, 25), rng)
        shots = list(shots)
        assert (shots[0] == 255).sum() > 20
        misses = _misses(look(shots, engine)[0], truth, "p1")
        assert _mean_is_near(misses, 0.01)
        assert (misses.std(0) <= 0.03).all()


@both
def test_heights_and_widths_are_the_spots_own(engine):
    """What the validity rules go by: P4 over the noise is `State.p4_snr`, and widths are the eye's."""
    shots, _ = _shots(CLOSE, replace(OPEN, p4_snr=45.0), 100, np.random.default_rng(4))
    found = look(shots, engine)[0]
    mean = {name: np.mean([getattr(f, name) for f in found]) for name in (
        "p4_height", "p4_sigma_px", "p4_misfit", "p1_height", "p1_sigma_px", "p1_misfit", "noise_dn")}
    assert mean["noise_dn"] == pytest.approx(NOISE_E * CLOSE.dn_per_e, rel=0.03)
    assert mean["p4_height"] / mean["noise_dn"] == pytest.approx(45, rel=0.04)
    assert mean["p4_sigma_px"] == pytest.approx(EYE.p4_sigma_um / UM, rel=0.02)
    assert mean["p1_sigma_px"] == pytest.approx(EYE.p1_sigma_um / UM, rel=0.02)
    assert 0.8 < mean["p4_misfit"] < 1.2 and 0.8 < mean["p1_misfit"] < 1.6


# ------------------------------------------------------------------------------------- pupil and lids


@both
@pytest.mark.parametrize("size", [2.0, 3.4, 5.0, 7.0])
def test_the_pupil(engine, size):
    """Straight ahead and 20 degrees out, all around. The iris's uneven brightness sets how well the
    center can be placed, not the noise: without it every miss is below 0.03 px."""
    cam, rng = camera(520, 520), np.random.default_rng(5)
    for out, turn in ((0, 0), *((20, k * math.pi / 4) for k in range(8))):
        state = replace(OPEN, az_deg=out * math.cos(turn), el_deg=out * math.sin(turn), pupil_mm=size)
        shots, truth = _shots(cam, state, 3, rng)
        found = look(shots, engine)[0]
        assert np.abs(_misses(found, truth, "pupil")).max() <= 0.15, (out, turn)
        assert all(abs(f.axes_px[0] * UM / 1000 / size - 1) <= 0.01 for f in found), (out, turn)

        third = replace(state, lid_upper_mm=_lid_hiding(cam, state, 1 / 3))
        shots, _ = _shots(cam, third, 3, rng)
        assert all(abs(f.axes_px[0] * UM / 1000 / size - 1) <= 0.02 for f in look(shots, engine)[0]), (out, turn)


def _lid_hiding(cam, state, part):
    """The upper lid's height that hides this part of the pupil's edge."""
    low, high = -5.0, 5.0
    while high - low > 0.01:
        middle = (low + high) / 2
        if _edge_hidden(cam, replace(state, lid_upper_mm=middle)) > part:
            low = middle
        else:
            high = middle
    return low


def _edge_hidden(cam, state):
    view = simeyes._View(cam, EYE, state)
    turn = np.linspace(0, 2 * math.pi, 720, endpoint=False)
    out, _ = view.from_pupil(view.pupil[0] + np.cos(turn), view.pupil[1] + np.sin(turn))  # at 1 px
    reach = state.pupil_mm / 2 * view.px_per_mm / out
    x, y = view.pupil[0] + reach * np.cos(turn), view.pupil[1] + reach * np.sin(turn)
    return float(np.mean(y < view.lid_y(x, state.lid_upper_mm)))


@both
def test_the_axes_lie_as_the_pupil_does(engine):
    """A round pupil seen at a slant is an ellipse, its short axis along the way it faces."""
    cam, rng, below = camera(520, 520), np.random.default_rng(6), math.radians(35)
    even = replace(EYE, iris_texture_e=0.0)
    for az, el in ((20.0, 0.0), (-20.0, 10.0), (12.0, -20.0)):
        a, e = math.radians(az), math.radians(el)
        left = math.cos(e) * math.sin(a)
        up = math.sin(e) * math.cos(below) + math.cos(e) * math.cos(a) * math.sin(below)
        shots, _ = _shots(cam, replace(OPEN, az_deg=az, el_deg=el), 5, rng, even)
        for f in look(shots, engine)[0]:
            assert f.axes_px[1] / f.axes_px[0] == pytest.approx(math.sqrt(1 - left**2 - up**2), abs=0.01)
            across = f.angle_rad + math.pi / 2 - math.atan2(up, left)  # the same line, whichever way along it
            assert abs(math.remainder(across, math.pi)) < 0.03
            assert -math.pi / 2 < f.angle_rad <= math.pi / 2
            assert f.rays_used > 55


@both
@pytest.mark.parametrize("upper, lower", [(3.6, -4.0), (2.4, -3.0), (1.4, -4.0), (0.5, -3.5), (3.0, -1.5)])
def test_lids(engine, upper, lower):
    cam, rng = camera(400, 340), np.random.default_rng(7)
    for az, el in ((0.0, 0.0), (8.0, 4.0), (-8.0, -4.0)):
        state = State(az, el, 5.0, upper, lower)
        shots, truth = _shots(cam, state, 3, rng)
        for f in look(shots, engine)[0]:
            # Below the true pupil's center: the one found is a fraction of a pixel away.
            assert f.lid_upper_mm == pytest.approx(upper, abs=0.15), (az, el)
            assert f.lid_lower_mm == pytest.approx(lower, abs=0.15), (az, el)
            assert math.dist(f.pupil, truth.pupil) < 2


@both
def test_a_lid_out_of_view_is_not_guessed(engine):
    shots, _ = _shots(CLOSE, OPEN, 20, np.random.default_rng(8))  # 3.3 mm each way is in view
    for f in look(shots, engine)[0]:
        assert math.isnan(f.lid_upper_mm) and math.isnan(f.lid_lower_mm)


# ------------------------------------------------------------------------------------- choosing


@both
@sizes
def test_lost_then_found(engine, full):
    """The eye is 15 degrees elsewhere in every picture: the last one's places must not hold it back."""
    cam, rng = camera(480, 440), np.random.default_rng(9)
    gaze = [(7.5, 0.0)]
    while len(gaze) < count(engine, full, 205, 101, 41):
        turn = rng.uniform(0, 2 * math.pi)
        there = gaze[-1][0] + 15 * math.cos(turn), gaze[-1][1] + 15 * math.sin(turn)
        if math.hypot(*there) < 10:
            gaze.append(there)
    states = [replace(OPEN, az_deg=az, el_deg=el) for az, el in gaze]
    truths = [simeyes.truth(cam, EYE, s) for s in states]
    found = look((simeyes.render(cam, EYE, s, rng)[0] for s in states), engine)[0]
    for truth, f in zip(truths[1:], found[1:], strict=True):
        assert max(math.dist(truth.p1, f.p1), math.dist(truth.p4, f.p4), math.dist(truth.pupil, f.pupil)) < 0.5


@both
def test_a_spot_on_a_lid_is_not_p1(engine):
    """As small, round and bright as P1, and the only one there: its place on the lid gives it away."""
    cam, rng = camera(400, 380), np.random.default_rng(11)
    as_p1 = EYE.p1_over_p4 / 0.01  # P1 a hundredth of P4, and the glint as bright as P1 should be
    eye, glints = replace(EYE, p1_over_p4=0.01), [(x, up) for x in (-1.2, 0.0, 0.8) for up in (1.4, 2.0, 3.0)]
    pictures = [simeyes.render(cam, eye, replace(OPEN, lid_upper_mm=up), rng, (LidGlint(x, as_p1, 40),))[0]
                for x, up in glints]
    for where, f in zip(glints, look(pictures, engine, alone=True)[0], strict=True):
        assert math.isnan(f.p1[0]), where


@both
def test_p1_beside_a_small_pupils_side_is_not_on_a_lid(engine):
    """There the pupil's edge runs steeply through the columns a lid is looked for in, and the dark ends a little short of it."""
    wide, state = camera(440, 400), State(9.7, -3.0, pupil_mm=3.05, lid_upper_mm=3.6, lid_lower_mm=-4.0, p4_snr=28)
    for iris in (1, 2, 5, 18, 20):  # it takes an iris that is lighter just there
        eye = replace(EYE, p1_from_pupil_mm=(-0.02, 0.70), iris_level_e=880, texture_seed=iris)
        pictures, truth = _shots(wide, state, 3, np.random.default_rng(1), eye)
        found, _ = look(pictures, engine, alone=True)
        assert np.abs(_misses(found, truth, "p1")).max() < 0.1, iris


@both
@sizes
def test_a_glint_is_not_p1(engine, full):
    """A lid glint of any size and brightness and a tear in every picture, each the first ever seen. At
    most 1 in 1000 may take the wrong spot for a good P1, and most P1 in clear view are still good."""
    cam, rng = camera(400, 380), np.random.default_rng(10)
    n = count(engine, full, 5000, 1000, 80)
    truths = []

    def pictures():
        for k in range(n):
            state = State(rng.uniform(-8, 8), rng.uniform(-6, 6), rng.uniform(2.5, 7), rng.uniform(1.0, 3.8),
                          rng.uniform(-4, -1.2), p4_snr=float(rng.choice([24, 45, 90])))
            extras = (
                LidGlint(rng.uniform(-2, 2), over_p1=rng.uniform(0.2, 1.5), sigma_um=rng.uniform(25, 60)),
                Tear(rng.uniform(-1.5, 1.5), half_width_mm=rng.uniform(0.1, 1.2)),
            )
            picture, truth = simeyes.render(cam, Eye(texture_seed=10 * (k // 500)), state, rng, extras)
            truths.append(truth)
            yield picture

    found, judged = look(pictures(), engine, alone=True)
    wrong = clear = good = 0
    for truth, f, j in zip(truths, found, judged, strict=True):
        is_good = 0 in (j.fine_mark, j.coarse_mark)
        wrong += is_good and not math.dist(f.p1, truth.p1) < 1
        if truth.p1_visible and not truth.blinking:
            clear += 1
            good += is_good
    assert wrong <= max(1, n // 1000)  # one by chance among the few of every day: the ninth is one
    assert good >= 0.8 * clear and clear > n / 3


@both
@sizes
def test_the_model_eyes_extra_spot_is_not_p4(engine, full):
    cam, rng = camera(400, 380), np.random.default_rng(11)
    n = count(engine, full, 2000, 400, 60)
    truths, spots = [], []

    def pictures():
        for _ in range(n):
            state = State(rng.uniform(-10, 10), rng.uniform(-8, 8), rng.uniform(4, 7), 5.0, -5.0)
            extra = ModelEyeSpot(snr=rng.uniform(20, 90))
            picture, truth = simeyes.render(cam, EYE, state, rng, (extra,))
            truths.append(truth)
            spots.append((truth.pupil[0] + extra.x_mm * 1000 / UM, truth.pupil[1] + extra.y_mm * 1000 / UM))
            yield picture

    found, judged = look(pictures(), engine, alone=True)
    for truth, spot, f, j in zip(truths, spots, found, judged, strict=True):
        if j.fine_mark == 0:
            assert math.dist(f.p4, truth.p4) < 1 < math.dist(f.p4, spot)
    assert sum(j.fine_mark == 0 for j in judged) > 0.6 * n


@both
def test_the_last_picture_settles_which_of_two_is_p1(engine):
    """Two equal spots and no P4 to tell them apart: refused at first sight; by where P1 was, chosen."""
    cam, rng = camera(400, 340), np.random.default_rng(12)
    state = State(0.0, 0.0, 5.0, 3.6, -4.0, p4_snr=0.0)
    plain, truth = _shots(cam, state, 1, rng)
    other = truth.p1[0] - 40, truth.p1[1] + 8
    light = simeyes.light(cam, EYE, state)
    where, bell = simeyes.spot(light.shape, *other, EYE.p1_sigma_um / UM)
    light[where] += EYE.p1_over_p4 * simeyes.USUAL_SNR * NOISE_E * bell
    two = [simeyes.expose(cam, light, rng) for _ in range(3)]
    first, *_ = look(two, engine)[0]
    assert math.isnan(first.p1[0])
    seen = look([*plain, *two], engine)[0]
    assert all(math.dist(f.p1, truth.p1) < 0.5 for f in seen)


@both
def test_without_a_pupil_p4_is_where_it_last_was(engine, tmp_path):
    """Lids nearly shut on a pupil whose edge cannot be traced still show both reflections."""
    cam, rng = camera(400, 340), np.random.default_rng(13)
    eye = replace(EYE, p1_from_pupil_mm=(-0.162, 0.1), p4_from_pupil_mm=(0.567, -0.1))
    model = replace(Settings(), p4_model=finder.learn_p4_model(_found_at(GAZE, eye), UM))
    state = State(0.0, 0.0, 7.0, 3.6, -4.0)
    slit = replace(state, lid_upper_mm=0.75, lid_lower_mm=-0.75)
    shots = [simeyes.render(cam, eye, s, rng)[0] for s in (state, slit, slit)]
    truth = simeyes.truth(cam, eye, slit)
    _, *narrow = look(shots, engine, settings=model, tmp=tmp_path)[0]
    for f in narrow:
        assert math.isnan(f.pupil[0])
        assert math.dist(f.p4, truth.p4) < 0.3
    alone = look(shots[1:2], engine, settings=model, tmp=tmp_path)[0][0]
    assert math.dist(alone.p1, truth.p1) < 0.3 and math.isnan(alone.p4[0])


# ------------------------------------------------------------------------------------- nothing there


@both
@pytest.mark.parametrize("what", ["corner", "band", "disc", "lit disc"])
def test_a_dark_place_beside_the_eye_does_not_take_the_pupil(engine, what):
    """XY-091, case A1 of the behavioral comparison: the darkest place of the whole picture was taken for the pupil. A black
    corner of the picture (an occluder), a black band over its lower part, or a disc as dark and as large as a pupil 1 mm
    beyond its edge, there from the first picture: of a few dark places, one with P1 beside it is taken. The same disc
    with a glint of its own, there from the fifth picture: the pupil is looked for near where it last was first. The eye
    drifts, then jumps."""
    cam, rng = camera(400, 340), np.random.default_rng(91)
    y, x = np.mgrid[0 : cam.height_px, 0 : cam.width_px]
    px, n = 1000 / UM, count(engine, False, 0, 40, 10)
    pictures, truths = [], []
    for k in range(n):
        state = State(-2.0 + 4.0 * k / n + (1.5 if k >= n // 2 else 0.0), 0.5, 5.0, 3.6, -4.0)
        truth = simeyes.truth(cam, EYE, state)
        light = simeyes.light(cam, EYE, state)
        if what == "corner":
            light[(x > cam.width_px - 4.2 * px) & (y < 4.2 * px)] = 0.0
        elif what == "band":
            light[y > truth.pupil[1] + 4.0 * px] = 0.0
        elif what == "disc" or k >= 4:
            middle = truth.pupil[0] + 5.0 * px, truth.pupil[1]
            light[np.hypot(x - middle[0], y - middle[1]) < 1.5 * px] = EYE.pupil_level_e
            if what == "lit disc":
                (rows, columns), bell = simeyes.spot(light.shape, middle[0] - 0.3 * px, middle[1] + 0.4 * px, 32 / UM)
                light[rows, columns] += 30 * cam.well_e * bell
        pictures.append(simeyes.expose(cam, light, rng))
        truths.append(truth)
    found = look(pictures, engine)[0]
    misses = [math.hypot(f.pupil[0] - t.pupil[0], f.pupil[1] - t.pupil[1]) for f, t in zip(found, truths, strict=True)]
    assert all(miss <= 1.0 for miss in misses), misses  # a pupil not found is NaN, and fails as well
    assert all(math.isfinite(f.p1[0]) for f in found)


@both
def test_a_small_pupil_is_found_after_any_jump(engine):
    """XY-091's near look first shut out the whole box around it when it gave no pupil, and with it a small pupil that had
    jumped 1 to 3 mm and lay half in that box: about 1 picture in 4 lost. Or it traced the pupil badly, from its rim."""
    cam, rng = camera(400, 340), np.random.default_rng(92)
    pictures, truths = [], []
    for _ in range(count(engine, False, 0, 200, 60)):
        gaze = rng.uniform(-10, 10), rng.uniform(-8, 8)
        picture, truth = simeyes.render(cam, EYE, State(*gaze, 2.0, 3.6, -4.0), rng)
        pictures.append(picture)
        truths.append(truth)
    misses = [math.dist(f.pupil, t.pupil) for f, t in zip(look(pictures, engine)[0], truths, strict=True)]
    assert all(miss <= 1.0 for miss in misses), [round(m, 1) for m in misses]


@both
@pytest.mark.parametrize("over", [10.0, 30.0])
def test_a_sharp_full_square_p1_is_placed_within_its_target(engine, over):
    """XY-037, cases B1 and B2 of the behavioral comparison. P1 as a sharp lamp die makes it: a square 68 um wide (a 1 mm
    die, 16.7 mrad, at the traced cornea's 4.07 mm a radian), blurred by 15 um, 10 and 30 times as bright as full. A round
    bell placed it up to 4.9 arcmin off; on average, at each of 8 places across a pixel, it must be within the
    camera's 0.39 arcmin, 0.031 px at 12.5 arcmin a px."""
    cam, rng = camera(220, 220), np.random.default_rng(37)
    full_e = (255 - simeyes.black_dn(cam)) / cam.dn_per_e
    height = over * full_e / (simeyes.USUAL_SNR * simeyes.pupil_noise_e(cam, EYE))
    eye = replace(EYE, p1_square_um=68.0, p1_sigma_um=15.0, p1_over_p4=height)
    each = count(engine, False, 0, 12, 4)
    worst = 0.0
    for step in range(8):
        state = State(0.05 * step, 0.03 * step, 4.0, 5.0, -5.0, p4_snr=0.0)  # P1 moves 0.15 and 0.09 px a step
        truth = simeyes.truth(cam, eye, state)
        light = simeyes.light(cam, eye, state)
        found = look([simeyes.expose(cam, light, rng) for _ in range(each)], engine)[0]
        seen = [f for f in found if math.isfinite(f.p1[0])]  # a small full patch may not be taken for P1: not this test's
        assert seen
        off = np.mean([(f.p1[0] - truth.p1[0], f.p1[1] - truth.p1[1]) for f in seen], 0)
        worst = max(worst, float(np.abs(off).max()))
    assert worst <= 0.39 / 12.5, worst


def _second_of_two(cam, first, second, n, rng, engine):
    """What is found and judged of `second`, `n` times, each with `first` just before it and nothing before that."""
    runs = [look([simeyes.expose(cam, light, rng) for light in (first, second)], engine, rate_hz=500.0) for _ in range(n)]
    return [found[1] for found, _ in runs], [judged[1] for _, judged in runs]


@both
@pytest.mark.parametrize("p1_mm", [0.06, 0.09, 0.12])
@pytest.mark.parametrize("turn", [0.0, 0.8, 1.6])
def test_an_eye_that_turns_during_the_exposure_is_placed_where_it_was_at_its_middle(engine, p1_mm, turn):
    """Weakness A1: P1 as a streak of 0.06 mm (670 degrees a second at 0.95 ms) lost P4, of 0.08 mm P1 as well."""
    cam, rng, state = camera(300, 280), np.random.default_rng(11), State(0.3, 0.2, 5.0, 3.6, -4.0)
    over = p1_mm / 0.091 * math.cos(turn), p1_mm / 0.091 * math.sin(turn)
    light, truth = smeared(cam, EYE, state, over), simeyes.truth(cam, EYE, state)
    # On its way since the image before, by a little more than half the streak: any less, and it might be two spots at rest.
    was = simeyes.light(cam, EYE, replace(state, az_deg=state.az_deg - 0.6 * over[0], el_deg=state.el_deg - 0.6 * over[1]))
    found, judged = _second_of_two(cam, was, light, 6, rng, engine)
    assert all(j.fine_mark == j.coarse_mark == Mark.GOOD for j in judged)
    assert max(math.dist(f.p1, truth.p1) for f in found) * UM < 1.0
    assert max(math.dist(f.p4, truth.p4) for f in found) * UM < 25.0
    assert np.mean([f.p1_smear_px for f in found]) * UM / 1000 == pytest.approx(p1_mm, rel=0.35)
    assert np.mean([f.p4_smear_px / f.p1_smear_px for f in found]) == pytest.approx(0.235 / 0.091, rel=0.15)


@both
def test_a_p4_that_does_not_move_with_p1_is_not_the_eyes(engine):
    """P1 a streak and the spot where P4 should be at rest: a reflection of something still."""
    cam, rng, state = camera(300, 280), np.random.default_rng(12), State(0.0, 0.0, 5.0, 3.6, -4.0)
    light = smeared(cam, EYE, replace(state, p4_snr=0.0), (1.0, 0.0))
    at = simeyes.truth(cam, EYE, state).p4
    (rows, columns), spot = simeyes.spot(light.shape, *at, EYE.p4_sigma_um / UM)
    light[rows, columns] += 45 * simeyes.pupil_noise_e(cam, EYE) * spot
    found, judged = _second_of_two(cam, simeyes.light(cam, EYE, replace(state, az_deg=-1.0)), light, 4, rng, engine)
    assert all(j.fine_mark == Mark.P4_LOST and j.coarse_mark == Mark.GOOD for j in judged)
    assert not any(math.isfinite(f.p4[0]) for f in found)


@both
def test_a_long_bright_patch_that_is_no_streak_is_not_p1(engine):
    """The finder looks at longer patches of full pixels now; two spots grown into one are still not P1, for no streak fits them."""
    cam, rng, state = camera(300, 280), np.random.default_rng(13), State(0.0, 0.0, 5.0, 3.6, -4.0)
    light = simeyes.light(cam, replace(EYE, p1_over_p4=0.0), state)
    for across in (125.3, 130.3):
        (rows, columns), spot = simeyes.spot(light.shape, across, 138.2, 40 / UM)
        light[rows, columns] += 5000 / cam.dn_per_e * spot / spot.max()
    found, judged = look([simeyes.expose(cam, light, rng) for _ in range(4)], engine, alone=True)
    assert all(j.coarse_mark == Mark.P1_LOST for j in judged)
    assert not any(math.isfinite(f.p1[0]) for f in found)


@both
@pytest.mark.parametrize("apart", [0.3, 0.4, 0.5, 0.7, 1.0])
@pytest.mark.parametrize("turn", [0.0, math.pi])
def test_two_spots_alike_give_no_signal_for_as_long_as_nothing_tells(engine, apart, turn):
    """The PI, 2026-12-23: never a guess. Both spots there from the first picture; P4 hidden, then in view. As near as 0.5 mm the wrong one's
    P4 is looked for where the true one's is: so P4 tells nothing, and there is no signal then either."""
    cam, rng, state = camera(300, 280), np.random.default_rng(18), State(0.0, 0.0, 5.0, 3.6, -4.0, p4_snr=0.0)
    truth, light = simeyes.truth(cam, EYE, state), two_p1s(cam, EYE, state, apart, turn)
    pictures = [simeyes.expose(cam, light, rng) for _ in range(count(engine, False, 0, 150, 12))]
    hidden = len(pictures)
    pictures += [simeyes.expose(cam, two_p1s(cam, EYE, replace(state, p4_snr=45.0), apart, turn), rng) for _ in range(12)]
    found, judged = look(pictures, engine)
    assert all(j.coarse_mark == j.fine_mark == Mark.P1_LOST for j in judged[:hidden])
    assert all(f.p1_two and math.isnan(f.p1[0]) for f in found[:hidden])
    told = [f for f in found[hidden:] if math.isfinite(f.p1[0])]
    assert all(math.dist(f.p1, truth.p1) < 0.2 for f in told)
    assert len(told) == (12 if apart > 0.5 else 0)


@both
@pytest.mark.parametrize("apart", [0.3, 0.4, 0.5])
def test_the_one_seen_first_is_not_kept_where_two_share_a_p4(engine, apart):
    """A lid that opens on the wrong one shows it alone, with the P4 of both. When P1 comes too, the place may not decide."""
    cam, rng, state = camera(300, 280), np.random.default_rng(19), State(0.0, 0.0, 5.0, 3.6, -4.0)
    wrong, two = two_p1s(cam, EYE, state, apart, both=False), two_p1s(cam, EYE, state, apart)
    found, _ = look([simeyes.expose(cam, light, rng) for light in [wrong] * 4 + [two] * 6], engine)
    assert all(math.isfinite(f.p1[0]) for f in found[:4]), "alone it cannot be told from P1: what this test is about"
    assert all(math.isnan(f.p1[0]) and f.p1_two for f in found[4:])


@both
def test_p1_is_followed_when_a_second_spot_comes(engine):
    """By where it was in the image before, as long as it was there in each; once lost, it is not picked up again beside the other."""
    cam, rng, state = camera(300, 280), np.random.default_rng(20), State(0.0, 0.0, 5.0, 3.6, -4.0, p4_snr=0.0)
    eye = replace(EYE, p1_from_pupil_mm=(0.6, 0.0))
    one, two = simeyes.light(cam, eye, state), two_p1s(cam, eye, state, 0.7)
    none = simeyes.light(cam, replace(eye, p1_over_p4=0.0), state)
    found, judged = look([simeyes.expose(cam, light, rng) for light in (one, two, two, two, none, two, two, one)], engine)
    truth = simeyes.truth(cam, eye, state)
    assert [j.coarse_mark == Mark.GOOD for j in judged] == [True] * 4 + [False] * 3 + [True]
    assert all(math.dist(f.p1, truth.p1) < 0.2 for f in found if math.isfinite(f.p1[0]))
    assert [f.p1_two for f in found] == [False] * 5 + [True] * 2 + [False]


@both
def test_a_place_that_was_not_believed_is_not_kept(engine):
    """After a gap the first spot waits to be believed. If a second comes before it is, where the first one was says nothing."""
    cam, rng, state = camera(300, 280), np.random.default_rng(26), State(0.0, 0.0, 5.0, 3.6, -4.0, p4_snr=0.0)
    none = simeyes.light(cam, replace(EYE, p1_over_p4=0.0), state)
    wrong, two = two_p1s(cam, EYE, state, 0.7, both=False), two_p1s(cam, EYE, state, 0.7)
    lights = [simeyes.light(cam, EYE, state)] * 3 + [none] * 15 + [wrong] + [two] * 5
    found, judged = look([simeyes.expose(cam, light, rng) for light in lights], engine)
    assert math.isfinite(found[18].p1[0]) and judged[18].coarse_mark == Mark.NOT_BELIEVABLE
    assert all(f.p1_two and math.isnan(f.p1[0]) for f in found[19:])


@both
def test_p1_is_not_the_p4_of_another_spot(engine):
    """A second spot whose P4 should be just where P1 is: the brightest thing there is P1's own side, and told the wrong one to be P1. With the
    true P4 in view, it does not leave P1 in doubt either."""
    cam, rng, state = camera(400, 340), np.random.default_rng(27), State(0.0, 0.0, 6.0, 3.6, -4.0, p4_snr=0.0)
    truth = simeyes.truth(cam, EYE, state)
    a, b, c, d, e, f = Settings().p4_model
    to = np.subtract(truth.p1, truth.pupil) * UM / 1000 - (a, d)
    at = np.linalg.solve([[b, c], [e, f]], to) * 1000 / UM + truth.pupil
    for off in ((0.0, 0.0), (10.0, 0.0), (0.0, 12.0), (-8.0, -9.0)):  # px; its P4 is then looked for beside P1
        for snr in (0.0, 45.0):
            light = simeyes.light(cam, EYE, replace(state, p4_snr=snr))
            (rows, columns), spot = simeyes.spot(light.shape, at[0] + off[0], at[1] + off[1], EYE.p1_sigma_um / UM)
            light[rows, columns] += EYE.p1_over_p4 * 45 * simeyes.pupil_noise_e(cam, EYE) * spot
            found = look([simeyes.expose(cam, light, rng) for _ in range(4)], engine)[0]
            if snr:
                assert all(math.dist(f.p1, truth.p1) < 0.2 for f in found)
            else:
                assert all(f.p1_two and math.isnan(f.p1[0]) for f in found)


@both
def test_a_chance_bump_is_no_p4_to_tell_by(engine):
    """In one picture of thousands the noise near the wrong one's P4 place stood 6 noises high, and it was then followed for 0.6 s."""
    cam, state = camera(300, 280), State(0.0, 0.0, 5.0, 3.6, -4.0, p4_snr=0.0)
    truth = simeyes.truth(cam, EYE, state)
    at = finder.find(simeyes.expose(cam, simeyes.light(cam, EYE, replace(state, p4_snr=45.0)), np.random.default_rng(0)), UM, Settings()).p4
    seen = 0
    for snr in (6.0, 6.5, 7.0):
        light = two_p1s(cam, EYE, state, 0.7)
        (rows, columns), spot = simeyes.spot(light.shape, *at, EYE.p4_sigma_um / UM)
        light[rows, columns] += snr * simeyes.pupil_noise_e(cam, EYE) * spot
        found = look([simeyes.expose(cam, light, np.random.default_rng(k)) for k in range(12)], engine, alone=True)[0]
        seen += sum(f.p1_two for f in found)
        assert all(f.p4_height >= 8 * f.noise_dn and math.dist(f.p1, truth.p1) < 0.2 for f in found if math.isfinite(f.p1[0]))
    assert seen > 18


@both
@pytest.mark.parametrize("apart", [0.4, 0.7])
def test_no_signal_after_a_blink_in_which_the_eye_turned(engine, apart):
    """Where P1 was before the blink says nothing of where it is after: beside a second spot like it there is no signal."""
    cam, rng = camera(400, 300), np.random.default_rng(21)
    before, after = State(-6.0, 0.0, 5.0, 3.6, -4.0), State(6.0, 2.0, 5.0, 3.6, -4.0, p4_snr=0.0)
    lights = [simeyes.light(cam, EYE, before)] * 10 + [simeyes.light(cam, EYE, replace(before, lid_upper_mm=-3.5, lid_lower_mm=-4.0))] * 40
    first = len(lights)
    for turn in (0.0, math.pi):
        pictures = [simeyes.expose(cam, light, rng) for light in lights + [two_p1s(cam, EYE, after, apart, turn)] * 30]
        _, judged = look(pictures, engine)
        assert judged[9].coarse_mark == judged[9].fine_mark == Mark.GOOD
        assert all(j.coarse_mark != Mark.GOOD and j.fine_mark != Mark.GOOD for j in judged[first:])


@both
@pytest.mark.parametrize("apart", [0.06, 0.08, 0.10, 0.15, 0.20])
def test_two_spots_side_by_side_at_rest_are_not_p1(engine, apart):
    """To 0.10 mm apart they are one long spot, which a streak fits between them: 0.3 degrees wrong and called good. Farther apart they share
    one patch of full pixels, and a fit settles on one of the two, up to 2.7 degrees wrong: P1 is in the middle of its patch."""
    cam, rng, state = camera(300, 280), np.random.default_rng(22), State(0.0, 0.0, 5.0, 3.6, -4.0)
    for turn in (0.0, math.pi / 4, math.pi / 2):
        _, judged = look([simeyes.expose(cam, two_p1s(cam, EYE, state, apart, turn), rng) for _ in range(12)], engine)
        assert all(j.fine_mark != Mark.GOOD and j.coarse_mark != Mark.GOOD for j in judged)


@both
@pytest.mark.parametrize("snr", [0.0, 45.0])
@pytest.mark.parametrize("apart", [0.4, 0.8])
def test_p1_grown_into_one_patch_with_another_leaves_no_third_as_the_only_one(engine, snr, apart):
    """P1 in plain view, a neighbor 0.18 mm from it in the same patch of full pixels, and a third spot farther off. The patch was dropped, and the
    third was then the only one: up to 9 degrees wrong, and good. Along a row or a column the patch is longer than round; else it is not."""
    cam, rng, state = camera(340, 320), np.random.default_rng(29), replace(OPEN, pupil_mm=5.0, lid_upper_mm=3.6, lid_lower_mm=-4.0, p4_snr=snr)
    truth, height = simeyes.truth(cam, EYE, state), EYE.p1_over_p4 * 45 * simeyes.pupil_noise_e(cam, EYE)
    seen = simeyes.light(cam, EYE, state)
    for turn in (0.0, 0.8, math.pi / 2, 2.4):
        light = two_p1s(cam, EYE, state, 0.18, turn)
        at = truth.p1[0] + apart * 1000 / UM * math.cos(turn + 4), truth.p1[1] + apart * 1000 / UM * math.sin(turn + 4)
        (rows, columns), spot = simeyes.spot(light.shape, *at, EYE.p1_sigma_um / UM)
        light[rows, columns] += height * spot
        for before in (0, 4):
            pictures = [simeyes.expose(cam, one, rng) for one in [seen] * before + [light] * count(engine, False, 0, 16, 8)]
            found, judged = look(pictures, engine)
            assert all(j.coarse_mark == Mark.GOOD for j in judged[:before])
            for f, j in zip(found[before:], judged[before:], strict=True):
                assert not math.isfinite(f.p1[0]) or math.dist(f.p1, truth.p1) < 0.5, (turn, before)
                assert j.fine_mark != Mark.GOOD and j.coarse_mark != Mark.GOOD, (turn, before)


@both
def test_more_spots_than_are_looked_at_give_no_p1(engine):
    """Seven glints on the lid, one below them, and P1 the lowest: the ninth. Eight were kept, seven of them the lid's, and the eighth was the only one."""
    cam, rng, state = camera(400, 340), np.random.default_rng(30), State(0.0, 0.0, 5.0, 2.0, -4.0, p4_snr=0.0)
    truth, height = simeyes.truth(cam, EYE, state), EYE.p1_over_p4 * 45 * simeyes.pupil_noise_e(cam, EYE)
    for on_lid in (8, 7, 6, 0):
        light = simeyes.light(cam, EYE, state)
        places = [(truth.pupil[0] - 60 + 17 * k, truth.pupil[1] - 1.95 * 1000 / UM) for k in range(on_lid)] + [(truth.p1[0] + 25, truth.pupil[1] - 5)]
        for at in places:
            (rows, columns), spot = simeyes.spot(light.shape, *at, EYE.p1_sigma_um / UM)
            light[rows, columns] += height * spot
        found = look([simeyes.expose(cam, light, rng) for _ in range(4)], engine)[0]
        assert all(not math.isfinite(f.p1[0]) and f.p1_two for f in found), on_lid
    # And where there are eight, one of them with a P4 of its own, it is P1.
    shown = replace(state, p4_snr=45.0)
    light = simeyes.light(cam, EYE, shown)
    for k in range(7):
        (rows, columns), spot = simeyes.spot(light.shape, truth.pupil[0] - 60 + 20 * k, truth.pupil[1] - 1.95 * 1000 / UM, EYE.p1_sigma_um / UM)
        light[rows, columns] += height * spot
    found = look([simeyes.expose(cam, light, rng) for _ in range(4)], engine)[0]
    assert all(math.dist(f.p1, truth.p1) < 0.2 for f in found)


@both
def test_many_streaks_give_no_p1(engine):
    """Each takes long to fit, so the time is bounded: with more than two there is no signal, and the console is told of them."""
    cam, rng, state = camera(300, 280), np.random.default_rng(23), State(0.0, 0.0, 5.0, 3.6, -4.0)
    was = replace(state, az_deg=-1.0)
    truth = simeyes.truth(cam, EYE, was)
    for others, there in ((0, True), (4, False)):
        light = smeared(cam, EYE, state, (1.0, 0.0))
        for k in range(others):
            for part in range(12):
                at = truth.p1[0] + 20 * (-1) ** k + 0.25 * part, truth.p1[1] + 20 * (-1) ** (k // 2)
                (rows, columns), spot = simeyes.spot(light.shape, *at, EYE.p1_sigma_um / UM)
                light[rows, columns] += 600 / cam.dn_per_e * spot / spot.max()
        first = simeyes.light(cam, EYE, was)
        found = look([simeyes.expose(cam, one, rng) for one in (first, light)], engine)[0]
        assert math.isfinite(found[0].p1[0]) and math.isfinite(found[1].p1[0]) == there and found[1].p1_two != there


@both
def test_with_a_second_spot_what_is_called_good_is_right(engine):
    """Any two spots alike, 0.3 to 1.5 mm apart: from the start, or after a blink in which the eye turned or not, or come beside P1; P4 hidden
    and then in view, or in view all along. Missing is allowed; a coarse sample 1 degree off or a fine one 0.33 degrees off is not."""
    cam, rng, off = camera(400, 340), np.random.default_rng(24), {"coarse": [], "fine": []}
    for k in range(count(engine, False, 0, 60, 6)):
        there = lambda snr: State(rng.uniform(-9, 9), rng.uniform(-7, 7), size, 3.6, -4.0, p4_snr=snr)  # noqa: E731
        size, kind, snr = rng.uniform(3.5, 6.0), k % 3, 0.0 if k % 2 else 45.0
        state = there(snr)
        apart, turn = rng.uniform(0.3, 1.5), rng.uniform(0, 2 * math.pi)
        before = state if kind == 2 or k % 6 < 3 else there(45.0)
        shut = replace(before, lid_upper_mm=-3.5, lid_lower_mm=-4.0)
        plan = [] if kind == 0 else [(simeyes.light(cam, EYE, before), before, 6)]
        plan += [(simeyes.light(cam, EYE, shut), shut, 25)] if kind == 1 else []
        shown = replace(state, p4_snr=45.0)
        plan += [(two_p1s(cam, EYE, state, apart, turn), state, 20), (two_p1s(cam, EYE, shown, apart, turn), shown, 8)]
        truths = [simeyes.truth(cam, EYE, s) for _, s, n in plan for _ in range(n)]
        _, judged = look((simeyes.expose(cam, light, rng) for light, _, n in plan for _ in range(n)), engine)
        for j, t in zip(judged, truths, strict=True):
            for what, per_deg, true in (("coarse", 0.089, np.subtract(t.pupil, t.p1)), ("fine", 0.144, np.subtract(t.p1, t.p4))):
                if getattr(j, f"{what}_mark") == Mark.GOOD:
                    off[what].append(math.dist(getattr(j, what), true) * UM / 1000 / per_deg)
    assert min(len(off["coarse"]), len(off["fine"])) > 20
    assert max(off["coarse"]) < 1.0 and max(off["fine"]) < 0.33


OPEN = State(0.5, 0.2, 5.0, 3.6, -4.0)


@both
@pytest.mark.parametrize("peak", [140, 200, 255, 400])
def test_a_p1_that_fills_no_pixel_is_found_beside_its_p4(engine, peak):
    """Weakness A2: a P1 with less than a patch of full pixels was no candidate at all."""
    cam, rng, truth = camera(300, 280), np.random.default_rng(14), simeyes.truth(camera(300, 280), EYE, OPEN)
    found, judged = look([simeyes.expose(cam, p1_at_peak(cam, EYE, OPEN, peak), rng) for _ in range(6)], engine, alone=True)
    assert all(j.fine_mark == j.coarse_mark == Mark.GOOD for j in judged)
    assert max(math.dist(f.p1, truth.p1) for f in found) < 0.15 and all(f.p1_dim or peak == 400 for f in found)


@both
def test_a_p1_that_grows_dim_is_followed_without_p4_and_given_up_only_when_it_is_nearly_gone(engine):
    cam, rng, still = camera(300, 280), np.random.default_rng(15), replace(OPEN, p4_snr=0.0)
    peaks = [7000, 4000, 2300, 1400, 850, 520, 330, 220, 170, 145, 105, 105, 200]
    _, judged = look([simeyes.expose(cam, p1_at_peak(cam, EYE, still, peak), rng) for peak in peaks], engine)
    assert [j.coarse_mark for j in judged] == [Mark.GOOD] * 10 + [Mark.P1_LOST] * 3  # and once lost, no spot alone is taken for it
    _, judged = look([simeyes.expose(cam, p1_at_peak(cam, EYE, still, peak), rng) for peak in (7000, 145)], engine)
    assert [j.coarse_mark for j in judged] == [Mark.GOOD, Mark.P1_LOST], "all but gone at once: something else, for all that is known"


@both
def test_a_lamp_turned_down_at_once_does_not_lose_p1(engine):
    """To a third in one step, from a P1 that barely filled the range: P4 is a third as bright too. With P4 as bright as before, it is not P1."""
    cam, rng = camera(300, 280), np.random.default_rng(28)
    before = p1_at_peak(cam, EYE, replace(OPEN, p4_snr=60.0), 560)
    for snr, there in ((20.0, True), (60.0, False)):
        after = p1_at_peak(cam, EYE, replace(OPEN, p4_snr=snr), 210)
        found, judged = look([simeyes.expose(cam, light, rng) for light in [before] * 4 + [after] * 8], engine)
        assert all(j.coarse_mark == Mark.GOOD for j in judged[:4]) and not found[3].p1_dim
        assert [j.coarse_mark == Mark.GOOD for j in judged[4:]] == [there] * 8


@both
@pytest.mark.parametrize("snr", [0.0, 45.0])
def test_a_dim_spot_where_p1_was_is_not_p1(engine, snr):
    """P1 hidden, by a lash or a lid, and a dimmer spot near its place: up to 5.6 degrees wrong, and called good."""
    cam, rng, state = camera(300, 280), np.random.default_rng(25), replace(OPEN, p4_snr=snr)
    seen = simeyes.light(cam, EYE, state)
    hidden = simeyes.light(cam, replace(EYE, p1_over_p4=0.0), state)
    truth = simeyes.truth(cam, EYE, state)
    for apart in (0.0, 0.1, 0.2, 0.3, 0.4, 0.5):
        for peak in (100, 140, 200):
            light, turn = hidden.copy(), 2.1 * apart * 10
            at = truth.p1[0] + apart * 1000 / UM * math.cos(turn), truth.p1[1] + apart * 1000 / UM * math.sin(turn)
            (rows, columns), spot = simeyes.spot(light.shape, *at, EYE.p1_sigma_um / UM)
            light[rows, columns] += (peak - light[round(at[1]), round(at[0])] * cam.dn_per_e - simeyes.black_dn(cam)) / cam.dn_per_e * spot / spot.max()
            _, judged = look([simeyes.expose(cam, one, rng) for one in [seen] * 3 + [light] * 6], engine)
            assert [j.coarse_mark == Mark.GOOD for j in judged] == [True] * 3 + [False] * 6, (apart, peak)
            assert not any(j.fine_mark == Mark.GOOD for j in judged[3:])


@both
def test_only_a_believed_p1_says_how_bright_p1_is(engine):
    """Far from P1 a full glint is seen alone in one image: too far to be believed. A dim P1 with its P4 is held to the last believed, and is there again
    at once; held to the glint, it was lost until a restart."""
    cam, rng = camera(340, 320), np.random.default_rng(31)
    dim, truth = p1_at_peak(cam, EYE, OPEN, 200), simeyes.truth(cam, EYE, OPEN)
    glint = two_p1s(cam, EYE, OPEN, 1.0, both=False)
    found, judged = look([simeyes.expose(cam, light, rng) for light in [dim] * 6 + [glint] + [dim] * 6], engine)
    assert found[6].p1_height > 10 * found[5].p1_height and judged[6].coarse_mark == Mark.NOT_BELIEVABLE
    assert all(j.coarse_mark == Mark.GOOD for j in judged[:6] + judged[8:]) and all(math.dist(f.p1, truth.p1) < 0.2 for f in found[7:])
    assert not any(f.p1_too_dim for f in found)


@both
def test_how_bright_p1_was_outlasts_images_without_an_eye(engine):
    """A dim spot beside a P4 as bright as before is no P1, also after images in which nothing at all was found."""
    cam, rng = camera(300, 280), np.random.default_rng(32)
    nothing = np.zeros((cam.height_px, cam.width_px), np.uint8)
    seen, dim = simeyes.light(cam, EYE, OPEN), p1_at_peak(cam, EYE, OPEN, 200)
    pictures = [simeyes.expose(cam, seen, rng) for _ in range(4)] + [nothing] * 12 + [simeyes.expose(cam, dim, rng) for _ in range(12)]
    found, judged = look(pictures, engine)
    assert judged[3].fine_mark == Mark.GOOD and all(is_nothing(f) for f in found[4:16])
    assert all(j.fine_mark == j.coarse_mark == Mark.P1_LOST for j in judged[4:])
    assert all(f.p1_too_dim and not f.p1_two for f in found[16:]) and not any(f.p1_too_dim for f in found[:16])


@both
def test_too_dim_is_said_only_of_a_spot_with_a_p4_of_its_own_and_where_there_is_no_p1(engine):
    """P1 hidden, a dim glint 0.1 or 0.9 mm from its place. Only the near one has P4 where its own should be: "too dim" is said of it. A glint
    beside a dim P1 is refused for its brightness only, and that is said when P1 is hidden, not when it is there."""
    cam, rng = camera(340, 320), np.random.default_rng(36)
    truth, seen = simeyes.truth(cam, EYE, OPEN), simeyes.light(cam, EYE, OPEN)

    def beside(light, apart, peak):
        light, at = light.copy(), (truth.p1[0] + apart * 1000 / UM, truth.p1[1])
        (rows, columns), spot = simeyes.spot(light.shape, *at, EYE.p1_sigma_um / UM)
        light[rows, columns] += (peak - light[round(at[1]), round(at[0])] * cam.dn_per_e - simeyes.black_dn(cam)) / cam.dn_per_e * spot / spot.max()
        return light

    hidden = simeyes.light(cam, replace(EYE, p1_over_p4=0.0), OPEN)
    for apart, said in ((0.1, True), (0.9, False)):
        found = look([simeyes.expose(cam, one, rng) for one in [seen] * 4 + [beside(hidden, apart, 200)] * 6], engine)[0]
        assert all(not math.isfinite(f.p1[0]) for f in found[4:]) and [f.p1_too_dim for f in found] == [False] * 4 + [said] * 6, apart
    before, dim = (p1_at_peak(cam, EYE, OPEN, peak) for peak in (340, 230))
    for light, there in ((beside(dim, 0.3, 160), True), (beside(hidden, 0.3, 160), False)):
        found = look([simeyes.expose(cam, one, rng) for one in ([before] * 3 + [light]) * 4], engine)[0]
        assert [math.isfinite(f.p1[0]) for f in found[3::4]] == [there] * 4 and [f.p1_too_dim for f in found[3::4]] == [not there] * 4
        assert not there or all(math.dist(f.p1, truth.p1) < 0.2 and f.p1_dim for f in found[3::4])


@both
def test_only_a_p4_that_tells_says_how_bright_p4_is(engine):
    """P4 all but gone in the image before the lamp is turned down: what P4 dims from is what it was when it was last seen well."""
    cam, rng = camera(300, 280), np.random.default_rng(33)
    before, faint = (p1_at_peak(cam, EYE, replace(OPEN, p4_snr=snr), 560) for snr in (60.0, 6.5))
    after = p1_at_peak(cam, EYE, replace(OPEN, p4_snr=20.0), 210)
    found, judged = look([simeyes.expose(cam, light, rng) for light in [before] * 4 + [faint] * 3 + [after] * 8], engine)
    assert any(math.isfinite(f.p4[0]) for f in found[4:7]) and all(f.p4_height < 8 * f.noise_dn for f in found[4:7] if math.isfinite(f.p4[0]))
    assert all(j.coarse_mark == Mark.GOOD for j in judged)


@both
def test_how_near_is_where_p1_was(engine):
    """P1 hidden and P4 too. Of two other spots neither is P1 if the nearer is 0.35 mm from its place, though the next is far; nor if it is 0.2 mm
    from it and the next hardly farther. A dim one 0.3 mm from the place of a dim P1 is not P1 either, and one 0.08 mm from it is."""
    cam, rng, state = camera(340, 320), np.random.default_rng(34), replace(OPEN, p4_snr=0.0)
    truth, height = simeyes.truth(cam, EYE, state), EYE.p1_over_p4 * 45 * simeyes.pupil_noise_e(cam, EYE)
    seen, hidden = simeyes.light(cam, EYE, state), simeyes.light(cam, replace(EYE, p1_over_p4=0.0), state)

    def beside(light, right_mm, much):
        out = light.copy()
        (rows, columns), spot = simeyes.spot(out.shape, truth.p1[0] + right_mm * 1000 / UM, truth.p1[1], EYE.p1_sigma_um / UM)
        out[rows, columns] += much * spot
        return out

    for places, there in (((0.35, -1.2), False), ((0.2, -0.26), False), ((0.05, -0.6), True)):
        both_there = beside(beside(hidden, places[0], height), places[1], height)
        found = look([simeyes.expose(cam, light, rng) for light in (seen, seen, seen, both_there)], engine)[0]
        assert math.isfinite(found[3].p1[0]) == there and found[3].p1_two != there, places
    full = [simeyes.expose(cam, p1_at_peak(cam, EYE, state, peak), rng) for peak in (400, 260, 180)]  # it grows dim, and is followed
    for right_mm, there in ((0.3, False), (0.08, True)):
        found = look([*full, simeyes.expose(cam, beside(hidden, right_mm, 140 / cam.dn_per_e), rng)], engine)[0]
        assert found[2].p1_dim and math.isfinite(found[3].p1[0]) == there, right_mm


@both
def test_a_dim_p1_s_pupil_is_kept_beside_a_dark_place_with_a_full_glint(engine):
    """XY-091's near look stops at the pupil it finds only where P1 is with it, which a dim P1 is too."""
    cam, rng, pictures = camera(440, 400), np.random.default_rng(17), []
    light, truth = p1_at_peak(cam, EYE, OPEN, 200), simeyes.truth(cam, EYE, OPEN)
    down, across = np.mgrid[0 : cam.height_px, 0 : cam.width_px]
    beside = light.copy()
    at = truth.pupil[0] - 150, truth.pupil[1]
    beside[(across - at[0]) ** 2 + (down - at[1]) ** 2 < 50**2] = EYE.pupil_level_e
    (rows, columns), spot = simeyes.spot(light.shape, *at, 40 / UM)
    beside[rows, columns] += 7000 / cam.dn_per_e * spot / spot.max()
    pictures = [simeyes.expose(cam, one, rng) for one in (light, beside, beside, beside)]
    found, _ = look(pictures, engine)
    assert all(math.dist(f.pupil, truth.pupil) < 1 and math.dist(f.p1, truth.p1) < 0.2 for f in found)


@both
@sizes
def test_p4_is_never_taken_for_a_p1_that_is_hidden(engine, full):
    """Not alone, and not just after P1 was seen."""
    cam, rng, pictures = camera(440, 400), np.random.default_rng(16), []
    for k in range(count(engine, full, 500, 60, 12)):
        state = State(rng.uniform(-10, 10), rng.uniform(-8, 8), rng.uniform(2, 7), 3.6, -4.0, p4_snr=float(rng.choice([12, 45, 90, 180])))
        eye = replace(EYE, texture_seed=k % 20)
        pictures += [simeyes.render(cam, eye, state, rng)[0]]
        pictures += [simeyes.render(cam, replace(eye, p1_over_p4=0.0), state, rng)[0] for _ in range(2)]
    _, judged = look(pictures, engine)
    assert all(j.coarse_mark != Mark.GOOD for k, j in enumerate(judged) if k % 3)


@both
def test_p1_s_brightness_is_measured_one_way(engine):
    """The lamp's warning (welfare item 2) compares P1's height from image to image, so it is the round bell's whichever fit
    places P1 (XY-037): on a round, full P1 the square fits as well by chance in about 3 pictures of 10, and says 5% less."""
    cam, rng = camera(220, 220), np.random.default_rng(38)
    light = simeyes.light(cam, EYE, State(0.0, 0.0, 4.0, 5.0, -5.0))
    pictures = [simeyes.expose(cam, light, rng) for _ in range(count(engine, False, 0, 24, 12))]
    for picture, found in zip(pictures, look(pictures, engine)[0], strict=True):
        own = finder._Look(picture, cam.um_per_px, Settings())
        bell = own.fit(found.p1, own.half(own.s.p1_patch_mm), found.noise_dn, leave_full_out=True)
        assert found.p1_height == pytest.approx(bell.height, rel=0.002)


@both
def test_nothing_is_found_where_nothing_is(engine):
    rng = np.random.default_rng(14)
    shape = (340, 400)
    pictures = [
        np.zeros(shape, np.uint8), np.full(shape, 255, np.uint8), np.full(shape, 90, np.uint8),
        *(rng.integers(0, 256, shape, dtype=np.uint8) for _ in range(5)),
        *(np.clip(rng.normal(30, 3, shape).round(), 0, 255).astype(np.uint8) for _ in range(5)),
        np.where(np.add.outer(np.arange(340), np.arange(400)) // 40 % 2, 60, 110).astype(np.uint8),
    ]
    for k, f in enumerate(look(pictures, engine, alone=True)[0][:-1]):
        assert is_nothing(f), k


def test_a_picture_of_another_kind_is_refused():
    for wrong in (np.zeros((50, 50)), np.zeros((50, 50, 3), np.uint8), np.zeros(50, np.uint8)):
        with pytest.raises(ValueError):
            finder.find(wrong, 30.0, Settings())
    with pytest.raises(ValueError):
        finder.find(np.zeros((50, 50), np.uint8), 0.0, Settings())


@pytest.mark.parametrize("wrong", [
    dict(shrink=1), dict(fit_steps=0), dict(pupil_rays=8), dict(full_dn=0), dict(full_dn=256),
    dict(p4_model=(0, 0, 0, 0, 0)), dict(p4_model=(math.nan, 0, 0, 0, 0, 0)), dict(p4_search_mm=0.0),
    dict(p1_reach_mm=math.nan), dict(pupil_mm=(5.0, 2.0)), dict(p1_full_mm=(0.5, 0.2)),
])
def test_settings_that_cannot_work_are_refused(wrong):
    with pytest.raises(ValueError):
        Settings(**wrong)


def test_both_sides_start_from_the_same_settings():
    ours = {**vars(Settings()), **vars(Limits())}
    assert cpp_defaults() == {name: list(v) if isinstance(v, tuple) else v for name, v in ours.items()}


# ------------------------------------------------------------------------------------- one animal's model


def _found_at(gaze, eye, cam=camera(800, 620)):
    truths = [simeyes.truth(cam, eye, replace(OPEN, az_deg=az, el_deg=el)) for az, el in gaze]
    return [Found(pupil=t.pupil, p1=t.p1, p4=t.p4) for t in truths]


def test_the_model_of_one_animal_is_learned():
    """From pictures of a macaque's eye; the default is the simulated person's."""
    assert finder.learn_p4_model(_found_at(GAZE, EYE), UM) == pytest.approx(Settings().p4_model, abs=0.005)
    eye = replace(Eye.macaque(), p4_from_pupil_mm=(0.3, -0.2))
    a, b, c, d, e, f = finder.learn_p4_model([*_found_at(GAZE, eye), Found()], UM)
    for found in _found_at([(7, -3), (-9, 6)], eye):
        u, v = (np.subtract(found.p1, found.pupil) * UM / 1000).tolist()
        place = np.add(found.pupil, (a + b * u + c * v, d + e * u + f * v) / np.float64(UM / 1000))
        assert math.dist(place, found.p4) < 0.2


@pytest.mark.parametrize("gaze", [
    [(k, k) for k in range(9)],  # too few
    [(k, 0) for k in range(-10, 10)],  # never up or down
    [(0.1 * k, 0.1 * (k % 3)) for k in range(20)],  # hardly moves
])
def test_too_little_to_learn_from_is_refused(gaze):
    with pytest.raises(ValueError):
        finder.learn_p4_model(_found_at(gaze, EYE), UM)
