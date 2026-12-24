"""Good, or not good and why: each rule, on simulated pictures judged by both sides.

The blink numbers are the design's §8 test 4, on simulated eyes only. Times are in ms and distances in mm
at the eye, so what turns on time is tested at 500 pictures a second as well as 1000.
"""

from __future__ import annotations

import math
from dataclasses import replace

import numpy as np
import pytest
from pictures import UM, both, camera, count, judge, look, sizes

from wl_xgaze import simeyes, simmotion
from wl_xgaze.finder import Found
from wl_xgaze.live import EyeSample, Mark, SaidBy
from wl_xgaze.simeyes import Eye, State
from wl_xgaze.validity import Judge, Limits, pad

rates = pytest.mark.parametrize("rate", [500, 1000])

AROUND = camera(400, 340)  # 12 x 10 mm
EYE = Eye()
OPEN = State(0.0, 0.0, pupil_mm=5.0, lid_upper_mm=3.6, lid_lower_mm=-4.0)

#: What the finder gives for an eye with nothing wrong, 30 um a pixel.
WELL = Found(
    pupil=(200.0, 170.0), axes_px=(167.0, 137.0), angle_rad=0.0, rays_used=64, p1=(194.6, 197.5), p1_height=7200.0,
    p1_sigma_px=1.33, p1_misfit=1.1, p4=(218.9, 156.5), p4_height=90.0, p4_sigma_px=1.07, p4_misfit=1.0, noise_dn=2.0,
    lid_upper_mm=3.6, lid_lower_mm=-4.0,
)
NONE = (math.nan, math.nan)


def _marks(judged):
    return [(j.fine_mark, j.coarse_mark) for j in judged]


def _judge_all(found, rate=1000, limits=Limits(), pulses=None):
    judge = Judge(limits, rate)
    return [judge.judge(f, UM, k) for f, k in zip(found, pulses or range(len(found)), strict=True)]


# ------------------------------------------------------------------------------------- one case for each


@both
def test_each_reason_has_its_case(engine):
    rng = np.random.default_rng(0)

    def shown(*states, eye=EYE):
        return look([simeyes.render(AROUND, eye, s, rng)[0] for s in states], engine)[1][-1]

    def gone(position, confidence):
        return all(map(math.isnan, position)) and confidence == 0

    good = shown(OPEN)
    truth = simeyes.truth(AROUND, EYE, OPEN)
    assert _marks([good]) == [(Mark.GOOD, Mark.GOOD)]
    assert good.fine == pytest.approx(np.subtract(truth.p1, truth.p4), abs=0.15)
    assert good.coarse == pytest.approx(np.subtract(truth.pupil, truth.p1), abs=0.3)
    assert good.pupil_mm == pytest.approx(5.0, rel=0.02)
    assert good.fine_confidence == pytest.approx(1 - 8 / 45, abs=0.03) and good.coarse_confidence == 1

    blink = shown(replace(OPEN, lid_upper_mm=0.8))
    assert _marks([blink]) == [(Mark.BLINK, Mark.BLINK)]
    assert gone(blink.fine, blink.fine_confidence) and gone(blink.coarse, blink.coarse_confidence)

    no_p1 = shown(OPEN, eye=replace(EYE, p1_over_p4=0.0))
    assert _marks([no_p1]) == [(Mark.P1_LOST, Mark.P1_LOST)]
    assert gone(no_p1.fine, no_p1.fine_confidence) and gone(no_p1.coarse, no_p1.coarse_confidence)
    assert no_p1.pupil_mm == pytest.approx(5.0, rel=0.02)

    no_p4 = shown(replace(OPEN, p4_snr=0.0))
    assert _marks([no_p4]) == [(Mark.P4_LOST, Mark.GOOD)]
    assert gone(no_p4.fine, no_p4.fine_confidence)
    assert no_p4.coarse == pytest.approx(good.coarse, abs=0.3)

    slit = replace(OPEN, pupil_mm=7.0, lid_upper_mm=0.75, lid_lower_mm=-0.75)
    level = replace(EYE, p1_from_pupil_mm=(-0.5, 0.1), p4_from_pupil_mm=(0.35, -0.1))
    no_pupil = look([simeyes.render(AROUND, level, slit, rng)[0]], engine)[1][-1]
    assert no_pupil.coarse_mark == Mark.PUPIL_LOST and gone(no_pupil.coarse, no_pupil.coarse_confidence)
    assert no_pupil.fine_mark == Mark.P4_LOST  # nothing says where to look for it, this being the first

    jumped = shown(OPEN, replace(OPEN, az_deg=8.0))
    assert _marks([jumped]) == [(Mark.NOT_BELIEVABLE, Mark.NOT_BELIEVABLE)]
    assert gone(jumped.fine, jumped.fine_confidence) and gone(jumped.coarse, jumped.coarse_confidence)


def test_p1_s_place_is_good_for_the_very_next_image_only():
    """`finder.find`'s `held`. One missed image, and where P1 was says nothing. `finder_test.cpp` asks the same of the C++."""
    judge, lost = Judge(Limits(), 500), replace(WELL, p1=NONE)
    assert not judge.p1_held(0) and not judge.p1_held(1)
    judge.judge(WELL, UM, 7)
    assert [pulse for pulse in range(1, 2000) if judge.p1_held(pulse)] == [8]
    judge.judge(lost, UM, 8)
    assert not any(judge.p1_held(pulse) for pulse in range(12))
    judge.judge(WELL, UM, 9)
    assert judge.p1_held(10)
    judge.judge(replace(WELL, p1=(100.0, 100.0)), UM, 10)  # found, and not believed
    assert not judge.p1_held(11)
    judge.judge(WELL, UM, 3)  # the count starts over
    assert [pulse for pulse in range(20) if judge.p1_held(pulse)] == [4]


def test_a_lost_pupil_leaves_fine_alone():
    e = _judge_all([replace(WELL, pupil=NONE, axes_px=NONE, angle_rad=math.nan, lid_upper_mm=math.nan,
                            lid_lower_mm=math.nan)])[0]
    assert (e.fine_mark, e.coarse_mark) == (Mark.GOOD, Mark.PUPIL_LOST)
    assert e.fine == pytest.approx((-24.3, 41.0)) and all(map(math.isnan, e.coarse))
    assert e.p1 == WELL.p1


@pytest.mark.parametrize("wrong, mark", [
    (dict(p4_height=15.0), Mark.P4_LOST), (dict(p4_sigma_px=2.1), Mark.P4_LOST), (dict(p4_misfit=3.1), Mark.P4_LOST),
    (dict(p4_sigma_px=0.47), Mark.P4_LOST), (dict(p4_sigma_px=0.52), Mark.GOOD),  # 0.015 mm is 0.5 px
    (dict(p4=(270.0, 170.0)), Mark.GOOD), (dict(p4=(279.5, 170.0)), Mark.P4_LOST),  # the pupil ends at 283.5
    (dict(p4=(200.0, 235.0)), Mark.P4_LOST),  # and at 238.5
    (dict(p4=(194.6, 185.0)), Mark.P4_LOST), (dict(p4=(194.6, 183.0)), Mark.GOOD),  # 13.3 px is 0.4 mm
    (dict(p1_sigma_px=1.7), Mark.P1_LOST), (dict(p1_misfit=10.1), Mark.P1_LOST),
    (dict(p4=NONE, p4_height=math.nan, p4_sigma_px=math.nan, p4_misfit=math.nan), Mark.P4_LOST),
])
def test_what_each_limit_refuses(wrong, mark):
    e = _judge_all([replace(WELL, **wrong)])[0]
    assert e.fine_mark == mark
    assert e.coarse_mark == (Mark.P1_LOST if mark == Mark.P1_LOST else Mark.GOOD)
    assert math.isnan(e.fine[0]) == (mark != Mark.GOOD) and (e.fine_confidence > 0) == (mark == Mark.GOOD)
    assert math.isnan(e.p1[0]) == (mark == Mark.P1_LOST)


def test_a_sample_says_it_was_measured_under_lamp_1():
    e = _judge_all([WELL])[0]
    assert isinstance(e, EyeSample) and (e.said_by, e.lamp) == (SaidBy.MEASURED, 1)
    assert math.isnan(e.torsion_deg) and (e.lid_upper_mm, e.lid_lower_mm) == (3.6, -4.0)


@both
def test_the_limits_are_in_mm(engine):
    """The same eye, seen at three scales: the same marks, whatever happens to it."""
    states = [
        OPEN, replace(OPEN, p4_snr=5.0), OPEN, replace(OPEN, p4_snr=0.0), replace(OPEN, az_deg=0.5),
        replace(OPEN, az_deg=6.0, el_deg=-3.0),  # too far in 1 ms
        *[replace(OPEN, lid_upper_mm=2.6 - 0.2 * k) for k in range(12)], replace(OPEN, lid_upper_mm=-2.0),
    ]
    near_p1 = [replace(OPEN, az_deg=5.0, el_deg=-8.0, p4_extra_um=(0.0, -60.0 * k)) for k in range(6)]
    near_edge = [replace(OPEN, pupil_mm=1.6 + 0.2 * k) for k in range(7)]

    def marks(um):
        cam, rng = camera(round(400 * UM / um), round(340 * UM / um), um), np.random.default_rng(1)

        def run(of, alone=False):
            return _marks(look([simeyes.render(cam, EYE, s, rng)[0] for s in of], engine, um, alone=alone)[1])

        return run(states), run(near_p1, alone=True), run(near_edge, alone=True)

    at_30 = marks(30.0)
    assert {m[0] for part in at_30 for m in part} == {Mark.GOOD, Mark.BLINK, Mark.P4_LOST, Mark.NOT_BELIEVABLE}
    for part in at_30[1:]:  # both sides of each limit were tried
        assert {m[0] for m in part} == {Mark.GOOD, Mark.P4_LOST}
    assert marks(23.0) == at_30 == marks(34.0)


# ------------------------------------------------------------------------------------- time


@both
@rates
def test_a_fast_saccade_is_believed(engine, rate):
    """20 degrees with a peak of 900 degrees/s, a macaque's eye: 0.11 mm/ms on the fine signal."""
    eye, cam, rng = Eye.macaque(), camera(480, 380), np.random.default_rng(2)
    long_ms = 1.875 * 20 / 0.9  # a minimum-jerk path's peak is 1.875 times its mean
    ms = np.arange(-5, long_ms + 5, 1000 / rate)
    s = np.clip(ms / long_ms, 0, 1)
    az = -10 + 20 * s**3 * (10 - 15 * s + 6 * s**2)
    assert np.diff(az).max() * rate == pytest.approx(900, rel=0.02)
    states = [State(a, -4.0, 5.0, 3.6, -4.0) for a in az.tolist()]
    judged = look((simeyes.render(cam, eye, st, rng)[0] for st in states), engine, rate_hz=float(rate))[1]
    assert all(Mark.NOT_BELIEVABLE not in pair for pair in _marks(judged))
    assert sum(j.fine_mark == 0 for j in judged) > 0.9 * len(judged)


@rates
def test_a_jump_is_not_believed_until_there_was_time_for_it(rate):
    """1 mm in 1 ms cannot be; 1 mm since it was last good 9 ms ago can."""
    aside = replace(WELL, p1=(WELL.p1[0] + 1 / 0.03, WELL.p1[1]))  # 1 mm
    got = _marks(_judge_all([WELL, WELL] + [aside] * 12, rate))[1:]
    step = 1000 / rate
    for k, pair in enumerate(got):
        believed = k == 0 or k * step > 1 / 0.12
        assert pair == ((Mark.GOOD,) * 2 if believed else (Mark.NOT_BELIEVABLE,) * 2), k


@both
@pytest.mark.parametrize("rate", [250, 500, 1000])
def test_one_wrong_value_after_a_gap_binds_nothing(engine, rate):
    """Weakness A8: after 0.2 s without P1 one value 1 mm off was called good, and the true ones after it refused for 8 ms."""
    lost, wrong = replace(WELL, p1=NONE), replace(WELL, p1=(WELL.p1[0] + 1 / 0.03, WELL.p1[1]))
    before = [WELL] * 20 + [lost] * (rate // 5)
    good, no = (Mark.GOOD,) * 2, (Mark.NOT_BELIEVABLE,) * 2
    assert _marks(judge([*before, wrong, WELL, WELL, WELL], engine, rate_hz=rate))[-4:] == [no, no, good, good]
    # A true one costs that one image; and the next must come soon, or it says as little.
    assert _marks(judge([*before, WELL, WELL, WELL], engine, rate_hz=rate))[-3:] == [no, good, good]
    assert _marks(judge([*before, WELL, *[lost] * (rate // 50), WELL, WELL], engine, rate_hz=rate))[-2:] == [no, good]


@both
def test_a_gap_is_10_ms_and_more_than_one_image(engine):
    marks = lambda rate, gap: _marks(judge([WELL] * 3, engine, rate_hz=rate, pulses=[0, 1, 1 + gap]))[-1][0]  # noqa: E731
    assert [marks(1000, gap) for gap in (1, 9, 10)] == [Mark.GOOD, Mark.GOOD, Mark.NOT_BELIEVABLE]
    assert [marks(500, gap) for gap in (4, 5)] == [Mark.GOOD, Mark.NOT_BELIEVABLE]
    assert [marks(50, gap) for gap in (1, 2)] == [Mark.GOOD, Mark.NOT_BELIEVABLE], "at 50 a second every image is 20 ms after the last"


@both
@pytest.mark.parametrize(("apart_ms", "mark"), [(9, Mark.GOOD), (10, Mark.NOT_BELIEVABLE), (50, Mark.NOT_BELIEVABLE)])
def test_while_images_keep_coming_10_ms_apart_there_is_no_signal(engine, apart_ms, mark):
    """"Give no eye position" (the PI, 2026-12-24; docs/decisions.md): each value waits, and the next comes too late to agree with it."""
    late = [apart_ms * k for k in range(201)]
    again = [late[-1] + 20 + k for k in range(20)]  # they come in time again: one image, and then good
    marks = _marks(judge([WELL] * 221, engine, rate_hz=1000, pulses=late + again))
    assert marks == [(Mark.GOOD,) * 2] + [(mark,) * 2] * 200 + [(Mark.NOT_BELIEVABLE,) * 2] + [(Mark.GOOD,) * 2] * 19


@both
def test_a_wrong_first_value_of_all_is_soon_left(engine):
    wrong = replace(WELL, p1=(WELL.p1[0] + 1 / 0.03, WELL.p1[1]))
    assert _marks(judge([wrong, WELL, WELL, WELL], engine)) == [(Mark.GOOD,) * 2, (Mark.NOT_BELIEVABLE,) * 2, (Mark.GOOD,) * 2, (Mark.GOOD,) * 2]


def test_fine_and_coarse_are_believed_each_by_itself():
    aside = replace(WELL, p4=(WELL.p4[0] + 10, WELL.p4[1]))  # 0.3 mm
    assert _marks(_judge_all([WELL, aside])) == [(Mark.GOOD, Mark.GOOD), (Mark.NOT_BELIEVABLE, Mark.GOOD)]
    aside = replace(WELL, pupil=(WELL.pupil[0] + 10, WELL.pupil[1]))
    assert _marks(_judge_all([WELL, aside]))[1] == (Mark.GOOD, Mark.NOT_BELIEVABLE)


def test_a_pulse_that_does_not_rise_starts_over():
    """After a restart of the count nothing from before is held against the eye."""
    aside = replace(WELL, p1=(WELL.p1[0] + 60, WELL.p1[1]))
    assert _marks(_judge_all([WELL, aside], pulses=[500, 3]))[1] == (Mark.GOOD, Mark.GOOD)
    assert _marks(_judge_all([WELL, aside, aside], pulses=[500, 600, 601]))[1:] == [(Mark.NOT_BELIEVABLE,) * 2, (Mark.GOOD,) * 2]
    assert _marks(_judge_all([WELL, aside], pulses=[500, 501]))[1] == (Mark.NOT_BELIEVABLE,) * 2


# ------------------------------------------------------------------------------------- blinks


def _blinks(n, rate, seed):
    """`n` blinks' states, each with open eyes before and after, in turn whole, three quarters and half;
    and where the gaze is differs. Half: the lid comes down to the pupil's center and no further."""
    out, rng = [], np.random.default_rng(seed)
    while len(out) < n:
        states = simmotion.trace(30, rate, rng, saccades=False)
        upper = np.array([s.lid_upper_mm for s in states])
        moving = np.flatnonzero(upper < simmotion.LID_UPPER_MM)
        parts = np.split(moving, np.flatnonzero(np.diff(moving) > 1) + 1) if len(moving) else []
        for part in parts:
            before, after = part[0] - rate // 25, part[-1] + rate // 25
            if len(part) < 0.15 * rate or before < 0 or after >= len(states):
                continue
            az, el = rng.uniform(-4, 4, 2)
            deep = (1.0, 0.75, 0.55)[len(out) % 3]
            lids = simmotion.LID_UPPER_MM - deep * (simmotion.LID_UPPER_MM - upper[before:after])
            out.append([
                replace(s, az_deg=s.az_deg + az, el_deg=s.el_deg + el, lid_upper_mm=lid,
                        lid_lower_mm=min(s.lid_lower_mm, lid))
                for s, lid in zip(states[before:after], lids.tolist(), strict=True)
            ])
    return out[:n]


def _split(flat, like):
    ends = np.cumsum([len(part) for part in like])
    return [flat[end - len(part) : end] for part, end in zip(like, ends, strict=True)]


@both
@sizes
@rates
def test_blinks_are_marked(engine, full, rate):
    """And each by the time the lid has been on the pupil for 10 ms, as one unbroken blink, in coarse: fine may
    be back while the lid all but rests clear of P4 (XY-020)."""
    n = count(engine, full, 200, 6, 1)
    cam, rng = camera(300, 300), np.random.default_rng(3)
    blinks = _blinks(n, rate, rate)
    states = [s for part in blinks for s in part]
    found, _ = look((simeyes.render(cam, EYE, s, rng)[0] for s in states), engine, rate_hz=float(rate))
    marked = covered = good = broken = 0
    for part, seen in zip(blinks, _split(found, blinks), strict=True):
        judged = _judge_all(seen, rate)  # each blink is the first of an eye: there is no second before it
        is_blink = np.array([e.fine_mark == Mark.BLINK for e in judged])
        on_pupil = np.array([simeyes.truth(cam, EYE, s).blinking for s in part])
        center = np.array([s.lid_upper_mm <= 0 for s in part])
        covered += center.sum()
        good += sum(Mark.GOOD in (e.fine_mark, e.coarse_mark) for e, c in zip(judged, center, strict=True) if c)
        if is_blink.any():
            marked += 1
            late = (np.flatnonzero(is_blink)[0] - np.flatnonzero(on_pupil)[0]) * 1000 / rate
            assert 0 <= late <= 10
            away = np.array([e.coarse_mark != Mark.GOOD for e in judged])
            assert away[is_blink].all() and not away[-1]
            broken += np.count_nonzero(np.diff(away.astype(int)) == 1) != 1
    assert marked >= 0.99 * n and broken <= 0.01 * n
    assert covered > 10 * n * rate / 1000 and good <= 0.01 * covered


@both
@sizes
def test_open_eyes_are_not_called_blinking(engine, full):
    """At most 1 false blink in 10 minutes of looking around. 100 pictures a second here, to look long:
    every limit is a time, not a count."""
    seconds = count(engine, full, 600, 12, 2)
    cam, rng = camera(420, 380), np.random.default_rng(4)
    states = simmotion.trace(seconds, 100, rng, blinks=False, jitter=False)
    judged = look((simeyes.render(cam, EYE, s, rng)[0] for s in states), engine, rate_hz=100.0)[1]
    blink = np.array([j.fine_mark == Mark.BLINK for j in judged])
    assert np.count_nonzero(np.diff(np.r_[0, blink]) == 1) <= (1 if seconds == 600 else 0)
    assert sum(j.coarse_mark == 0 for j in judged) > 0.98 * len(judged)


def _lid(upper, lower=-4.0):
    return replace(WELL, lid_upper_mm=upper, lid_lower_mm=lower)


@rates
def test_a_fast_lid_is_a_blink_before_it_reaches_the_pupil(rate):
    """The other half of the rule: the opening falls by 30% of its usual 8.8 mm within 10 ms. The pupil's
    edge is 2.06 mm up, so at 2.1 mm nothing of it is hidden."""
    steps = round(8 * rate / 1000)
    fast = [_lid(4.8 - 2.7 * k / steps) for k in range(steps + 1)]  # 4.8 to 2.1 mm in 8 ms
    still = [_lid(4.8)] * 50
    assert _marks(_judge_all(still + fast, rate))[-1] == (Mark.BLINK, Mark.BLINK)
    slow = [_lid(4.8 - 2.7 * k / rate * 20) for k in range(rate // 20)]  # the same in 50 ms
    assert all(Mark.BLINK not in pair for pair in _marks(_judge_all(still + slow, rate)))


@rates
def test_a_blink_ends_10_ms_after_the_lids_are_open(rate):
    step = 1000 / rate
    seen = [_lid(3.6)] * 100 + [_lid(0.5)] * 20 + [_lid(3.6)] * 50
    blink = [e.fine_mark == Mark.BLINK for e in _judge_all(seen, rate)]
    assert not any(blink[:100]) and all(blink[100:120])
    assert blink[100:].index(False) == 19 + 10 / step
    # The same where the lower lid is out of view.
    out = [replace(f, lid_lower_mm=math.nan) for f in seen]
    assert [e.fine_mark == Mark.BLINK for e in _judge_all(out, rate)] == blink
    # Half open is not open: the opening must be back to 70% of what it was. Coarse stays away; fine is back once P4 has been
    # clear of the lid for 10 ms (XY-020).
    # By the upper lid alone where the lower is out of view.
    half = [_lid(3.6)] * 100 + [_lid(0.5)] * 20 + [_lid(2.1, -1.8)] * 50
    for seen in (half, [replace(f, lid_lower_mm=math.nan) for f in half]):
        half_open = _marks(_judge_all(seen, rate))[100:]
        waits = 19 + round(10 / step) + 1  # and the next image agrees with the first (weakness A8)
        assert set(half_open[:waits]) == {(Mark.BLINK, Mark.BLINK)} and set(half_open[waits:]) == {(Mark.GOOD, Mark.PUPIL_LOST)}


def test_a_pupil_gone_in_a_blink_is_still_that_blink():
    """The lids shut: no pupil, no lids, maybe a glint. Where lids are never in view, it is over when the
    pupil is back."""
    shut = replace(WELL, pupil=NONE, axes_px=NONE, angle_rad=math.nan, lid_upper_mm=math.nan, lid_lower_mm=math.nan)
    for opened in (WELL, replace(WELL, lid_upper_mm=math.nan, lid_lower_mm=math.nan)):
        seen = [opened] * 50 + [_lid(0.5)] * 5 + [shut] * 60 + [opened] * 30
        blink = [e.fine_mark == Mark.BLINK for e in _judge_all(seen)]
        assert not any(blink[:50]) and all(blink[50:115]) and not any(blink[125:])


@pytest.mark.parametrize("lower_in_view", (True, False))
def test_a_lid_that_stays_down_is_the_eyes_new_rest(lower_in_view):
    """Drowsy: the lids rest less open than before, off the pupil. After a second that is no blink, and coarse is back; fine
    was by 10 ms of rest (XY-020). The next blink is judged by the new rest."""
    rest = _lid(2.4, -1.9)  # 4.3 mm, after 7.6
    seen = [_lid(3.6)] * 300 + [_lid(0.5)] * 20 + [rest] * 1100 + [_lid(0.5)] * 20 + [rest] * 380
    if not lower_in_view:
        seen = [replace(f, lid_lower_mm=math.nan) for f in seen]
    judged = _judge_all(seen)
    away = np.array([e.coarse_mark != Mark.GOOD for e in judged])
    assert away[300:1300].all() and not away[1340:1420].any()
    assert away[1420:1440].all() and not away[1455:].any()
    blink = np.array([e.fine_mark == Mark.BLINK for e in judged])
    assert blink[300:320].all() and not blink[331:1420].any() and blink[1420:1440].all() and not blink[1455:].any()


def _lid_resting(cam, rng, part: float, fall_ms: float, rest_ms: float, rate_hz: float = 250.0):
    """Pictures of an eye open for 200 ms, whose lid then comes down over `fall_ms` to hide `part` of the pupil's edge as
    the judge counts it, and rests there; where the rest begins; and the true P1 - P4 at rest."""
    half = 1.0 / (1 - 2 * simeyes.covered(cam, EYE, State(0.0, 0.0, 5.0, 1.0, -4.0)))  # the pupil's half height, seen
    lid = half * math.cos(part * math.pi)
    fall, rest = round(fall_ms * rate_hz / 1000), round(rest_ms * rate_hz / 1000)
    states = [State(0.0, 0.0, 5.0, 3.6, -4.0)] * round(0.2 * rate_hz)
    states += [State(0.0, 0.0, 5.0, 3.6 - (3.6 - lid) * min(1.0, (k + 1) / fall), -4.0) for k in range(fall)]
    states += [State(0.0, 0.0, 5.0, lid, -4.0)] * rest
    truth = simeyes.truth(cam, EYE, states[-1])
    return [simeyes.render(cam, EYE, s, rng)[0] for s in states], len(states) - rest, (truth.p1[0] - truth.p4[0], truth.p1[1] - truth.p4[1])


@both
def test_a_lid_resting_over_part_of_the_pupil_keeps_the_fine_signal(engine):
    """XY-020, case D1 of the behavioral comparison; welfare item 3. The PI, 2026-12-21: "Keep fine signal if visible".
    A lid that comes down slowly and rests over a third of the pupil's edge is past `covered`, a blink until now, in
    both signals. Now the fine signal is kept while P1 and P4 hold and P4 is clear of the lid, and the coarse signal,
    whose pupil the lid hides, is marked lost."""
    cam, rng = camera(400, 340), np.random.default_rng(20)
    pictures, fall, true_fine = _lid_resting(cam, rng, 0.35, 400, 200)
    judged = look(pictures, engine, rate_hz=250.0)[1]
    rest = judged[fall:]
    assert all((j.fine_mark, j.coarse_mark) == (Mark.GOOD, Mark.PUPIL_LOST) for j in rest), [(j.fine_mark, j.coarse_mark) for j in rest]
    assert np.allclose(np.mean([j.fine for j in rest], 0), true_fine, atol=0.05)
    assert all(math.isnan(j.coarse[0]) and j.coarse_confidence == 0 for j in rest)


@both
def test_a_lid_that_falls_is_a_blink_until_it_rests(engine):
    """XY-020: a lid that falls over a third of the edge within 4 ms is a blink in both signals while it falls and for
    10 ms after; then the fine signal is kept, as under any lid at rest."""
    cam, rng = camera(400, 340), np.random.default_rng(21)
    pictures, fall, _ = _lid_resting(cam, rng, 0.35, 4, 400)
    judged = look(pictures, engine, rate_hz=250.0)[1]
    marks = [(j.fine_mark, j.coarse_mark) for j in judged[fall - 1 :]]  # from the picture it fell in, 4 ms apart
    assert marks[:3] == [(Mark.BLINK, Mark.BLINK)] * 3, marks[:8]
    assert set(marks[7:]) == {(Mark.GOOD, Mark.PUPIL_LOST)}, marks[:12]


@both
def test_a_lid_over_the_pupil_s_middle_is_a_blink_however_slowly_it_came(engine):
    """XY-020: what stays a blink, for as long as it lasts: `closed`, as people label it in `docs/contracts/comparing.md`."""
    cam, rng = camera(400, 340), np.random.default_rng(22)
    pictures, fall, _ = _lid_resting(cam, rng, 0.6, 400, 1200)
    judged = look(pictures, engine, rate_hz=250.0)[1]
    assert {(j.fine_mark, j.coarse_mark) for j in judged[fall:]} == {(Mark.BLINK, Mark.BLINK)}


@both
def test_a_brighter_lid_just_above_p4_is_not_p4(engine):
    """XY-110: at 40% of the edge hidden the lid is 0.24 mm above P4, within the 0.3 mm that P4 is looked for in."""
    cam, rng = camera(400, 340), np.random.default_rng(23)
    pictures, fall, true_fine = _lid_resting(cam, rng, 0.40, 400, 200)
    judged = look(pictures, engine, rate_hz=250.0)[1][fall + 25 :]  # 0.1 s after it came to rest
    assert [j.fine_mark for j in judged].count(Mark.GOOD) == len(judged)
    assert math.dist(np.mean([j.fine for j in judged], 0), true_fine) < 0.05


def test_p4_is_kept_only_while_well_below_the_lid():
    """XY-020: P4, 0.405 mm above the pupil's middle here, must stay `p4_edge_mm` (0.15 mm) clear of the lid, and have been
    for `blink_ends_ms`; and P1 and P4 must hold by the limits they always have."""
    def after(rest, n=60):
        return _marks(_judge_all([_lid(3.6)] * 100 + [rest] * n))[100:]

    kept, blink = (Mark.GOOD, Mark.PUPIL_LOST), (Mark.BLINK, Mark.BLINK)
    # At 1000/s: the fall is seen for 10 pictures more, and 10 ms after its last the signal is clear, and the image after that agrees with it.
    marks = after(_lid(0.6))
    assert marks[:20] == [blink] * 20 and set(marks[22:]) == {kept}
    assert set(after(_lid(0.5))) == {blink}  # 0.095 mm above P4
    assert set(after(replace(_lid(-0.1), p4=(230.0, 180.0)))) == {blink}  # clear of P4, over the middle
    for wrong in (dict(p4_height=15.0), dict(p4_misfit=3.1), dict(p4_sigma_px=0.47), dict(p1_misfit=10.1), dict(p1=NONE)):
        assert set(after(replace(_lid(0.6), **wrong))) == {blink}, wrong
    # P4 under the lid for a moment costs 10 ms again, and that image.
    marks = _marks(_judge_all([_lid(3.6)] * 100 + [_lid(0.6)] * 60 + [_lid(0.5)] + [_lid(0.6)] * 30))[160:]
    assert marks[:11] == [blink] * 11 and set(marks[11:]) == {kept}
    # However slowly a lid comes to cover a quarter of the edge, that is a blink for its first 10 ms and one image: a real one may be beginning.
    marks = _marks(_judge_all([_lid(3.6)] * 100 + [_lid(3.6 - 0.022 * k) for k in range(1, 101)] + [_lid(1.4)] * 20))
    first = marks.index(blink)
    assert marks[first - 1] == (Mark.GOOD, Mark.GOOD) and marks[first : first + 11] == [blink] * 11
    assert set(marks[first + 11 :]) == {kept}
    # A lid that rested and now falls on, 0.08 mm a picture, too slowly to be a blink by its fall alone: blink before it is at P4.
    down = [_lid(3.6)] * 100 + [_lid(1.4)] * 60 + [_lid(1.4 - 0.08 * k) for k in range(1, 9)]
    marks = _marks(_judge_all(down))
    assert marks[159] == kept and marks[-1] == blink  # 0.355 mm above P4 now, 0.64 mm higher 8 ms ago


# ------------------------------------------------------------------------------------- after the fact


def test_other_limits_keep_what_is_known_of_the_eye():
    """Changed in the middle of a blink, it goes on being that blink; and what moved too fast is still held to its last place."""
    judge = Judge(Limits(), 1000)
    for pulse in range(50):
        judge.judge(WELL, UM, pulse)
    shut = replace(WELL, lid_upper_mm=-1.0, lid_lower_mm=-1.0)
    assert judge.judge(shut, UM, 50).fine_mark is Mark.BLINK
    judge.change(Limits(p4_min_snr=1e6))
    half = replace(WELL, lid_upper_mm=2.3, lid_lower_mm=-2.0)  # open for an eye not seen before, and not yet for this one
    assert {judge.judge(half, UM, 51 + k).fine_mark for k in range(30)} == {Mark.BLINK}
    marks = [judge.judge(WELL, UM, 81 + k).fine_mark for k in range(20)]
    assert marks[0] is Mark.BLINK and marks[-1] is Mark.P4_LOST, "the blink ends, and the new limit holds"
    judge.change(Limits())
    jumped = replace(WELL, p1=(WELL.p1[0] + 60, WELL.p1[1]))
    assert judge.judge(jumped, UM, 101).coarse_mark is Mark.NOT_BELIEVABLE


@rates
def test_pads_are_the_files_only(rate):
    """50 ms before and 80 ms after, as a column of its own; the live mark never reaches back."""
    marks = np.zeros(rate, dtype=int)
    first, last = rate // 2, rate // 2 + rate // 10
    marks[first : last + 1] = Mark.BLINK
    marks[10] = Mark.P1_LOST
    padded = pad(marks, rate)
    assert padded.dtype == bool
    assert np.flatnonzero(padded).tolist() == list(range(first - rate // 20, last + rate * 8 // 100 + 1))
    assert pad(marks, rate, before_ms=0, after_ms=0).tolist() == (marks == Mark.BLINK).tolist()
    assert pad([Mark.BLINK, Mark.GOOD], rate).all() and len(pad([], rate)) == 0

    seen = [_lid(3.6)] * 100 + [_lid(0.5)] * 5
    assert _marks(_judge_all(seen[:100], rate)) == _marks(_judge_all(seen, rate))[:100]


# ------------------------------------------------------------------------------------- P4, dim or bright


@both
@sizes
def test_a_dim_p4_is_lost_not_guessed(engine, full):
    cam, rng, n = camera(220, 220), np.random.default_rng(5), count(engine, full, 2000, 1000, 50)
    light = simeyes.light(cam, EYE, replace(OPEN, lid_upper_mm=5.0, lid_lower_mm=-5.0, p4_snr=4.0))
    judged = look((simeyes.expose(cam, light, rng) for _ in range(n)), engine)[1]
    assert sum(j.fine_mark == Mark.P4_LOST for j in judged) >= 0.99 * n
    assert all(j.coarse_mark == Mark.GOOD for j in judged)


@both
@sizes
@pytest.mark.parametrize("snr", [24.0, 45.0])
def test_a_p4_in_plain_view_is_not_refused(engine, full, snr):
    """Each refusal puts gaze on the coarse signal for 50 ms (the design's §4.5), so refusing a P4 that is
    well seen is dear. Wherever it is clear of P1 and of the pupil's edge, never."""
    cam, seconds = camera(420, 380), count(engine, full, 20, 1, 0.2)
    rng = np.random.default_rng(6)
    states = [replace(s, p4_snr=snr) for s in simmotion.trace(seconds, 1000, rng, blinks=False)]
    judged = look((simeyes.render(cam, EYE, s, rng)[0] for s in states), engine)[1]
    clear = 0
    for s, j in zip(states, judged, strict=True):
        t = simeyes.truth(cam, EYE, s)
        if math.dist(t.p1, t.p4) * UM / 1000 > 0.42 and t.p4_visible:
            clear += 1
            assert j.fine_mark == Mark.GOOD, s
    assert clear > 0.9 * len(states)


# ------------------------------------------------------------------------------------- limits


@both
def test_a_hot_pixel_is_never_p4(engine):
    """XY-090, case C2 of the behavioral comparison: where P4 is missing or too dim, one bright pixel near where P4 should be,
    5 to 100 noises above the pupil, was fitted at the fit's narrowest and taken for a good P4 in about 2 images of 3. No P4
    is that narrow (`Limits.p4_narrowest_mm`)."""
    rng = np.random.default_rng(90)
    cam, eye = camera(220, 220), Eye()
    noise_dn = simeyes.pupil_noise_e(cam, eye) * cam.dn_per_e
    near, far = (mm * 1000 / UM for mm in (0.1, 0.25))  # inside the 0.30 mm P4 is looked for in, off the dim P4's own place
    pictures = []
    for k in range(count(engine, False, 0, 160, 30)):
        state = State(*rng.uniform(-3, 3, 2), pupil_mm=4.0, lid_upper_mm=5.0, lid_lower_mm=-5.0, p4_snr=(0.0, 4.0)[k % 2])
        picture, truth = simeyes.render(cam, eye, state, rng)
        out, turn = rng.uniform(near, far), rng.uniform(0, 2 * math.pi)
        x, y = round(truth.p4[0] + out * math.cos(turn)), round(truth.p4[1] + out * math.sin(turn))
        picture[y, x] = min(255, int(picture[y, x]) + round(rng.uniform(5, 100) * noise_dn))
        pictures.append(picture)
    found, judged = look(pictures, engine, alone=True)
    assert sum(math.isfinite(f.p4[0]) for f in found) > 0.9 * len(found)  # the spike was found, and fitted
    assert [j.fine_mark for j in judged].count(Mark.GOOD) == 0
    assert all(j.coarse_mark == Mark.GOOD for j in judged)


def _two_peaks(cam, eye, state, apart_px, part=1.0):
    """The light of an eye whose P4 is two like peaks: where it should be, and this far to its right at this part of the height."""
    light, truth = simeyes.light(cam, eye, state), simeyes.truth(cam, eye, state)
    (rows, columns), spot = simeyes.spot(light.shape, truth.p4[0] + apart_px, truth.p4[1], eye.p4_sigma_um / cam.um_per_px)
    light[rows, columns] += part * state.p4_snr * simeyes.pupil_noise_e(cam, eye) * spot
    return light


@both
@pytest.mark.parametrize("apart, part, good", [(0.0, 0.0, True), (1.4, 1.0, False), (1.8, 0.5, False)])
def test_two_peaks_are_not_one_p4(engine, apart, part, good):
    """Weakness A7: P4 fitted across two peaks, here 1.4 and 1.8 of its widths apart, lies between them, and was called good."""
    cam, rng, state = camera(300, 280), np.random.default_rng(71), replace(OPEN, p4_snr=45.0)
    light = _two_peaks(cam, EYE, state, apart * EYE.p4_sigma_um / UM, part)
    judged = look([simeyes.expose(cam, light, rng) for _ in range(12)], engine)[1][1:]
    assert [j.fine_mark for j in judged] == [Mark.GOOD if good else Mark.P4_LOST] * 11
    assert all(j.coarse_mark == Mark.GOOD for j in judged)


def test_a_p4_long_because_the_eye_turned_is_kept():
    """A P4 that moved half its length or more since the picture before is a streak; so is one with no picture before to tell."""
    long = replace(WELL, p4_stretch_px=0.9)  # 0.027 mm; noise makes 0.55 px of a round one
    at = lambda px: replace(long, p4=(WELL.p4[0] + px, WELL.p4[1]))  # noqa: E731
    marks = [e.fine_mark for e in _judge_all([WELL, long, at(1.4), at(3.1), at(3.1)])]
    assert marks == [Mark.GOOD, Mark.P4_LOST, Mark.P4_LOST, Mark.GOOD, Mark.P4_LOST]
    assert _judge_all([long])[0].fine_mark == Mark.GOOD
    # The dimmer it is, the longer noise alone makes it: 1.27 px at 15 noises, with the limit.
    assert _judge_all([WELL, replace(long, p4_height=30.0)])[1].fine_mark == Mark.GOOD


@pytest.mark.parametrize("wrong", [
    dict(p4_min_snr=0.0), dict(speed_mm_per_ms=math.nan), dict(covered=1.0), dict(lid_drop=1.5), dict(p4_edge_mm=-1.0),
    dict(blink_longest_ms=math.inf), dict(lid_drop_ms=1500.0), dict(p4_narrowest_mm=0.06), dict(p4_longest_mm=0.0),
])
def test_limits_that_cannot_work_are_refused(wrong):
    with pytest.raises(ValueError):
        Limits(**wrong)


@pytest.mark.parametrize("rate", [0.0, math.nan, 20_000.0])
def test_a_rate_that_cannot_be_is_refused(rate):
    with pytest.raises(ValueError):
        Judge(Limits(), rate)
