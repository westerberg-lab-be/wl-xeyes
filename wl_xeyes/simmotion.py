"""How a simulated eye moves: fixations that drift, saccades, blinks, and P4's own trembling.

One `State` for each image, for `simeyes.render`. Its numbers are the dual-Purkinje spike's, measured
on published recordings (§7b.8), or ASSUMED where said. Each call makes one eye. For a second eye of
the same animal, keep these states and give each a new `p4_extra_um` from `trembling`: real eyes share
part of that movement (the spike: coherence about 0.3 at 80-150 Hz), which is not modeled.
"""

from __future__ import annotations

import math

import numpy as np

from wl_xeyes.reach import CAMERA_BELOW_DEG
from wl_xeyes.simeyes import State

# The spike, §7b.8.
BLINKS_PER_MIN = 6.6
COVERED_MS = 38.0  # median time the whole pupil is covered
COVERED_LONGEST_MS = 108.0
TREMBLE_UM = 1.5  # RMS on each axis: 0.075-0.11 px of 16.2 µm
TREMBLE_HZ = (30.0, 70.0, 180.0)  # from, strongest, to
#: P1 − P4 drifts 2.5-2.6 px of 16.2 µm a second (median): 0.29 degrees a second at 0.144 mm a degree.
DRIFT_DEG_PER_S = 0.29

# ASSUMED.
DRIFT_MEMORY_S = 0.1  # how long the drift keeps its direction
WITHIN_DEG = (10.0, 8.0)  # gaze stays within this, across and up
FIXATION_S = (0.2, 0.6)
PUPIL_MM = 5.0
LID_UPPER_MM, LID_LOWER_MM = 3.6, -4.0  # open, both moving with the pupil
CLOSING_S, OPENING_S = 0.06, 0.12  # from fully open to the whole pupil covered, and back
BETWEEN_BLINKS_S = 1.0  # at least


def _noise(n: int, rate_hz: float, power, rng: np.random.Generator) -> np.ndarray:
    """Random movement on two axes, `(n, 2)`, SD 1, whose power at each frequency follows `power(hz)`."""
    share = power(np.fft.rfftfreq(n, 1 / rate_hz))
    both_sides = np.r_[share, share[1:(n + 1) // 2]].mean()
    if both_sides == 0:  # too short a trace to hold any of it
        return np.zeros((n, 2))
    white = np.fft.rfft(rng.standard_normal((n, 2)), axis=0)
    return np.fft.irfft(white * np.sqrt(share / both_sides)[:, None], n, axis=0)


def trembling(n: int, rate_hz: float, rng: np.random.Generator) -> np.ndarray:
    """P4's own movement, µm at the eye, `(n, 2)`: a band of noise with one broad peak, and nothing
    outside the band. The lens moves; the cornea, so P1, does not."""
    if rate_hz < 2 * TREMBLE_HZ[2]:
        raise ValueError(f"trembling up to {TREMBLE_HZ[2]:g} Hz cannot be sampled at {rate_hz:g} images a second")
    return TREMBLE_UM * _noise(n, rate_hz, lambda hz: np.interp(hz, TREMBLE_HZ, (0.0, 1.0, 0.0)), rng)


def _drift(n: int, rate_hz: float, rng: np.random.Generator) -> np.ndarray:
    """Drift since the start, degrees, `(n, 2)`: a speed that wanders around zero."""
    sd = DRIFT_DEG_PER_S / math.sqrt(2 * math.log(2))  # on each axis, for that median speed
    speed = sd * _noise(n, rate_hz, lambda hz: 1 / (1 + (2 * math.pi * hz * DRIFT_MEMORY_S) ** 2), rng)
    return np.cumsum(speed, axis=0) / rate_hz


def _saccades(drift: np.ndarray, rate_hz: float, rng: np.random.Generator) -> np.ndarray:
    """Gaze: the drift, with jumps to new places that also take out the drift so far. A saccade of A
    degrees lasts 21 + 2.2 A ms (general literature, ASSUMED) along a minimum-jerk path."""
    n, jumps, at_rest = len(drift), np.zeros_like(drift), np.zeros(2)
    at = int(rng.uniform(*FIXATION_S) * rate_hz)
    while at < n:
        step = rng.uniform(-1, 1, 2) * WITHIN_DEG - drift[at] - at_rest
        long = max(2, round((0.021 + 0.0022 * math.hypot(*step)) * rate_hz))
        after = at + long + max(1, int(rng.uniform(*FIXATION_S) * rate_hz))
        s = np.minimum(np.arange(min(after, n) - at) / long, 1.0)
        jumps[at:after] = at_rest + (s**3 * (10 - 15 * s + 6 * s**2))[:, None] * step
        at_rest = at_rest + step
        at = after
    return drift + jumps


def _covered_ms(rng: np.random.Generator) -> float:
    """How long one blink covers the whole pupil: 38 ms in the middle, never past the longest seen."""
    spread = math.log(COVERED_LONGEST_MS / COVERED_MS) / 2.5  # the longest of a hundred or so
    while True:
        covered = COVERED_MS * math.exp(spread * rng.standard_normal())
        if covered <= COVERED_LONGEST_MS:
            return covered


def _blinks(upper: np.ndarray, covers_at: np.ndarray, rate_hz: float, rng: np.random.Generator) -> np.ndarray:
    """Bring the upper lid down and up again. `covers_at` is the height at which it covers the whole
    pupil, at each image; it is at or below that for exactly the covered time drawn."""
    n, upper = len(upper), upper.copy()
    t = np.arange(n) / rate_hz
    whole = 60 / BLINKS_PER_MIN
    start = rng.exponential(whole - BETWEEN_BLINKS_S)
    while start < t[-1]:
        shut = start + CLOSING_S
        opens = shut + _covered_ms(rng) / 1000
        end = opens + OPENING_S
        during = (t >= start) & (t <= end)
        now = t[during]
        down = np.interp(now, [start, shut, opens, end], [0.0, 1.0, 1.0, 0.0])
        down = 1 - np.cos(down * math.pi / 2)  # fastest as it passes the pupil's far edge
        # A little further down while covered, so "covered" is not a matter of rounding.
        extra = 0.5 * np.sin(np.pi * np.clip((now - shut) / (opens - shut), 0, 1))
        upper[during] += down * (covers_at[during] - upper[during]) - extra
        start = max(start + BETWEEN_BLINKS_S + rng.exponential(whole - BETWEEN_BLINKS_S), end)
    return upper


def trace(
    seconds: float, rate_hz: float, rng: np.random.Generator,
    saccades: bool = True, blinks: bool = True, jitter: bool = True,
) -> list[State]:
    """One eye's states, one for each image. It starts near straight ahead and always drifts."""
    n = round(seconds * rate_hz)
    # Each part has its own random stream, so turning one off leaves the others as they were.
    for_drift, for_saccades, for_blinks, for_jitter = rng.spawn(4)
    gaze = _drift(n, rate_hz, for_drift)
    if saccades:
        gaze = _saccades(gaze, rate_hz, for_saccades)
    upper = np.full(n, LID_UPPER_MM)
    if blinks:
        upper = _blinks(upper, -_half_height_mm(gaze), rate_hz, for_blinks)
    extra = trembling(n, rate_hz, for_jitter) if jitter else np.zeros((n, 2))
    return [
        State(az, el, PUPIL_MM, lid, min(LID_LOWER_MM, lid), p4_extra_um=(right, down))
        for (az, el), lid, (right, down) in zip(gaze.tolist(), upper.tolist(), extra.tolist(), strict=True)
    ]


def _half_height_mm(gaze_deg: np.ndarray) -> np.ndarray:
    """From the pupil's center to its lowest point as the camera sees it, at each gaze: `simeyes`'s
    tilted disc, for the design's camera."""
    az, el = np.radians(gaze_deg).T
    below = math.radians(CAMERA_BELOW_DEG)
    # How much of the picture's vertical the disc's own normal takes up.
    normal_up = np.sin(el) * math.cos(below) + np.cos(el) * np.cos(az) * math.sin(below)
    return PUPIL_MM / 2 * np.sqrt(1 - normal_up**2)
