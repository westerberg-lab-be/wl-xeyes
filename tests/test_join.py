"""Fine and coarse gaze join without a jump, and the fast rule fires soon and not in fixation.

Every sample here is simulated or made up. The trials of the rules, the golden traces and their signals
come from `tools/try_joining.py`."""

from __future__ import annotations

import importlib.util
import json
import math
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

from wl_xgaze import cameras, join, simeyes, simmotion

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "tools" / "try_joining.py"
GOLDEN = ROOT / "tests" / "golden" / "join-v1"
RECORDS = ROOT / "docs" / "measurements" / "simulation"
NAN, INF = math.nan, math.inf
OFF = (-1.5, 0.8)  # coarse reads this far off fine
RATES = pytest.mark.parametrize("rate", [1000, 500])

_spec = importlib.util.spec_from_file_location("try_joining", TOOL)
trying = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(trying)


def off(at, by=OFF):
    return at[0] + by[0], at[1] + by[1]


def nowhere(answer) -> bool:
    return math.isnan(answer[0]) and math.isnan(answer[1]) and answer[2] is None


def feed(joiner, times, fine=True, coarse=True, at=(3.0, 2.0)):
    """Steps with the eye still at `at`: the last answer, and every signal's name."""
    answer, names = None, []
    for t in times:
        answer = joiner.step(t, at if fine else None, off(at) if coarse else None)
        names.append(answer[2])
    return answer, names


def ticks(start, seconds, rate=1000):
    return [start + n / rate for n in range(round(seconds * rate))]


# ------------------------------------------------------------------------------------- joining


@RATES
def test_no_jump_when_p4_goes(rate):
    """With fixation's own drift and trembling, and noise on both signals."""
    points = trying.fixation(1.0, rate, noise_deg=0.0065, seed=3)
    joiner = join.Joiner()
    noise = np.random.default_rng(4).normal(0, 0.0065, (len(points), 2))
    for n, at in enumerate(points[:-1]):
        last = joiner.step(n / rate, at, off(at, np.add(OFF, noise[n])))
    assert last == (*points[-2], "fine")
    n = len(points) - 1
    x, y, name = joiner.step(n / rate, None, off(points[n]))
    assert name == "coarse"
    assert math.dist((x, y), last[:2]) < 0.05
    assert joiner.shift == pytest.approx((1.5, -0.8), abs=0.01)


@RATES
def test_back_to_fine_after_50_ms_of_good(rate):
    joiner = join.Joiner()
    feed(joiner, ticks(0, 0.6, rate))
    feed(joiner, ticks(0.6, 0.1, rate), fine=False)
    _, names = feed(joiner, ticks(0.7, 0.02, rate))
    assert set(names) == {"coarse"}, "a 20 ms flicker switched"
    feed(joiner, ticks(0.72, 0.01, rate), fine=False)
    # A day into the clock, where 50 ms is not exactly 50 ms.
    for start in (0.73, 86_400.1):
        feed(joiner, [start - 1 / rate], fine=False)
        times = ticks(start, 0.06, rate)
        _, names = feed(joiner, times)
        first = names.index("fine")
        assert times[first] - start == pytest.approx(0.050, abs=1e-9)
        assert set(names[:first]) == {"coarse"} and set(names[first:]) == {"fine"}
    joiner = join.Joiner()
    feed(joiner, [0.0], fine=False)
    assert feed(joiner, [1.0, 1.049, 1.050])[1] == ["coarse", "coarse", "fine"]


def test_fine_never_seen_means_no_shift():
    joiner = join.Joiner()
    for t in ticks(0, 0.2):
        assert joiner.step(t, None, (4.0, 1.0)) == (4.0, 1.0, "coarse")
        assert joiner.shift is None, "unshifted, and must say so"


def test_the_first_good_fine_is_given_at_once():
    assert join.Joiner().step(0.0, (1.0, 2.0), None) == (1.0, 2.0, "fine")
    joiner = join.Joiner()
    feed(joiner, ticks(0, 0.1), fine=False)
    assert feed(joiner, ticks(0.1, 0.01))[1] == ["coarse"] * 10, "coarse came first, so fine must wait"


def test_the_shift_is_the_mean_of_the_last_half_second():
    """The difference changes halfway: only the last 0.5 s count, 500 samples at 1000/s."""
    joiner = join.Joiner()
    for n in range(1000):
        joiner.step(n / 1000, (0.0, 0.0), (-9.0, -9.0) if n < 500 else (-(n - 500) / 1000, 0.0))
    joiner.step(1.0, None, (0.0, 0.0))
    assert joiner.shift == pytest.approx((0.2495, 0.0), abs=1e-12)


def test_the_shift_stands_still_while_coarse_is_in_use():
    """Neither the wait nor a flicker may move it: a flicker's P4 may be a false one."""
    joiner = join.Joiner()
    feed(joiner, ticks(0, 0.6))
    feed(joiner, ticks(0.6, 0.1), fine=False)
    before = joiner.shift
    for t in ticks(0.7, 0.02):
        joiner.step(t, (9.0, 9.0), off((3.0, 2.0)))
        assert joiner.shift == before
    feed(joiner, ticks(0.72, 0.01), fine=False)
    assert joiner.shift == before
    feed(joiner, ticks(0.73, 0.051))
    answer, _ = feed(joiner, [0.79], fine=False)
    assert answer == (pytest.approx(3.0), pytest.approx(2.0), "coarse"), "the flicker was averaged in"


def test_a_flicker_costs_nothing_learned_before_it():
    joiner = join.Joiner()
    feed(joiner, ticks(0, 0.1))
    feed(joiner, [0.1], fine=False)
    feed(joiner, ticks(0.101, 0.02))
    feed(joiner, [0.121], fine=False)
    for t in ticks(0.122, 0.051):
        joiner.step(t, (3.0, 2.0), (3.0, 2.0))
    joiner.step(0.173, None, (3.0, 2.0))
    assert joiner.shift == pytest.approx((1.5 * 100 / 151, -0.8 * 100 / 151))


def test_a_pupil_that_changes_size_on_coarse_alone_is_not_noticed():
    """Nothing in the coarse signal tells it from an eye that moved. Fine puts it right, in one step."""
    joiner = join.Joiner()
    feed(joiner, ticks(0, 0.6))
    for n, t in enumerate(ticks(0.6, 1.0)):
        moved = 0.6 * n / 1000
        answer = joiner.step(t, None, off((3.0 + moved, 2.0)))
        assert answer == (pytest.approx(3.0 + moved), pytest.approx(2.0), "coarse")
    for t in ticks(1.6, 0.051):
        before, answer = answer, joiner.step(t, (3.0, 2.0), off((3.6, 2.0)))
    assert answer == (3.0, 2.0, "fine")
    assert before[0] - answer[0] == pytest.approx(0.6, abs=0.001)
    answer = joiner.step(1.7, None, off((3.6, 2.0)))
    assert answer[0] < 3.6, "what it learned since is in the new shift"


def _with_a_pupil(per_mm=(0.6, -0.2), spread=0.3, seconds=20.0, told=True, p4_true=True):
    """A joiner that has seen both signals of a still eye, coarse moving `per_mm` degrees with a pupil of 3 mm that goes up and down."""
    joiner = join.Joiner()
    for t in ticks(0, seconds, 200):
        mm = 3.0 + spread * math.sqrt(2) * math.sin(t)
        joiner.step(t, (3.0, 2.0), off((3.0 + per_mm[0] * mm, 2.0 + per_mm[1] * mm)), mm if told else None)
    return joiner, mm


def _then_grows(joiner, was, per_mm=(0.6, -0.2), told=True, sizes=(3.5, 4.0, 5.0, 6.0)):
    out = []
    for n, mm in enumerate(sizes):
        answer = joiner.step(20.0 + n / 200, None, off((3.0 + per_mm[0] * mm, 2.0 + per_mm[1] * mm)), mm if told else None)
        out.append((answer[0] - 3.0, answer[1] - 2.0))
    return out


def test_a_pupil_that_grows_on_coarse_alone_moves_nothing_once_its_effect_was_learned():
    """Weakness A6. What is left is a pupil's change within the half second that the shift is the mean of, which `_size_then` is of too."""
    joiner, was = _with_a_pupil()
    for right, up in _then_grows(joiner, was):
        assert abs(right) < 0.01 and abs(up) < 0.01
    assert joiner.slope == (pytest.approx(-0.6), pytest.approx(0.2))
    # An image whose pupil has no size: the last one stands.
    assert joiner.step(21.0, None, off((3.0 + 0.6 * 6.0, 2.0 - 0.2 * 6.0)), NAN)[0] == pytest.approx(3.0, abs=0.01)


@pytest.mark.parametrize("why", [dict(told=False), dict(spread=0.1), dict(seconds=9.0), dict(per_mm=(3.1, 0.0))])
def test_coarse_moves_with_the_pupil_as_before_where_its_effect_is_not_known(why):
    """Not told; too little change to learn from; too short; and steeper than any eye."""
    per_mm, told = why.get("per_mm", (0.6, -0.2)), why.get("told", True)
    joiner, was = _with_a_pupil(**why)
    moved = _then_grows(joiner, was, per_mm, told)
    assert joiner.slope is None
    assert moved[-1][0] - moved[0][0] == pytest.approx(per_mm[0] * 2.5)


def test_a_p4_still_waited_for_teaches_nothing():
    joiner, was = _with_a_pupil()
    joiner.step(20.0, None, off((3.0, 2.0)), was)
    learned = joiner._learned
    for n in range(8):  # 40 ms of a P4 that may be a false one
        joiner.step(20.005 + n / 200, (9.0, 9.0), off((3.0, 2.0)), 3.0)
    assert joiner._learned == learned


def test_both_signals_missing_gives_nothing():
    joiner = join.Joiner()
    assert nowhere(joiner.step(0.0, None, None))
    feed(joiner, ticks(0.001, 0.2))
    assert nowhere(joiner.step(0.201, None, None))
    assert joiner.step(0.202, (3.0, 2.0), None)[2] == "fine", "one image lost with both signals is not P4 lost"


def test_after_a_blink_fine_waits():
    joiner = join.Joiner()
    feed(joiner, ticks(0, 0.6))
    feed(joiner, ticks(0.6, 0.15), fine=False, coarse=False)
    answer, names = feed(joiner, ticks(0.75, 0.06))
    assert names == ["coarse"] * 50 + ["fine"] * 10
    assert joiner.shift == pytest.approx((1.5, -0.8)), "the shift from before the blink"
    # Just up to 50 ms without any signal is carried over; past it, not.
    for gap, name in ((0.050, "fine"), (0.051, "coarse")):
        joiner = join.Joiner()
        feed(joiner, [0.0])
        feed(joiner, [0.001], fine=False, coarse=False)
        assert feed(joiner, [gap])[1] == [name]
        joiner = join.Joiner()
        feed(joiner, [0.0])
        assert feed(joiner, [gap])[1] == [name], "the same when nobody stepped in between"


def test_while_fine_waits_and_coarse_is_gone_nothing_is_given():
    joiner = join.Joiner()
    feed(joiner, ticks(0, 0.1))
    feed(joiner, ticks(0.1, 0.1), fine=False)
    _, names = feed(joiner, ticks(0.2, 0.06), coarse=False)
    assert names == [None] * 50 + ["fine"] * 10


@pytest.mark.parametrize("bad", [(NAN, 1.0), (1.0, NAN), (INF, 1.0), (1.0, -INF)])
def test_a_number_that_is_none_is_a_lost_signal(bad):
    joiner = join.Joiner()
    feed(joiner, ticks(0, 0.1))
    assert joiner.step(0.1, bad, off((3.0, 2.0)))[2] == "coarse"
    assert nowhere(joiner.step(0.101, None, bad))
    assert joiner.step(0.102, None, off((3.0, 2.0)))[:2] == pytest.approx((3.0, 2.0)), "it got into the mean"


def test_a_time_that_does_not_go_forward_is_refused_and_counted():
    joiner = join.Joiner()
    feed(joiner, ticks(0, 0.1))
    good = off((3.0, 2.0))
    for n, t in enumerate((0.099, 0.05, NAN, INF, -INF), 1):
        assert nowhere(joiner.step(t, (9.0, 9.0), good))
        assert joiner.refused == n
    assert joiner.step(0.1, None, good)[:2] == pytest.approx((3.0, 2.0)), "a refused sample was averaged in"


def test_a_clock_set_back_starts_everything_over():
    """More than 0.5 s back is a clock set anew: else one wild time would stop gaze for good."""
    joiner = join.Joiner()
    feed(joiner, ticks(10, 0.1))
    joiner.step(10.2, None, (1.0, 1.0))
    assert nowhere(joiner.step(9.7, None, (1.0, 1.0))) and joiner.refused == 1
    assert joiner.step(9.6, None, (1.0, 1.0)) == (1.0, 1.0, "coarse")
    assert joiner.shift is None and joiner.refused == 1
    fast = join.Fast()
    assert fired(fast, [(5 + n / 1000, float(n), 0.0) for n in range(4)]) == [5.003]
    assert fired(fast, [(n / 1000, float(n), 0.0) for n in range(4)]) == [0.003]


def test_settings_that_mean_nothing_are_refused():
    for bad in ({"keep_s": 0}, {"keep_s": NAN}, {"keep_s": INF}, {"back_s": -0.001}, {"back_s": NAN}, {"back_s": INF},
                {"settle_wait_s": -0.001}, {"settle_wait_s": NAN}, {"settle_wait_s": INF}):
        with pytest.raises(ValueError):
            join.Joiner(**bad)
    for bad in ({"speed_deg_s": 0}, {"speed_deg_s": NAN}, {"speed_deg_s": INF}, {"samples": 0}, {"samples": 2.5}):
        with pytest.raises(ValueError):
            join.Fast(**bad)
    for bad in ((0, 0, 0, 0), (NAN, 0, 1, 0), (0, 0, INF, 0)):
        with pytest.raises(ValueError):
            join.Line(*bad)
    with pytest.raises(ValueError):
        join.Crossed(join.Line(0, 0, 1, 0), samples=0)


# ------------------------------------------------------------------------------------- settling


def tell(joiner, times, settling, fine=True, coarse=True, at=(3.0, 2.0)):
    """`feed`, told `settling`."""
    answer, names = None, []
    for t in times:
        answer = joiner.step(t, at if fine else None, off(at) if coarse else None, settling=settling)
        names.append(answer[2])
    return answer, names


OFF_BACK = (1.5, -0.8)  # the shift that undoes `OFF`
AT = (pytest.approx(3.0), pytest.approx(2.0), "coarse")


@RATES
def test_while_settling_coarse_is_given_however_good_fine_is(rate):
    joiner = join.Joiner()
    assert set(tell(joiner, ticks(0, 0.6, rate), False)[1]) == {"fine"}
    for t in ticks(0.6, 0.2, rate):  # far longer than `back_s`, with fine good and far off
        assert joiner.step(t, (9.0, 9.0), off((3.0, 2.0)), settling=True) == AT
    assert nowhere(joiner.step(0.8, (3.0, 2.0), None, settling=True)), "coarse missing too: fine is no stand-in"
    assert nowhere(joiner.step(0.8 + 1 / rate, None, None, settling=True))
    assert joiner.step(0.8 + 2 / rate, None, off((3.0, 2.0)), settling=True) == AT


@RATES
@pytest.mark.parametrize("p4_back,ends,given", [
    (None, 0.010, 0.010),  # never lost, and good for long before: at the end of settling
    (0.010, 0.100, 0.100),  # the 50 ms were over inside settling
    (0.010, 0.060, 0.060),  # both at once
    (0.012, 0.060, 0.062),  # one sample at 500/s, two at 1000/s, are still wanting
    (0.030, 0.060, 0.080),
    (0.070, 0.060, 0.120),
])
def test_fine_is_back_at_the_later_of_the_end_of_settling_and_50_ms_of_good(rate, p4_back, ends, given):
    for start in (0.6, 86_400.1):
        joiner = join.Joiner()
        tell(joiner, ticks(start - 0.6, 0.6, rate), False)
        came = []
        for n in range(round(0.2 * rate)):
            after = n / rate
            good = p4_back is None or after > p4_back - 1e-9
            came.append(joiner.step(start + after, (3.0, 2.0) if good else None, off((3.0, 2.0)), settling=after < ends - 1e-9)[2])
        first = round(given * rate)
        assert came == ["coarse"] * first + ["fine"] * (len(came) - first)


@RATES
@pytest.mark.parametrize("with_coarse", [True, False])
def test_fine_lost_inside_settling_starts_the_50_ms_again(rate, with_coarse):
    joiner = join.Joiner()
    tell(joiner, ticks(0, 0.6, rate), False)
    tell(joiner, ticks(0.6, 0.04, rate), True)
    tell(joiner, [0.64], True, fine=False, coarse=with_coarse)
    back = 0.64 + 1 / rate
    tell(joiner, ticks(back, 0.02, rate), True)
    _, names = tell(joiner, ticks(back + 0.02, 0.05, rate), False)
    assert names == ["coarse"] * round(0.03 * rate) + ["fine"] * round(0.02 * rate)


def test_the_run_of_good_fine_begins_after_the_last_step_without_it():
    """Also where that step came before settling, and was an image lost whole, which did not end fine."""
    joiner = join.Joiner()
    tell(joiner, ticks(0, 0.6), False)
    tell(joiner, [0.6], False, fine=False, coarse=False)
    assert tell(joiner, ticks(0.601, 0.005), False)[1] == ["fine"] * 5
    tell(joiner, ticks(0.606, 0.01), True)
    assert tell(joiner, ticks(0.616, 0.05), False)[1] == ["coarse"] * 35 + ["fine"] * 15


@RATES
def test_the_first_sample_of_a_session_while_settling(rate):
    """Fine is not given at once, and coarse is unshifted and says so."""
    joiner = join.Joiner()
    assert joiner.step(0.0, (3.0, 2.0), (1.0, 1.0), settling=True) == (1.0, 1.0, "coarse")
    assert joiner.shift is None
    tell(joiner, ticks(1 / rate, 0.03, rate), True)
    assert joiner.shift is None, "seen together only while settling"
    names = tell(joiner, ticks(0.03 + 1 / rate, 0.04, rate), False)[1]
    assert names.index("fine") == round(0.02 * rate) - 1 and set(names) == {"coarse", "fine"}
    joiner = join.Joiner()
    assert nowhere(joiner.step(0.0, (3.0, 2.0), None, settling=True))
    assert tell(joiner, ticks(1 / rate, 0.06, rate), False, coarse=False)[1].index("fine") == round(0.05 * rate) - 1


def _counting(rate, start=0.0, seconds=1.0, **kw):
    """Fine − coarse is the sample's own number, so the shift tells which ones it is the mean of."""
    joiner = join.Joiner(**kw)
    for n in range(round(seconds * rate)):
        joiner.step(start + n / rate, (0.0, 0.0), (-n, 0.0), settling=False)
    return joiner


@RATES
@pytest.mark.parametrize("start", [0.0, 86_400.1])
def test_what_waits_for_20_ms_is_not_in_the_shift(rate, start):
    """0.5 s of differences that counted, the wait on top. Exactly 20 ms old counts, but not if settling is told on that very step."""
    kept, wait = round(0.5 * rate), round(0.02 * rate)
    joiner = _counting(rate, start)
    joiner.step(start + 1.0, None, (0.0, 0.0), settling=False)
    newest = rate - wait
    assert joiner.shift[0] == pytest.approx(newest - (kept - 1) / 2, abs=1e-9)
    joiner = _counting(rate, start)
    joiner.step(start + 1.0, (0.0, 0.0), (0.0, 0.0), settling=True)
    assert joiner.shift[0] == pytest.approx(newest - 1 - (kept - 1) / 2, abs=1e-9)


def test_the_age_of_a_difference_goes_by_time_not_by_steps():
    for told, shift in ((0.0200, None), (0.0205, (1.5, -0.8))):
        joiner = join.Joiner()
        tell(joiner, [0.0], False)
        tell(joiner, [told], True)
        assert joiner.shift == (shift and pytest.approx(shift))
    for lost, shift in ((0.0195, None), (0.0200, (1.5, -0.8))):
        joiner = join.Joiner()
        tell(joiner, [0.0], False)
        tell(joiner, [lost], False, fine=False)
        assert joiner.shift == (shift and pytest.approx(shift))


@RATES
def test_the_wait_is_a_setting(rate):
    joiner = _counting(rate, settle_wait_s=0.0)
    joiner.step(1.0, None, (0.0, 0.0), settling=True)
    assert joiner.shift[0] == pytest.approx(rate - 1 - (rate / 2 - 1) / 2), "none waits"
    joiner = _counting(rate, settle_wait_s=0.1)
    joiner.step(1.0, None, (0.0, 0.0), settling=True)
    assert joiner.shift[0] == pytest.approx(0.9 * rate - 1 - (rate / 2 - 1) / 2)


@RATES
def test_differences_of_settling_enter_no_shift(rate):
    """Neither do those of the time just before it was told, however often it is told."""
    joiner = join.Joiner()
    tell(joiner, ticks(0, 0.3, rate), False)
    for start in (0.3, 0.42, 0.54):
        for t in ticks(start, 0.12, rate):
            since = t - start
            swings = since < 0.079
            joiner.step(t, (8.0, -8.0) if swings else (3.0, 2.0), off((3.0, 2.0)), settling=0.019 < since < 0.079)
        assert joiner.shift == pytest.approx((1.5, -0.8))
    joiner.step(0.66, None, off((3.0, 2.0)), settling=False)
    assert joiner.shift == pytest.approx((1.5, -0.8))


@RATES
def test_settling_that_begins_again(rate):
    joiner = join.Joiner()
    tell(joiner, ticks(0, 0.3, rate), False)
    # Before it ended: it goes on, and so does the run of good fine.
    assert set(tell(joiner, ticks(0.3, 0.09, rate), True)[1]) == {"coarse"}
    # 10 ms after it ended: what waited is dropped, the shift is the old one, and fine is given again as soon as it ends.
    for t in ticks(0.39, 0.01, rate):
        assert joiner.step(t, (9.0, 9.0), off((3.0, 2.0)), settling=False)[2] == "fine"
    for t in ticks(0.40, 0.03, rate):
        assert joiner.step(t, (9.0, 9.0), off((3.0, 2.0)), settling=True) == AT
    assert tell(joiner, ticks(0.43, 0.01, rate), False)[1] == ["fine"] * round(0.01 * rate)
    assert tell(joiner, [0.44], True)[0] == AT


def test_p4_lost_just_after_settling_finds_the_shift_from_before_it():
    """What still waits is not lost: once old enough it is in the next shift."""
    joiner = join.Joiner()
    tell(joiner, ticks(0, 0.1), False)
    tell(joiner, ticks(0.1, 0.06), True)
    for t in ticks(0.16, 0.01):
        joiner.step(t, (3.0, 2.0), (3.0, 2.0), settling=False)
    tell(joiner, ticks(0.17, 0.05), False, fine=False)
    assert joiner.shift == pytest.approx((1.5, -0.8)), "it stands still"
    tell(joiner, ticks(0.22, 0.051), False)
    tell(joiner, [0.271], True)
    # 80 from before, 10 that waited while P4 was gone, and those from 0.22 s that are more than 20 ms old at 0.271 s.
    assert joiner.shift == pytest.approx((1.5 * 111 / 121, -0.8 * 111 / 121))


def test_a_p4_that_did_not_last_is_forgotten_with_settling_too():
    """One that was good for 50 ms counts, though settling kept it from being given; one that was not does not."""
    for lasts, wrong in ((0.050, 0), (0.051, 11)):  # the samples from 0 to 50 ms are 51
        joiner = join.Joiner()
        tell(joiner, ticks(0, 0.1), False)
        tell(joiner, ticks(0.1, 0.05), False, fine=False)
        for n, t in enumerate(ticks(0.15, lasts)):  # of the first 31, 11 are more than 20 ms old when settling is told
            joiner.step(t, (9.0, 9.0), (0.0, 0.0), settling=n >= 31)
        tell(joiner, ticks(0.21, 0.05), True, fine=False)
        tell(joiner, ticks(0.3, 0.06), True)
        assert tell(joiner, [0.36], False)[1] == ["fine"]
        tell(joiner, [0.361], False, fine=False)
        assert joiner.shift[0] == pytest.approx((1.5 * 100 + 9.0 * wrong) / (100 + wrong))


def test_a_flicker_shorter_than_the_wait_is_forgotten_too():
    """10 ms of a false P4: none of it had counted yet, and none of it may count later."""
    joiner = join.Joiner()
    tell(joiner, ticks(0, 0.1), False)
    tell(joiner, ticks(0.1, 0.05), False, fine=False)
    for t in ticks(0.15, 0.01):
        joiner.step(t, (9.0, 9.0), (0.0, 0.0), settling=False)
    tell(joiner, ticks(0.16, 0.05), False, fine=False)
    assert tell(joiner, ticks(0.21, 0.051), False)[1][-1] == "fine"
    tell(joiner, [0.261], False, fine=False)
    assert joiner.shift == pytest.approx(OFF_BACK)


def in_turn(joiner, *parts, start=0.0):
    """`(samples, fine, coarse, told)` one after the other at 1000/s, fine True, None or a place. The last answer."""
    n = 0
    for many, fine, coarse, told in parts:
        for _ in range(many):
            answer = joiner.step(start + n / 1000, (3.0, 2.0) if fine is True else fine, coarse and off((3.0, 2.0)), settling=told)
            n += 1
    return answer


def test_a_false_p4_over_the_wait_is_in_no_shift():
    joiner = join.Joiner()
    answer = in_turn(joiner, (300, True, True, False), (20, None, True, False), (45, (9.0, 9.0), True, False),
                     (20, None, True, False), (80, True, True, False), (1, None, True, False))
    assert joiner.shift == pytest.approx(OFF_BACK) and answer == AT


def test_a_false_p4_pushes_out_what_is_older_and_leaves_nothing():
    """What slid out of the 0.5 s while it was believed possible does not come back when it is dropped."""
    joiner = join.Joiner()
    answer = in_turn(joiner, (15, True, True, False), (601, None, True, False), (25, (9.0, 9.0), True, False),
                     (5, None, True, False), (51, True, None, False), (1, None, True, False))
    assert joiner.shift is None and answer == (1.5, 2.8, "coarse")
    # The shift there was stays, if there was one.
    joiner = join.Joiner()
    in_turn(joiner, (100, True, True, False), (601, None, True, False), (25, (9.0, 9.0), True, False),
            (5, None, True, False), (51, True, None, False), (1, None, True, False))
    assert joiner.shift == pytest.approx(OFF_BACK) and not joiner._apart


def _with_ten_that_wait(joiner, *then):
    """100 good, the last 10 of them 3° further apart, then P4 gone."""
    for n, t in enumerate(ticks(0, 0.1)):
        joiner.step(t, (6.0 if n >= 90 else 3.0, 2.0), off((3.0, 2.0)), settling=False)
    in_turn(joiner, *then, start=0.1)
    return joiner


def test_a_flicker_drops_only_its_own():
    """The good differences from before the loss still wait when it comes and goes. They count."""
    joiner = _with_ten_that_wait(join.Joiner(), (3, None, True, False), (3, (9.0, 9.0), True, False), (30, None, True, False),
                                 (51, True, None, False), (1, None, True, False))
    assert joiner.shift == pytest.approx((1.5 + 3.0 * 10 / 100, -0.8))


def test_the_shift_stands_still_when_settling_is_told_with_p4_gone():
    """What waited has counted meanwhile. It is for the next shift, not for this one."""
    joiner = _with_ten_that_wait(join.Joiner(), (40, None, True, False))
    assert joiner.shift == pytest.approx(OFF_BACK) and len(joiner._apart) == 100
    in_turn(joiner, (20, None, True, True), start=0.14)
    assert joiner.shift == pytest.approx(OFF_BACK)


def test_a_clock_set_anew_while_settling():
    joiner = join.Joiner()
    tell(joiner, ticks(10, 0.6), False)
    tell(joiner, ticks(10.6, 0.02), True)
    # Settling still, on the new clock: nothing is given that a first sample would be, and the shift is forgotten.
    assert joiner.step(1.0, (3.0, 2.0), (1.0, 1.0), settling=True) == (1.0, 1.0, "coarse")
    assert joiner.shift is None and joiner.refused == 0
    tell(joiner, ticks(1.001, 0.02), True)
    assert tell(joiner, ticks(1.021, 0.05), False)[1] == ["coarse"] * 29 + ["fine"] * 21
    # What waited is forgotten too, and so is what was told.
    joiner = join.Joiner()
    tell(joiner, ticks(10, 0.6), False)
    tell(joiner, [1.0], False, fine=False)
    tell(joiner, [1.03], False, fine=False)
    assert joiner.shift is None and not joiner._waiting
    joiner = join.Joiner()
    tell(joiner, [10.0], True)
    assert joiner.step(1.0, (3.0, 2.0), None) == (3.0, 2.0, "fine")


def test_a_refused_sample_tells_nothing():
    joiner = join.Joiner()
    tell(joiner, ticks(0, 0.1), False)
    for t in (0.05, NAN):
        assert nowhere(joiner.step(t, (3.0, 2.0), off((3.0, 2.0)), settling=True))
    assert joiner.refused == 2
    assert joiner.step(0.1, (3.0, 2.0), off((3.0, 2.0))) == (3.0, 2.0, "fine"), "what stands is what was told before"
    joiner.step(0.101, None, off((3.0, 2.0)))
    assert joiner.shift == pytest.approx((1.5, -0.8)), "nothing that waited was dropped"


def test_told_on_some_steps_only_the_last_word_stands():
    joiner = join.Joiner()
    tell(joiner, ticks(0, 0.1), False)
    tell(joiner, [0.1], True)
    assert set(feed(joiner, ticks(0.101, 0.1))[1]) == {"coarse"}, "left out while settling: it settles still"
    tell(joiner, [0.201], False)
    assert set(feed(joiner, ticks(0.202, 0.1))[1]) == {"fine"}
    # And left out while not: the 20 ms go on being waited for.
    for t in ticks(0.302, 0.019):
        joiner.step(t, (9.0, 9.0), (0.0, 0.0))
    feed(joiner, [0.321], fine=False)
    assert joiner.shift == pytest.approx((1.5, -0.8))


def test_not_told_nothing_waits():
    """The first word is not told back in time: what counted before it stays."""
    joiner = join.Joiner()
    feed(joiner, ticks(0, 0.01))
    tell(joiner, [0.01], True)
    assert joiner.shift == pytest.approx((1.5, -0.8))
    joiner = join.Joiner()
    feed(joiner, ticks(0, 0.01))
    feed(joiner, [0.01], fine=False)
    assert joiner.shift == pytest.approx((1.5, -0.8))


def test_what_settles_teaches_no_slope_and_the_slope_is_used_while_it_does():
    """Every half second fine swings by a degree that goes with the pupil: 10 ms before settling is told, and 90 ms while it is."""
    def learn(mark, seconds=20.0):
        joiner = join.Joiner()
        for t in ticks(0, seconds, 200):
            mm = 3.0 + 0.3 * math.sqrt(2) * math.sin(t)
            into = t % 0.5
            swing = 5.0 * (mm - 3.0) if 0.2 - 1e-9 < into < 0.3 - 1e-9 else 0.0
            joiner.step(t, (3.0 + swing, 2.0), off((3.0 + 0.6 * mm, 2.0 - 0.2 * mm)), mm, mark and 0.21 - 1e-9 < into < 0.3 - 1e-9)
        return joiner
    joiner = learn(True)
    for n, mm in enumerate((3.5, 5.0, 6.0)):
        x, y, name = joiner.step(20.0 + n / 200, (9.0, 9.0), off((3.0 + 0.6 * mm, 2.0 - 0.2 * mm)), mm, settling=True)
        assert name == "coarse" and abs(x - 3.0) < 0.02 and abs(y - 2.0) < 0.02
    assert joiner.slope == (pytest.approx(-0.6), pytest.approx(0.2))
    joiner = learn(False)
    joiner.step(20.0, None, off((3.0, 2.0)), 3.0, settling=False)
    assert joiner.slope[0] > -0.4, "unmarked, the swing leans the slope: this test can see it"


@pytest.mark.parametrize("settles", [False, True])
def test_a_gap_counts_as_50_ms_toward_the_10_s(settles):
    """A second without fine, or of settling, is not one that was learned from."""
    def learn(until):
        joiner = join.Joiner()
        for t in ticks(0, until, 200):
            mm, gone = 3.0 + 0.5 * math.sin(t), 9.0 - 1e-9 < t < 10.0 - 1e-9
            joiner.step(t, None if gone and not settles else (3.0, 2.0), off((3.0 + 0.6 * mm, 2.0)), mm, settling=gone and settles)
        joiner.step(until, None, off((3.0, 2.0)), 3.0, settling=False)
        return joiner.slope
    assert learn(10.9) is None
    assert learn(11.2) == (pytest.approx(-0.6), pytest.approx(0, abs=1e-9))


def test_the_slope_stands_still_on_coarse():
    """What waited when P4 went is learned from while coarse is in use. It is for the next slope."""
    joiner = join.Joiner()
    for t in ticks(0, 20.0, 200):
        mm = 3.0 + 0.3 * math.sqrt(2) * math.sin(t)
        joiner.step(t, (6.0 if t > 19.984 else 3.0, 2.0), off((3.0 + 0.6 * mm, 2.0)), mm, settling=False)
    joiner.step(20.0, None, off((3.0, 2.0)), mm, settling=False)
    slope, learned = joiner.slope, joiner._learned
    for t in ticks(20.005, 0.05, 200):
        joiner.step(t, None, off((3.0, 2.0)), mm, settling=False)
        assert joiner.slope == slope
    assert joiner._learned > learned


def test_what_waits_is_bounded():
    joiner = join.Joiner()
    for t in ticks(0, 2.0):
        joiner.step(t, (3.0, 2.0), off((3.0, 2.0)), settling=1.0 <= t < 1.1)
        assert len(joiner._apart) <= 500 and len(joiner._waiting) <= 20
    assert len(joiner._apart) == 500 and len(joiner._waiting) == 20


@RATES
def test_a_simulated_swing_after_a_saccade_is_not_in_gaze_nor_in_the_shift(rate):
    """The swing is made up: a lens that lags in the saccade and rings for some tens of ms after it."""
    steps, truth = trying.swinging(rate, noise_deg=0.0)

    def join_them(until, told=True, **kw):
        """The most that gaze is off from the first report until 60 ms after the saccade, and that the shift is once P4 is lost at `until`."""
        joiner, worst = join.Joiner(**kw), 0.0
        for (t, fine, coarse, settling), at in zip(steps, truth):
            if t >= until - 1e-9:
                break
            x, y, _ = joiner.step(t, fine, coarse, settling=settling and told)
            if settling:
                worst = max(worst, math.dist((x, y), at))
        joiner.step(until, None, coarse, settling=False)
        return worst, math.dist(joiner.shift, OFF_BACK)
    for until in (0.44, 0.7):  # after the first saccade, and after both
        worst, leans = join_them(until)
        assert worst < 0.01 and leans < 0.001
    assert join_them(0.44, settle_wait_s=0.0)[1] > 0.001, "the samples from before the report"
    worst, leans = join_them(0.44, told=False)
    assert worst > 0.7 and leans > 0.02, "not marked, it shows: this test can see it"


# ------------------------------------------------------------------------------------- the fast rules


def fired(rule, steps):
    return [at for step in steps if (at := rule.step(*step)) is not None]


def at_speeds(speeds, rate=1000, x=0.0):
    """Steps along the horizontal at these speeds, the first standing at `x`."""
    steps = [(0.0, x, 0.0)]
    for n, speed in enumerate(speeds, 1):
        x += speed / rate
        steps.append((n / rate, x, 0.0))
    return steps


@pytest.mark.parametrize("rate,soonest,latest", [(1000, 7.0, 8.5), (500, 9.5, 11.5)])
def test_the_fast_rule_fires(rate, soonest, latest):
    """10° in 45 ms, beginning on a sample. Between samples it can be up to one sample later."""
    (at,) = fired(join.Fast(), trying.saccade(10.0, 0.045, rate))
    assert soonest <= 1000 * at <= latest


@RATES
def test_between_samples_the_fast_rule_fires_at_most_one_sample_later(rate):
    begins = np.arange(20) / 20
    late = [
        1000 * (fired(join.Fast(), trying.saccade(10.0, 0.045, rate, begins=b / rate))[0] - b / rate)
        for b in begins
    ]
    low, high = {1000: (7.2, 8.3), 500: (9.7, 11.8)}[rate]
    assert low <= min(late) and max(late) <= high
    assert max(late) - min(late) == pytest.approx(950 / rate, abs=1e-6)


def test_three_speeds_above_the_line_not_two_and_not_three_at_it():
    assert fired(join.Fast(), at_speeds([0, 61, 61, 0, 61, 61, 0])) == []
    assert fired(join.Fast(), at_speeds([0, 61, 61, 61])) == [0.004]
    assert fired(join.Fast(), at_speeds([0, 59.9, 59.9, 59.9, 59.9])) == []
    assert fired(join.Fast(samples=1), at_speeds([0, 61])) == [0.002]


def test_one_movement_fires_once():
    """One slow speed in the middle of a saccade is noise; three running are its end."""
    fast = [200.0] * 5
    assert fired(join.Fast(), at_speeds(fast + [10] + fast + [10, 10] + fast)) == [0.003]
    assert fired(join.Fast(), at_speeds(fast + [10, 10, 10] + fast)) == [0.003, 0.011]


def test_a_lost_sample_restarts_the_count():
    steps = at_speeds([200.0] * 8)
    for lost in ((NAN, NAN), (NAN, 0.0), (0.0, NAN), (INF, 0.0)):
        gone = [*steps[:3], (steps[3][0], *lost), *steps[4:]]
        # 2 speeds before it. After it, one sample to stand on and three speeds.
        assert fired(join.Fast(), gone) == [steps[7][0]]
    # Nor does a loss count toward the end of a movement.
    broken = at_speeds([200.0] * 5 + [0.0] * 6 + [200.0] * 4)  # two slow speeds, the loss, two slow speeds
    broken[8] = (broken[8][0], NAN, NAN)
    assert len(fired(join.Fast(), broken)) == 1
    line = join.Line(5, 0, 1, 0)
    xs = [0, 0, 6, NAN, 6, 6, 6]
    assert fired(join.Crossed(line), [(n / 1000, x, 0) for n, x in enumerate(xs)]) == [0.005]


def test_speed_is_true_visual_angle():
    """At 30° to the side, a degree up on the screen's own scale is less than a degree of turning."""
    def sweep(x, speed):
        return [(n / 1000, x, n * speed / 1000) for n in range(6)]
    assert len(fired(join.Fast(), sweep(0.0, 65.0))) == 1
    assert fired(join.Fast(), sweep(30.0, 68.0)) == []  # 68 × cos 30° = 59
    assert len(fired(join.Fast(), sweep(30.0, 70.5))) == 1
    # The other axis and the sign are no different.
    assert len(fired(join.Fast(), [(t, y, -x) for t, x, y in sweep(0.0, 65.0)])) == 1
    assert fired(join.Fast(), [(n / 1000, 91.0 + n, 0.0) for n in range(6)]) == [], "no gaze is past 90°"


def test_crossing_needs_two_past_the_line():
    def crossings(xs, line=join.Line(5, 0, 1, 0), **kw):
        return [round(1000 * at) for at in fired(join.Crossed(line, **kw), [(n / 1000, x, 0) for n, x in enumerate(xs)])]
    assert crossings([0, 0, 6, 0, 6, 0]) == []
    assert crossings([0, 0, 6, 6, 6]) == [3]
    assert crossings([0, 0, 5, 5, 5]) == [], "on the line is not past it"
    assert crossings([6, 6, 6]) == [], "nobody saw it on the near side"
    assert crossings([6, 6, 0, 0, 6, 6, 0, 6, 6, 0, 0, 6, 6]) == [5, 12], "once, until it has gone back"
    assert crossings([0, 0, 0, 6, 6, 6], samples=3) == [5]
    assert crossings([0, 0, 6, 6, 6], samples=3) == [], "as many are needed on the near side"
    assert crossings([0, 0, -6, -6], join.Line(-5, 0, -1, 0)) == [3]
    up = join.Crossed(join.Line(0, 5, 0, 1))
    assert fired(up, [(0, 9, 0), (1, 9, 0), (2, 0, 6), (3, 0, 6)]) == [3]


def test_the_fast_rules_refuse_a_time_that_does_not_go_forward():
    for rule in (join.Fast(), join.Crossed(join.Line(0.1, 0, 1, 0))):
        steps = at_speeds([0.0] * 3 + [200.0] * 4)
        again = [*steps[:6], steps[5], (steps[2][0], 50.0, 0.0), (NAN, 50.0, 0.0), *steps[6:]]
        assert fired(rule, again) == fired(type(rule)(*_settings(rule)), steps) != []
        assert rule.refused == 3


def _settings(rule):
    return (rule.line,) if isinstance(rule, join.Crossed) else ()


def test_coming_back_to_fine_does_not_fire_the_fast_rule():
    """The return puts a pupil's error right in one step: one speed, however great."""
    joiner, fast = join.Joiner(), join.Fast()
    at = (3.0, 2.0)
    came = []
    for n in range(1000):
        moved = 0.0 if n < 300 else 2.0
        x, y, name = joiner.step(n / 1000, None if 200 <= n < 600 else at, off((at[0] + moved, at[1])))
        came.append(name)
        assert fast.step(n / 1000, x, y) is None
    assert came[649:651] == ["coarse", "fine"]


# ------------------------------------------------------------------------------------- in fixation


def test_the_simulated_gaze_is_simeyes_own():
    """The tool turns states into degrees itself, for speed. The same numbers come from the truth."""
    camera = cameras.load(ROOT / "cameras" / "example.toml")
    eye = simeyes.Eye()
    states = simmotion.trace(0.05, 1000, np.random.default_rng(1), saccades=False, blinks=False)
    signal = np.array([np.subtract(t.p1, t.p4) for t in (simeyes.truth(camera, eye, s) for s in states)])
    still = simeyes.truth(camera, eye, simeyes.State(0, 0, 5, 3.6, -4))
    right = simeyes.truth(camera, eye, simeyes.State(1, 0, 5, 3.6, -4))
    up = simeyes.truth(camera, eye, simeyes.State(0, 1, 5, 3.6, -4))
    zero = np.subtract(still.p1, still.p4)
    per_deg = np.subtract(right.p1, right.p4)[0] - zero[0], np.subtract(up.p1, up.p4)[1] - zero[1]
    assert np.allclose((signal - zero) / per_deg, trying.fine_gaze(states), atol=1e-9)
    coarse = [(t.pupil[0] - t.p1[0]) * camera.um_per_px / 1000 for t in (still, right)]
    assert abs(coarse[1] - coarse[0]) == pytest.approx(trying.coarse_mm_per_deg(eye))


def _quiet(minutes):
    return trying.false_starts(trying.fixation(60 * minutes, 1000, noise_deg=0.0065, seed=minutes), 1000, 60.0)


def test_the_fast_rule_is_quiet_in_fixation():
    """One minute here, ten in the full check. At four times the noise they are counted, not hidden."""
    assert _quiet(1) == 0
    noisy = trying.fixation(60, 1000, noise_deg=4 * 0.0065, seed=1)
    many = trying.false_starts(noisy, 1000, 60.0)
    assert many > 100
    assert trying.false_starts(noisy, 1000, 100.0) < many


@pytest.mark.long
def test_the_fast_rule_is_quiet_in_ten_minutes_of_fixation():
    assert _quiet(10) == 0


# ------------------------------------------------------------------------------------- golden traces


def _number(value):
    return NAN if value is None else float(value)


def test_the_golden_traces():
    """Each trace's answers are the reference's own, when its inputs are read back from the file."""
    paths = sorted(GOLDEN.glob("*.json"))
    assert [p.stem for p in paths] == sorted(trying.TRACES)
    seen = set()
    for path in paths:
        trace = json.loads(path.read_text(encoding="utf-8"))
        joiner = join.Joiner(trace["keep_s"], trace["back_s"], trace.get("settle_wait_s", 0.02))
        fast = join.Fast(trace["speed_deg_s"], trace["speed_samples"])
        crossed = join.Crossed(join.Line(*trace["line"]), trace["line_samples"])
        assert ("settling" in trace["columns"]) == ("settle_wait_s" in trace) == path.stem.startswith("settling_")
        for row in trace["steps"]:
            assert len(row) == len(trace["columns"])
            step = dict(zip(trace["columns"], row))
            t, x, y, name, sped, past = (step[k] for k in ("t", "x", "y", "signal", "fast", "crossed"))
            pair = [None if p is None else tuple(map(float, p)) for p in (step["fine"], step["coarse"])]
            answer = joiner.step(float(t), *pair, pupil_mm=step.get("pupil_mm"), settling=step.get("settling"))
            assert answer[2] == name, (path.stem, t)
            assert answer[:2] == pytest.approx((_number(x), _number(y)), abs=1e-8, nan_ok=True), (path.stem, t)
            assert fast.step(float(t), *answer[:2]) == sped, (path.stem, t)
            assert crossed.step(float(t), *answer[:2]) == past, (path.stem, t)
            seen |= {name, *(["fast"] if sped is not None else []), *(["crossed"] if past is not None else [])}
    assert seen == {"fine", "coarse", None, "fast", "crossed"}


def test_the_settling_traces_hold_what_they_are_for():
    """Every word told and none, both signals while it settles, and fine good but not given."""
    seen = set()
    for path in GOLDEN.glob("settling_*.json"):
        trace = json.loads(path.read_text(encoding="utf-8"))
        for row in trace["steps"]:
            step = dict(zip(trace["columns"], row))
            seen.add((step["settling"], step["fine"] is not None, step["coarse"] is not None, step["signal"]))
    assert {(True, True, True, "coarse"), (True, True, False, None), (True, False, True, "coarse"), (True, False, False, None),
            (False, True, True, "coarse"), (False, True, True, "fine"), (None, True, True, "coarse"), (None, True, True, "fine")} <= seen
    assert not {s for s in seen if s[0] and s[3] == "fine"}


def test_a_trace_fails_a_joiner_with_20_ms_built_in():
    """`settle_wait_s` is a setting: one trace has another, and its answers show it."""
    trace = json.loads((GOLDEN / "settling_lost_image_before.json").read_text(encoding="utf-8"))
    assert trace["settle_wait_s"] == 0.035

    def off_by(**kw):
        joiner, worst = join.Joiner(**kw), 0.0
        for row in trace["steps"]:
            step = dict(zip(trace["columns"], row))
            x, _, name = joiner.step(step["t"], step["fine"], step["coarse"], settling=step["settling"])
            worst = max(worst, abs(x - step["x"]) if name else 0.0)
        return worst
    assert off_by(settle_wait_s=0.035) <= 1e-8 < 1e-6 < off_by()


def test_the_golden_files_are_the_tools_own(tmp_path):
    def run(*args):
        return subprocess.run([sys.executable, TOOL, "--golden", *args], capture_output=True, text=True)
    came = run("--check")
    assert came.returncode == 0, came.stdout + came.stderr
    assert run("--dir", tmp_path).returncode == 0
    (tmp_path / "other.json").write_text("{}")
    changed = tmp_path / "blink_and_lost_image.json"
    changed.write_text(changed.read_text().replace('"fine"', '"coarse"', 1))
    (tmp_path / "fine_never_seen.json").unlink()
    came = run("--check", "--dir", tmp_path)
    assert came.returncode == 1
    assert came.stdout.splitlines() == [
        "differs: blink_and_lost_image.json", "missing: fine_never_seen.json", "not one of ours: other.json",
    ]


def _record():
    records = sorted(RECORDS.glob("*-joining.md"))
    assert records, "run tools/try_joining.py"
    return records[-1].read_text(encoding="utf-8")


def test_the_record_says_it_is_simulated_and_holds_what_the_code_gives():
    assert "**This is a simulation, not a measurement.**" in _record()
    for line in (*trying.pupil_table(), *trying.soonest_table()):
        assert line in _record()


@pytest.mark.long
def test_the_record_holds_what_scattered_misses_cost():
    """The record's hour-long counts of false starts are not redone here: `tools/try_joining.py` does."""
    for line in trying.lost_table():
        assert line in _record()
