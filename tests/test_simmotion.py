"""The simulated movement has the rates, sizes and durations it was given, and P1 never trembles."""

from __future__ import annotations

from dataclasses import replace
from pathlib import Path

import numpy as np
import pytest

from wl_xeyes import cameras, simeyes, simmotion

CAMERA = cameras.load(Path(__file__).resolve().parent.parent / "cameras" / "example.toml")
EYE = simeyes.Eye()


@pytest.mark.parametrize("rate_hz", [1000, 500])
def test_jitter_is_p4s_alone_and_in_its_band(rate_hz):
    def states(jitter):
        return simmotion.trace(60, rate_hz, np.random.default_rng(1), saccades=False, blinks=False, jitter=jitter)

    def places(trace):
        """P1, P4 and the pupil's center at each image, µm."""
        truths = (simeyes.truth(CAMERA, EYE, s) for s in trace)
        return np.array([(t.p1, t.p4, t.pupil) for t in truths]).transpose(1, 0, 2) * CAMERA.um_per_px

    (p1, p4, pupil), (still_p1, still_p4, still_pupil) = places(states(True)), places(states(False))
    moved = p4 - still_p4
    assert len(moved) == 60 * rate_hz
    assert np.array_equal(p1, still_p1), "P1 trembles"
    assert np.array_equal(pupil, still_pupil)
    hz = np.fft.rfftfreq(len(moved), 1 / rate_hz)
    for axis in moved.T:
        power = np.abs(np.fft.rfft(axis - axis.mean())) ** 2
        band = (hz >= 30) & (hz <= 180)
        assert 1.2 <= np.sqrt(np.mean((axis - axis.mean()) ** 2)) <= 1.8
        assert power[~band].sum() < 0.05 * power.sum()
        smooth = np.convolve(power, np.ones(601) / 601, "same")  # 10 Hz wide
        assert 60 <= hz[np.argmax(smooth)] <= 80


def test_jitter_that_the_rate_cannot_hold_is_refused():
    with pytest.raises(ValueError, match="cannot be sampled at 250"):
        simmotion.trace(1, 250, np.random.default_rng(1))


def test_blinks_come_as_often_and_last_as_long_as_the_spikes():
    """An hour, in ten-minute pieces. The whole pupil's cover is judged as the camera sees it."""
    rate, durations = 500, []
    for seed in range(6):
        trace = simmotion.trace(600, rate, np.random.default_rng(seed), jitter=False)
        lid = np.array([s.lid_upper_mm for s in trace])
        low = np.nonzero(lid < simmotion.LID_UPPER_MM)[0]
        hidden = np.zeros(len(trace), bool)
        hidden[low] = [simeyes.covered(CAMERA, EYE, trace[i]) == 1.0 for i in low]
        edges = np.flatnonzero(np.diff(np.r_[0, hidden.astype(int), 0]))
        durations += list((edges[1::2] - edges[::2]) * 1000 / rate)
        # Every time the lid comes down, it covers the whole pupil.
        assert len(edges) // 2 == np.count_nonzero(np.diff(np.r_[0, (lid < simmotion.LID_UPPER_MM).astype(int)]) == 1)
    assert len(durations) / 60 == pytest.approx(6.6, rel=0.15)
    assert np.median(durations) == pytest.approx(38, rel=0.20)
    assert max(durations) <= 110


def test_no_blink_covers_the_pupil_longer_than_the_longest_seen():
    rng = np.random.default_rng(2)
    times = [simmotion._covered_ms(rng) for _ in range(20000)]
    assert 105 < max(times) <= 108
    assert np.median(times) == pytest.approx(38, rel=0.02)


def test_a_blink_hides_both_reflections_and_the_lids_never_cross():
    trace = simmotion.trace(60, 500, np.random.default_rng(3))
    assert all(s.lid_lower_mm <= s.lid_upper_mm for s in trace)
    shut = [s for s in trace if simeyes.covered(CAMERA, EYE, s) == 1.0]
    assert shut and not any(simeyes.truth(CAMERA, EYE, s).p4_visible for s in shut)


def test_gaze_drifts_jumps_and_stays_where_p4_can_be_seen():
    def gaze(**parts):
        trace = simmotion.trace(60, 1000, np.random.default_rng(4), blinks=False, jitter=False, **parts)
        return np.array([(s.az_deg, s.el_deg) for s in trace])

    drifting = np.hypot(*np.diff(gaze(saccades=False), axis=0).T) * 1000
    assert np.median(drifting) == pytest.approx(simmotion.DRIFT_DEG_PER_S, rel=0.15)
    looking = gaze()
    speed = np.hypot(*np.diff(looking, axis=0).T) * 1000
    starts = np.count_nonzero(np.diff((speed > 30).astype(int)) == 1)
    assert 80 <= starts <= 180  # one to three a second
    assert 200 < speed.max() < 1000
    assert (np.abs(looking).max(axis=0) < np.add(simmotion.WITHIN_DEG, 0.5)).all()


def test_the_same_seed_gives_the_same_trace_and_parts_do_not_disturb_each_other():
    def trace(**parts):
        return simmotion.trace(20, 1000, np.random.default_rng(5), **parts)

    whole = trace()
    assert whole == trace()
    assert [replace(s, p4_extra_um=(0.0, 0.0)) for s in whole] == trace(jitter=False)
    assert [s.az_deg for s in whole] == [s.az_deg for s in trace(blinks=False)]
    for without in ("saccades", "blinks"):
        assert [s.p4_extra_um for s in whole] == [s.p4_extra_um for s in trace(**{without: False})]
