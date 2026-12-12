"""The best any fit of a small spot can do: the Cramér-Rao bound on its place.

The finder's P4 is judged against this, not against one number, because a dim spot cannot be placed
well by any method. Ours, from standard estimation theory.
"""

from __future__ import annotations

import math

import numpy as np


def bound(
    snr: float, sigma_px: float, half_px: int, noise_e: float | None = None, at: tuple[float, float] = (0.0, 0.0)
) -> float:
    """The smallest SD, in px along x, of any unbiased fit of height, width, place and tilted background.

    The spot is a round bell averaged over each pixel, on a patch of `2 * half_px + 1` pixels a side.
    `snr` is its brightest pixel above the background over one dark pixel's noise, as `simeyes.State`
    has it. `noise_e` is that noise in electrons, and adds the spot's own photon noise; `None` is equal
    noise on every pixel. `at` is the spot's place between pixels, x and y from the patch's middle; for
    the SD along y, swap them.
    """
    if not (snr > 0 and sigma_px > 0 and half_px >= 1 and (noise_e is None or noise_e > 0)):
        raise ValueError("snr, sigma_px, half_px and noise_e are above 0")
    across, across_move, across_widen = _side(at[0], sigma_px, half_px)
    down, down_move, down_widen = _side(at[1], sigma_px, half_px)
    shape = np.outer(down, across)
    height = snr / shape.max()
    y, x = np.mgrid[-half_px : half_px + 1, -half_px : half_px + 1]
    slopes = np.stack([
        height * np.outer(down, across_move), height * np.outer(down_move, across),
        height * (np.outer(down, across_widen) + np.outer(down_widen, across)),
        shape, np.ones_like(shape), x, y,
    ]).reshape(7, -1)
    variance = 1.0 if noise_e is None else 1 + height * shape.ravel() / noise_e
    return math.sqrt(np.linalg.inv(slopes / variance @ slopes.T)[0, 0])


def _side(center: float, sigma: float, half: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """A bell of height 1 averaged over each pixel of one axis, and how it changes as the center and
    the width grow."""
    edge = (np.arange(-half, half + 2) - 0.5 - center) / sigma
    bell = np.exp(-(edge**2) / 2)
    area = np.array([math.sqrt(math.pi / 2) * math.erf(e / math.sqrt(2)) for e in edge])
    values = sigma * np.diff(area)
    return values, -np.diff(bell), np.diff(area) - np.diff(edge * bell)
