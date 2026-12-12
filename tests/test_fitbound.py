"""The best any fit can do, against numbers worked out elsewhere and against a fit that is run."""

from __future__ import annotations

import math

import numpy as np
import pytest

from wl_xeyes.fitbound import bound


def test_the_bound_is_the_known_one():
    assert bound(24, 1.1, 3) == pytest.approx(0.0373, abs=0.0005)
    assert bound(48, 1.1, 3) == pytest.approx(bound(24, 1.1, 3) / 2, rel=0.01)
    assert bound(24, 2.0, 6) == pytest.approx(0.0365, abs=0.0005)


@pytest.mark.parametrize("snr, best", [(24, 0.0454), (45, 0.0271), (90, 0.0160)])
def test_photon_noise_counts(snr, best):
    assert bound(snr, 1.1, 3, noise_e=20) == pytest.approx(best, abs=0.0005)


def test_between_pixels_it_differs_and_x_and_y_are_alike():
    """At one brightest pixel a spot on a corner holds more light, so it can be placed better."""
    assert bound(24, 1.0, 3, at=(0.5, 0.5)) < bound(24, 1.0, 3)
    assert bound(24, 1.0, 3, at=(0.3, 0.0)) == pytest.approx(bound(24, 1.0, 3, at=(-0.3, 0.0)))
    assert bound(24, 1.0, 3, at=(0.4, 0.1)) != pytest.approx(bound(24, 1.0, 3, at=(0.1, 0.4)), rel=1e-3)


@pytest.mark.parametrize("wrong", [(0, 1, 3), (24, 0, 3), (24, 1, 0), (math.nan, 1, 3), (24, 1, 3, 0)])
def test_nonsense_is_refused(wrong):
    with pytest.raises(ValueError):
        bound(*wrong)


def test_a_plain_fit_reaches_it():
    """A linear fit near the truth, on pictures drawn with equal noise: its spread is the bound's."""
    sigma, half, snr = 1.1, 3, 40.0

    def bell(x, s):
        return np.diff([math.erf((k - 0.5 - x) / (s * math.sqrt(2))) for k in range(-half, half + 2)])

    def picture(x, y, s):
        return np.outer(bell(y, s), bell(x, s))

    tall = snr / picture(0, 0, sigma).max()
    down, right = np.mgrid[-half : half + 1, -half : half + 1]
    step = 1e-4
    slopes = np.stack([
        tall * (picture(step, 0, sigma) - picture(-step, 0, sigma)) / (2 * step),
        tall * (picture(0, step, sigma) - picture(0, -step, sigma)) / (2 * step),
        tall * (picture(0, 0, sigma + step) - picture(0, 0, sigma - step)) / (2 * step),
        picture(0, 0, sigma), np.ones_like(right), right, down,
    ], -1).reshape(-1, 7)
    noise = np.random.default_rng(1).standard_normal((20_000, slopes.shape[0]))
    found = np.linalg.lstsq(slopes, noise.T, rcond=None)[0]
    assert found[0].std() == pytest.approx(bound(snr, sigma, half), rel=0.02)
