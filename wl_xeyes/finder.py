"""The judge: pupil, P1 and P4 in one picture, found slowly and plainly.

`include/xeyes/finder.hpp` is the same in C++, step for step and in the same order, and is what runs in
a session. `tests/test_agreement.py` holds the two together: **a fix made in one is made in the other,
in the same commit.** Written from papers and ours (`CLEANROOM.md`, "Each choice of method").

Pixels: x right, y down, a pixel's center at an integer. Settings are in mm at the eye, so they hold for
any camera. Whether to believe what was found is `validity`'s question, not this file's.
"""

from __future__ import annotations

import math
from collections.abc import Iterator
from dataclasses import dataclass, replace

import numpy as np

NAN2 = (math.nan, math.nan)


@dataclass(frozen=True)
class Settings:
    """Starting values, set on simulated eyes; re-set on the bench (XY-008)."""

    #: The picture is first averaged over squares of this many pixels.
    shrink: int = 4
    #: P4 is looked for this near its predicted place, and fitted on a square this wide.
    p4_search_mm: float = 0.30
    p4_patch_mm: float = 0.21
    #: The farthest P1 can be from the pupil's center.
    p1_reach_mm: float = 3.0
    #: P4 from the pupil's center, mm: right `a + b*u + c*v`, down `d + e*u + f*v`, with `(u, v)` the mm
    #: from the pupil's center to P1. These are the simulated person's eye; `learn_p4_model` learns an
    #: animal's.
    p4_model: tuple[float, float, float, float, float, float] = (0.467, -0.618, 0.0, 0.105, 0.0, -0.618)
    fit_steps: int = 6
    pupil_rays: int = 64
    #: P1 is fitted on a square this wide. Pixels at `full_dn` or above are full, and left out.
    p1_patch_mm: float = 0.39
    full_dn: int = 250
    #: How wide P1's patch of full pixels may be, smallest and largest.
    p1_full_mm: tuple[float, float] = (0.09, 0.45)
    #: The width (SD) each fit starts from.
    spot_sigma_mm: float = 0.035
    #: The smallest and largest pupil, across.
    pupil_mm: tuple[float, float] = (1.5, 9.0)
    #: A point of the pupil's edge this far off the ellipse is not on it.
    edge_miss_mm: float = 0.035
    #: The part of the rays that must end on the ellipse, or there is no pupil.
    edge_part: float = 0.30

    def __post_init__(self):
        if not 2 <= self.shrink <= 16 or not 1 <= self.fit_steps <= 50 or not 16 <= self.pupil_rays <= 256:
            raise ValueError("shrink is 2 to 16, fit_steps 1 to 50, pupil_rays 16 to 256")
        if not 1 <= self.full_dn <= 255:
            raise ValueError("full_dn is 1 to 255")
        if len(self.p4_model) != 6 or not all(map(math.isfinite, self.p4_model)):
            raise ValueError("p4_model is six finite numbers")
        sizes = (
            self.p4_search_mm, self.p4_patch_mm, self.p1_reach_mm, self.p1_patch_mm, self.spot_sigma_mm,
            self.edge_miss_mm, self.edge_part, *self.p1_full_mm, *self.pupil_mm,
        )
        if not all(0 < size <= 20 for size in sizes):
            raise ValueError("every distance is above 0 and at most 20 mm")
        if not self.p1_full_mm[0] < self.p1_full_mm[1] or not self.pupil_mm[0] < self.pupil_mm[1]:
            raise ValueError("the smallest size comes first")


@dataclass(frozen=True)
class Found:
    """What one picture shows. Anything not found is NaN. Heights are in image steps (DN).

    `axes_px` is the pupil's full width across its long and its short axis; `angle_rad` the long axis's
    angle from x toward y, in (-pi/2, pi/2]. **A height is the fitted bell's brightest pixel above its
    background**, so `p4_height / noise_dn` is `p4_snr` as `simeyes.State` has it. A misfit is the RMS of
    what the fit leaves, in noises. Lids are from the pupil's center, up positive.
    """

    pupil: tuple[float, float] = NAN2
    axes_px: tuple[float, float] = NAN2
    angle_rad: float = math.nan
    rays_used: int = 0
    p1: tuple[float, float] = NAN2
    p1_height: float = math.nan
    p1_sigma_px: float = math.nan
    p1_misfit: float = math.nan
    p4: tuple[float, float] = NAN2
    p4_height: float = math.nan
    p4_sigma_px: float = math.nan
    p4_misfit: float = math.nan
    noise_dn: float = math.nan
    lid_upper_mm: float = math.nan
    lid_lower_mm: float = math.nan
    #: How long each reflection's streak is, from end to end, where the eye moved during the exposure; 0 at rest. Used here and by
    #: `validity` only: the files have no column for it (format version 1 is frozen). A width above is the streak's too.
    p1_smear_px: float = 0.0
    p4_smear_px: float = 0.0
    #: How far from round P4 is: its spread one way less that the other way, as a length; 0 for a streak, whose line has it.
    p4_stretch_px: float = 0.0
    #: P1 had too few full pixels to be told by them, and was told by its P4, or by where it last was (weakness A2). For the console.
    p1_dim: bool = False
    #: Two or more spots could each be P1, nothing said which, and so there is none (weakness A3). For the console.
    p1_two: bool = False
    #: There is no P1, and a spot without full pixels, with a P4 of its own, would have been it but for its brightness: less than half of
    #: what P1's was when last believed (`p1_was`). It stays so until P1 is brighter or the tracker is started again (XY-124). For the console.
    p1_too_dim: bool = False
    #: How bright P1 was, `p1_height`, when it was last believed before this picture, however long ago; NaN if it never was. A spot
    #: without full pixels is held to it (`_dim_is_p1`).
    p1_was: float = math.nan
    p4_was: float = math.nan  # and P4, in the last such picture that had one to tell by


def find(image: np.ndarray, um_per_px: float, settings: Settings, previous: Found | None = None, held: bool = False) -> Found:
    """One picture, `uint8` and `(height, width)`. `previous` is what the picture before it gave: it
    helps to choose, and is never trusted over this picture. `held` is `Judge.p1_held`: that the P1 of `previous` was believed, and
    that `previous` is the image just before this one. Only then does P1's place say anything about this picture."""
    if image.ndim != 2 or image.dtype != np.uint8:
        raise ValueError("a picture is uint8, (height, width)")
    look = _Look(image, um_per_px, settings)
    # Near where the pupil last was, if the picture before showed it and P1; then the darkest places of the whole picture
    # (the design, §4.3, step 1). The first that gives a pupil with a full patch within P1's reach is taken; else the first
    # that gives a pupil; else the first place, as a pupil not traced (XY-091). A pupil from the near look that lies farther
    # than `PUPIL_NEAR_MM` from the last is only a first that gives one: the look began at its rim, and may have traced it badly.
    last = previous.pupil if previous is not None and math.isfinite(previous.pupil[0] + previous.p1[0]) else None
    first = taken = None
    for (rough, levels), near in look.dark_places(last):
        first = first or (rough, levels, None, 0)
        pupil, rays_used = look.pupil(rough, levels)
        if pupil is None:
            continue
        jumped = near and math.dist((pupil.x, pupil.y), last) > look.px(PUPIL_NEAR_MM)
        # Where the last P1 was dim, this one need not have full pixels either.
        if not jumped and (look.full_spots((pupil.x, pupil.y)) or (near and previous.p1_dim)):
            taken = (rough, levels, pupil, rays_used)
            break
        taken = taken or (rough, levels, pupil, rays_used)
    held = held and previous is not None and math.isfinite(previous.p1[0] + previous.pupil[0])
    was = math.nan if previous is None else previous.p1_height if held else previous.p1_was
    p4_was = math.nan if previous is None else previous.p4_height if held and _tells(
        previous.p4_height, previous.p4_misfit, previous.p4_sigma_px, look, previous.noise_dn) else previous.p4_was
    if first is None:
        return Found(p1_was=was, p4_was=p4_was)
    rough, levels, pupil, rays_used = taken or first
    seen: dict = {"noise_dn": levels.noise, "p1_was": was, "p4_was": p4_was}
    upper = math.nan
    if pupil is not None:
        upper, lower = look.lids(pupil, pupil.x, levels)
        seen |= dict(
            pupil=(pupil.x, pupil.y), axes_px=(2 * pupil.long, 2 * pupil.short), angle_rad=pupil.angle,
            rays_used=rays_used, lid_upper_mm=upper, lid_lower_mm=lower,
        )
    middle = rough if pupil is None else (pupil.x, pupil.y)
    # Where P1 should be, if it was believed in the image before: as far from the pupil's center as it was then.
    place = (middle[0] + previous.p1[0] - previous.pupil[0], middle[1] + previous.p1[1] - previous.pupil[1]) if held and pupil is not None else None
    before = None if previous is None or not math.isfinite(previous.p1[0]) else previous.p1
    spots, full = [], look.full_spots(middle)
    if len(full) > SPOTS:  # P1 may be one of those not looked at
        return Found(**seen, p1_two=True)
    for at, long in full:
        p1 = look.fit_p1(at, levels.noise, before)
        if look.streaks > STREAKS:
            return Found(**seen, p1_two=True)
        if p1 is None or long and p1.smear == (0.0, 0.0):
            p1, unsure = _Spot(*at, math.nan, math.nan, math.nan), True
        else:
            unsure = math.dist((p1.x, p1.y), at) > look.px(P1_OFF_PATCH_MM)
        if pupil is None or not look.on_a_lid(p1, pupil, levels):
            spots.append((p1, look.p4(p1, pupil, previous, levels, upper, [other for other, _ in full]), unsure))
    too_dim = False
    dim = not full  # and only then: a full patch that is not P1 may be the lid's, over P1
    if dim:
        for at in look.dim_spots(middle, levels):
            p1 = look.fit(at, look.half(settings.p1_patch_mm), levels.noise, leave_full_out=True)
            if p1 is None or p1.sigma < look.px(DIM_NARROWEST_MM) or (pupil is not None and look.on_a_lid(p1, pupil, levels)):
                continue
            p4 = look.p4(p1, pupil, previous, levels, upper, [])
            if _dim_is_p1(p1, p4, place, was, p4_was, look, levels):
                spots.append((p1, p4, False))
            elif _p4_tells(p4, look, levels.noise) and p4.height < p1.height:
                too_dim = True  # only its brightness was against it
    chosen = _choose(spots, place, look, levels.noise)
    if chosen is None or chosen[2]:
        seen |= dict(p1_two=len(spots) > 1, p1_too_dim=too_dim)
    else:
        p1, p4, _ = chosen
        seen |= dict(p1=(p1.x, p1.y), p1_height=p1.height, p1_sigma_px=p1.sigma, p1_misfit=p1.misfit, p1_smear_px=math.hypot(*p1.smear), p1_dim=dim)
        if p4 is not None:
            seen |= dict(p4=(p4.x, p4.y), p4_height=p4.height, p4_sigma_px=p4.sigma, p4_misfit=p4.misfit, p4_smear_px=math.hypot(*p4.smear), p4_stretch_px=p4.stretch)
    return Found(**seen)


def learn_p4_model(found: list[Found], um_per_px: float) -> tuple[float, ...]:
    """`Settings.p4_model` for one animal, by least squares over pictures in which all three were found,
    with the eye looking to many places. While learning, use a wide `p4_search_mm`."""
    places = [(f.pupil, f.p1, f.p4) for f in found if all(map(math.isfinite, (*f.pupil, *f.p1, *f.p4)))]
    if len(places) < 10:
        raise ValueError(f"{len(places)} pictures with pupil, P1 and P4: at least 10 are needed")
    pupil, p1, p4 = np.moveaxis(np.array(places), 1, 0) * um_per_px / 1000
    known = np.column_stack([np.ones(len(places)), p1 - pupil])
    if np.linalg.eigvalsh(np.cov((p1 - pupil).T))[0] < LEARN_SPREAD_MM**2:
        raise ValueError("the eye did not look to enough places, across and up and down")
    answer = np.linalg.solve(known.T @ known, known.T @ (p4 - pupil))
    return tuple(answer.T.ravel().tolist())


# ------------------------------------------------------------------------------------- fixed choices

UP, DOWN = -1, 1
#: Four sizes of dark place are tried, spread over the pupil's sizes; each box is this part of a size.
SIZES = 4
INNER, OUTER = 0.30, 0.75
PLACES_EVERY = 3
#: The pupil is looked for first this near where it last was: farther than it moves between two pictures at the limit of
#: believable speed (validity's `speed_mm_per_ms`, 0.12 mm a ms: 0.24 mm at 500 pictures a second, with room for a few
#: missed), and nearer than the middle of a dark place as large as the smallest pupil (`pupil_mm`, 1.5 mm) beside it. Then,
#: over the whole picture, at most this many places, best first, each clear of the boxes of those before it: enough to step
#: along a black band across the picture (XY-091). Both are ours.
PUPIL_NEAR_MM = 1.0
DARK_PLACES = 6
#: The pupil must be darker than what is around it by this many noises.
CONTRAST_NOISES = 5.0
#: The pupil ends this part of the way up from its level, and an edge is at least this part of the contrast.
ENDS_AT, EDGE_STEP = 0.30, 0.25
#: The edge itself is this part of the way from the dark before it to the light after it. A little over
#: half: the stretch after it starts where the blurred edge is not yet quite light.
EDGE_AT = 0.55
SMALLEST_NOISE = math.sqrt(1 / 12)  # of rounding to whole steps
#: Each side of an edge is averaged from here to here, mm away from it.
BESIDE_MM = (0.06, 0.12)
#: A ray is the mean of three lines this far apart: an iris is not even, and this evens it.
BESIDE_RAY_MM = 0.045
#: And it must still be lighter from here to here past the edge, farther than P4 is wide.
BEYOND_MM = (0.18, 0.33)
#: A ray ending this far from the middle of the five around it has met something else.
ODD_RAY_MM = 0.30
#: How much of the pupil's edge, to each side of straight up or down, a lid is tried to hide.
LID_HIDES_DEG = (0.0, 30.0, 45.0, 60.0, 75.0)
FLATTEST = 0.45  # of the pupil's short axis over its long one: 60 degrees aside is 0.5
REFITS = 3
#: A lid is looked for in a strip this wide to each side, as a step between two stretches this long.
LID_STRIP_MM, LID_STRETCH_MM = 0.30, 0.24
LID_FAR_MM = 7.0  # as far from the pupil's center as one is looked for
LID_STEP = 0.35  # of the pupil's contrast
LID_ON_PUPIL_MM = 0.10  # cut short by this much, up and down, through the pupil's middle
#: The iris's level is read from here to here beside the pupil, this far up and down.
IRIS_MM = (0.12, 0.30, 0.15)
#: A spot this near a lid's edge is taken for the lid's own reflection.
LID_CLEAR_MM = 0.20
SPOTS = 8  # at most, as P1: with more patches of full pixels than this there is none, since P1 may be one not looked at
#: P1 lies this near the middle of its full pixels. Two reflections 0.13 to 0.25 mm apart fill one patch, and a fit settles on either. Ours.
P1_OFF_PATCH_MM = 0.05
#: Of two spots without a P4 the one that is where P1 was in the image before is P1, if it was believed there: this near that place, from the
#: pupil's center, which is as far as P1 can go in 2 ms at the limit of believable speed (validity's `speed_mm_per_ms`), and nearer than
#: this part of the way to the next one. Ours.
FOLLOW_MM, FOLLOW_NEARER = 0.25, 0.5
#: The lid is looked for this far to each side of a spot, clear of its light.
BESIDE_SPOT_MM = 0.45
#: P1 as the lamp's die makes it when it is sharp and full is a square, which a round bell places 0.1 to 1.1 arcmin off
#: (XY-037), with a misfit that need not show it. So P1 is fitted as a blurred square too, and the better fit of the two
#: taken. Ours. The square's fit: at most this many damped steps (Levenberg 1944, Marquardt 1963), starting from a blur
#: this part of `spot_sigma_mm`, no sharper than its smallest part, and a half side no smaller than its smallest part; the
#: damping starts here, and grows or shrinks by these as a step is refused or taken.
SQUARE_STEPS = 20
SQUARE_START, SQUARE_SHARPEST, SQUARE_SMALLEST = 0.4, 0.1, 0.05
SQUARE_DAMP, SQUARE_HARDER, SQUARE_EASIER = 1e-3, 10.0, 0.3
#: It has settled, and stops before its last step, once a step would move it less than this, px, and make the fit better
#: by less than this part.
SQUARE_SETTLED_PX, SQUARE_SETTLED_PART = 1e-3, 1e-3
#: In a saccade the eye turns while the image is exposed, and P1 and P4 are streaks: the spot at rest, spread evenly along a
#: short straight line, whose middle is where the eye was at the middle of the exposure (weakness A1 of the comparison; ours,
#: from the optics). P1 is fitted so where nothing at rest fits it this well (its misfit, in noises), or its full pixels lie
#: along a line; P4 then too, for the two move together. The line is summed at these places along it, by these weights
#: (Gauss and Legendre's of five, on -0.5 to 0.5). No streak is longer than these: P1 moves 0.091 mm and P4 0.235 mm a degree
#: (Wu et al. 2023, people), so at 1000 degrees a second and 1 ms, 0.09 and 0.24 mm, and some room.
SMEAR_TRIED = 1.8
SMEAR_AT = tuple(t / 2 for t in (-0.906179845938664, -0.5384693101056831, 0.0, 0.5384693101056831, 0.906179845938664))
SMEAR_PART = tuple(w / 2 for w in (0.2369268850561891, 0.4786286704993665, 0.5688888888888889, 0.4786286704993665, 0.2369268850561891))
SMEAR_STEPS = 25
#: Such a fit takes long. An image with more spots than this that would need one gives no P1: they would hardly be told apart either.
STREAKS = 2
SMEAR_P1_MM, SMEAR_P4_MM = 0.18, 0.36
#: P4's fit starts from P1's streak, this many times as long. It must lie along it: the sine of the angle between them at most this.
SMEAR_P4_OVER_P1, SMEAR_ASIDE = 2.5, 0.5
#: And be from this to this many times P1's. Where P1's is at least this long, a P4 that is no such streak is none.
SMEAR_P4_RATIO, SMEAR_SURE_MM = (2.1, 3.5), 0.05
#: Neither spot is called a streak below this length: it is then as well fitted at rest.
SMEAR_LEAST_MM = 0.02
#: A spot farther than this from where P1 was in the picture before is not P1 on its way: 8 ms at the limit of believable speed.
SMEAR_FROM_MM = 1.0
#: A P1 without a full patch: patches of at least this many pixels are looked at, a spot is no narrower than this (the least any image
#: of the lamp can be: validity's `p4_narrowest_mm`), and without a P4 of its own it lies this near where P1 was in the image before, from the
#: pupil's center (validity's `speed_mm_per_ms` for a millisecond). It has at least this part of the brightness P1 last had, or
#: P4 has kept at most this many times as much of its own.
DIM_PIXELS, DIM_NARROWEST_MM, DIM_NEAR_MM, DIM_KEEPS, DIM_ALIKE = 3, 0.015, 0.12, 0.5, 2.0
#: A P4 tells which of two spots is P1 if it is this bright and this well fitted, as validity asks of a P4 it calls good: a chance bump
#: in the noise near where the wrong one's should be is neither. One that is only seen tells nothing, but leaves two in doubt.
P4_SEEN_NOISES, P4_TELLS_NOISES, P4_TELLS_MISFIT = 6.0, 8.0, 3.0
#: P4 is looked for this far inside the pupil's edge, and this far from P1 and from every other spot that may be P1.
P4_INSIDE_MM, P4_CLEAR_OF_P1_MM = 0.09, 0.20
#: And this far below the upper lid's edge, which the lens blurs.
P4_BELOW_LID_MM = 0.10
#: P1 must move at least this much (SD) against the pupil, in every direction, to learn P4's place from.
LEARN_SPREAD_MM = 0.05


def _patches(where: np.ndarray) -> Iterator[list[tuple[int, int]]]:
    """The patches of touching pixels, corners too, in reading order, each as (row, column)s."""
    left = {(int(y), int(x)) for y, x in np.argwhere(where)}
    for first in sorted(left):
        if first not in left:
            continue
        left.remove(first)
        patch, at = [first], 0
        while at < len(patch):
            y, x = patch[at]
            at += 1
            for beside in ((y + i, x + k) for i in (-1, 0, 1) for k in (-1, 0, 1)):
                if beside in left:
                    left.remove(beside)
                    patch.append(beside)
        yield patch


def round_half_up(value: float) -> int:
    """C++ and Python round halves differently on their own."""
    return math.floor(value + 0.5)


# ------------------------------------------------------------------------------------- shapes


@dataclass(frozen=True)
class _Levels:
    """How dark the pupil is and how bright what lies around it, which may be iris, skin or both; one
    pixel's noise in the pupil; the level that ends the pupil, low enough for an iris darker than the
    skin; and one too bright for either."""

    inside: float
    around: float
    noise: float

    @property
    def contrast(self) -> float:
        return self.around - self.inside

    @property
    def end(self) -> float:
        return self.inside + ENDS_AT * self.contrast

    @property
    def bright(self) -> float:
        return self.around + self.contrast


@dataclass(frozen=True)
class _Ellipse:
    x: float
    y: float
    long: float  # half widths
    short: float
    angle: float

    def along(self, x, y, dx, dy):
        """How far from `(x, y)` along `(dx, dy)` the ellipse is; NaN from outside it."""
        c, s = math.cos(self.angle), math.sin(self.angle)
        px, py = (c * (x - self.x) + s * (y - self.y)) / self.long, (c * (y - self.y) - s * (x - self.x)) / self.short
        qx, qy = (c * dx + s * dy) / self.long, (c * dy - s * dx) / self.short
        pq, qq, rest = px * qx + py * qy, qx**2 + qy**2, px**2 + py**2 - 1
        return np.where(rest < 0, (np.sqrt(np.maximum(pq**2 - qq * rest, 0)) - pq) / qq, np.nan)

    def column(self, x: float) -> tuple[float, float]:
        """The middle and the half height of the ellipse in the picture's column `x`; half height 0 beside it."""
        c, s = math.cos(self.angle), math.sin(self.angle)
        a, b = (self.long * s) ** 2 + (self.short * c) ** 2, (self.long * c) ** 2 + (self.short * s) ** 2
        # `a` and `b` are the squared half heights of its box; `lean` is how x and y go together on it.
        lean = (self.long**2 - self.short**2) * s * c / b
        away = (x - self.x) ** 2 / b
        if away >= 1:
            return self.y, 0.0
        return self.y + lean * (x - self.x), math.sqrt((a - lean**2 * b) * (1 - away))

    def shrunk(self, by: float) -> _Ellipse | None:
        if self.short <= by:
            return None
        return _Ellipse(self.x, self.y, self.long - by, self.short - by, self.angle)

    def holds(self, x, y):
        c, s = math.cos(self.angle), math.sin(self.angle)
        px, py = (c * (x - self.x) + s * (y - self.y)) / self.long, (c * (y - self.y) - s * (x - self.x)) / self.short
        return px**2 + py**2 < 1


def _fit_ellipse(x: np.ndarray, y: np.ndarray) -> _Ellipse | None:
    """The ellipse through edge points by direct least squares: Fitzgibbon, Pilu and Fisher 1999, in
    Halir and Flusser's 1998 form."""
    if len(x) < 6:
        return None
    mx, my = x.mean(), y.mean()
    scale = math.sqrt((((x - mx) ** 2).sum() + ((y - my) ** 2).sum()) / (2 * len(x)))
    if not scale > 0:
        return None
    u, v = (x - mx) / scale, (y - my) / scale
    d1, d2 = np.stack([u * u, u * v, v * v], 1), np.stack([u, v, np.ones_like(u)], 1)
    s1, s2, s3 = d1.T @ d1, d1.T @ d2, d2.T @ d2
    if abs(np.linalg.det(s3)) < 1e-9:
        return None
    t = -np.linalg.solve(s3, s2.T)
    m = s1 + s2 @ t
    values, vectors = np.linalg.eig(np.array([m[2] / 2, -m[1], m[0] / 2]))
    if np.iscomplexobj(values):
        vectors = vectors[:, np.abs(values.imag) < 1e-12].real
    good = 4 * vectors[0] * vectors[2] - vectors[1] ** 2 > 0
    if not good.any():
        return None
    a, b, c = vectors[:, good][:, 0]
    d, e, f = t @ (a, b, c)
    if a + c < 0:
        a, b, c, d, e, f = -a, -b, -c, -d, -e, -f
    den = 4 * a * c - b * b
    x0, y0 = (b * e - 2 * c * d) / den, (b * d - 2 * a * e) / den
    level = -(a * x0 * x0 + b * x0 * y0 + c * y0 * y0 + d * x0 + e * y0 + f)
    root = math.hypot(a - c, b)
    if not level > 0 or not a + c - root > 0:
        return None
    long, short = math.sqrt(2 * level / (a + c - root)), math.sqrt(2 * level / (a + c + root))
    angle = 0.5 * math.atan2(-b, c - a)
    return _Ellipse(x0 * scale + mx, y0 * scale + my, long * scale, short * scale, angle)


def _bell(center: float, sigma: float, first: int, count: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """A bell of height 1 averaged over each of `count` pixels of one axis, and how it changes as its
    center and its width grow."""
    edge = (np.arange(first, first + count + 1) - 0.5 - center) / sigma
    bell = np.exp(-(edge**2) / 2)
    area = np.array([math.sqrt(math.pi / 2) * math.erf(e / math.sqrt(2)) for e in edge.tolist()])
    return sigma * np.diff(area), -np.diff(bell), np.diff(area) - np.diff(edge * bell)


def _square(center: float, half_side: float, sigma: float, first: int, count: int):
    """A square's side of length `2 half_side` blurred by a bell of SD `sigma`, averaged over each of `count` pixels of one
    axis, per unit of its side; and how it changes as its center, its blur and its half side grow. Exact: the blurred edge
    is the bell's cumulative, and its average over a pixel the difference of that cumulative's integral at the pixel's
    two edges."""
    edge = np.arange(first, first + count + 1) - 0.5 - center

    def parts(t: np.ndarray):
        z = t / sigma
        below = np.array([0.5 + 0.5 * math.erf(v / math.sqrt(2)) for v in z.tolist()])
        bell = np.exp(-z * z / 2) / math.sqrt(2 * math.pi)
        return sigma * (z * below + bell), below, bell

    up, up_below, up_bell = parts(edge + half_side)
    down, down_below, down_bell = parts(edge - half_side)
    side = 2 * half_side
    value = (np.diff(up) - np.diff(down)) / side
    move = -(np.diff(up_below) - np.diff(down_below)) / side
    widen = (np.diff(up_bell) - np.diff(down_bell)) / side
    grow = (np.diff(up_below) + np.diff(down_below)) / side - value / half_side
    return value, move, widen, grow


@dataclass(frozen=True)
class _Spot:
    x: float
    y: float
    height: float
    sigma: float  # of the round bell with the same spread, streak and all
    misfit: float
    smear: tuple[float, float] = (0.0, 0.0)  # the streak, from end to end, px
    stretch: float = 0.0  # of a spot fitted at rest: how far from round, px


def _tells(height: float, misfit: float, sigma: float, look: _Look, noise: float) -> bool:
    return height >= P4_TELLS_NOISES * noise and misfit <= P4_TELLS_MISFIT and sigma >= look.px(DIM_NARROWEST_MM)  # False with a NaN


def _p4_tells(p4: _Spot | None, look: _Look, noise: float) -> bool:
    return p4 is not None and _tells(p4.height, p4.misfit, p4.sigma, look, noise)


def _choose(spots, place: tuple[float, float] | None, look: _Look, noise: float):
    """Which of several spots is P1. The one with a good P4 where P4 should be (`_p4_tells`). If none has, the one that is clearly where P1 was in the
    image before (`place`), believed. **Else none is: there is no signal, and no guess between them** (the PI, 2026-12-23), for as long as both are there.
    Two that share a P4 are never told apart by the place: the one seen first may be the wrong one, as when a lid opens on it first.
    Each is a spot, its P4, and whether it is unsure: a patch that is no one spot, such as P1 and another grown into one. It counts, or it would
    leave a third as the only one; and if it is the one chosen, `find` gives no P1, since nothing says where in its patch P1 is."""
    with_p4 = [one for one in spots if one[1] is not None and one[1].height >= P4_SEEN_NOISES * noise]
    if len(with_p4) == 1 and _p4_tells(with_p4[0][1], look, noise):
        return with_p4[0]
    if len(spots) < 2:
        return spots[0] if spots else None
    if len(with_p4) > 1 or place is None:
        return None
    off = [math.dist((p1.x, p1.y), place) for p1, _, _ in spots]
    nearest, next_ = sorted(off)[:2]
    return spots[off.index(nearest)] if nearest <= look.px(FOLLOW_MM) and nearest <= FOLLOW_NEARER * next_ else None


def _dim_is_p1(p1: _Spot, p4: _Spot | None, place: tuple[float, float] | None, was: float, p4_was: float,
               look: _Look, levels: _Levels) -> bool:
    """Whether a spot without P1's full pixels is P1 all the same. If P1 was ever believed, the spot is at least half as bright as it was then:
    a lash or a lid that hides P1 leaves dimmer ones near its place. Only a lamp turned down dims more at once, and it dims P4 by as much, or
    nearly (`DIM_ALIKE`), where a P4 whose P1 is hidden is as bright as it was. And it must not be P4 with P1 hidden: so it has a P4
    of its own where one should be, dimmer than itself; or it is where P1 was in the image before."""
    tells = _p4_tells(p4, look, levels.noise)
    if p1.height < DIM_KEEPS * was and not (tells and p4.height * was <= DIM_ALIKE * p1.height * p4_was):  # neither holds beside a NaN
        return False
    if tells and p4.height < p1.height:
        return True
    return place is not None and math.dist((p1.x, p1.y), place) <= look.px(DIM_NEAR_MM)


# ------------------------------------------------------------------------------------- the picture


class _Look:
    """One picture and what is asked of it."""

    def __init__(self, image: np.ndarray, um_per_px: float, settings: Settings):
        if not 1 <= um_per_px <= 1000:
            raise ValueError(f"{um_per_px} um per pixel")
        self.image, self.s, self.um = image, settings, um_per_px
        self.high, self.wide = image.shape
        self.streaks = 0  # spots fitted as one in this picture

    def px(self, mm: float) -> float:
        return mm * 1000 / self.um

    def whole(self, mm: float, least: int) -> int:
        return max(least, round_half_up(self.px(mm)))

    def half(self, patch_mm: float) -> int:
        """A square patch's reach to each side of its middle pixel."""
        return max(2, round_half_up((self.px(patch_mm) - 1) / 2))

    # 1. The dark place

    def dark_places(self, last: tuple[float, float] | None) -> Iterator[tuple[tuple[tuple[float, float], _Levels], bool]]:
        """Where the pupil may be, roughly, and the levels around each: the places whose box is darkest against the ring
        around it, at the best of a few sizes. First the best within `PUPIL_NEAR_MM` of `last`, whose box keeps nothing
        out: after a jump the pupil may lie half in it. Then the best `DARK_PLACES` of the whole picture, each clear of the
        boxes of those before it. With each, whether it is the near one. Each is worked out when it is
        asked for: the first is nearly always the pupil."""
        n = self.s.shrink
        high, wide = self.high // n, self.wide // n
        if high < 8 or wide < 8:
            return
        blocks = self.image[: high * n, : wide * n].reshape(high, n, wide, n).astype(np.int64)
        sums = blocks.sum((1, 3))
        small = (sums + n * n // 2) // (n * n)
        capped = np.minimum(small, _ranked(small.ravel(), 2))  # a reflection must not hide the dark around it
        corner = np.zeros((high + 1, wide + 1), dtype=np.int64)
        corner[1:, 1:] = capped.cumsum(0).cumsum(1)

        ys, xs = np.arange(PLACES_EVERY // 2, high, PLACES_EVERY), np.arange(PLACES_EVERY // 2, wide, PLACES_EVERY)

        def box(half: int) -> tuple[np.ndarray, np.ndarray]:
            y0, y1 = np.maximum(ys - half, 0)[:, None], np.minimum(ys + half + 1, high)[:, None]
            x0, x1 = np.maximum(xs - half, 0)[None], np.minimum(xs + half + 1, wide)[None]
            return corner[y1, x1] - corner[y0, x1] - corner[y1, x0] + corner[y0, x0], (y1 - y0) * (x1 - x0)

        scores, boxes = [], []
        smallest, largest = self.s.pupil_mm
        for k in range(SIZES):
            size = self.px(smallest * (largest / smallest) ** ((k + 0.5) / SIZES)) / n
            inner = max(1, round_half_up(INNER * size))
            outer = max(inner + 1, round_half_up(OUTER * size))
            (dark, dark_n), (all_, all_n) = box(inner), box(outer)
            ring_n = np.maximum(all_n - dark_n, 1)
            scores.append((all_ - dark) / ring_n - dark / dark_n)
            boxes.append((inner, outer))

        def best(allowed: np.ndarray) -> tuple[int, int, int, int] | None:
            """The best place allowed: by score, then by size, then in reading order."""
            found, most = None, 0.0
            for (inner, outer), score in zip(boxes, scores, strict=True):
                at = int(np.where(allowed, score, -np.inf).argmax())
                if score.flat[at] > most and allowed.flat[at]:
                    found, most = (at // len(xs), at % len(xs), inner, outer), float(score.flat[at])
            return found

        def clear_of(row: int, column: int, outer: int) -> np.ndarray:
            return (np.abs(ys - ys[row])[:, None] > outer) | (np.abs(xs - xs[column])[None] > outer)

        allowed, nearby = np.ones((len(ys), len(xs)), dtype=bool), None
        if last is not None:
            dx, dy = (xs + 0.5) * n - 0.5 - last[0], (ys + 0.5) * n - 0.5 - last[1]
            near = self.px(PUPIL_NEAR_MM)
            nearby = best(dy[:, None] ** 2 + dx[None] ** 2 <= near**2)
            if nearby is not None:
                for place in self._place(small, blocks, sums, ys[nearby[0]], xs[nearby[1]], *nearby[2:]):
                    yield place, True
        for _ in range(DARK_PLACES):
            picked = best(allowed)
            if picked is None:
                break
            if picked != nearby:  # that one has been looked at
                for place in self._place(small, blocks, sums, ys[picked[0]], xs[picked[1]], *picked[2:]):
                    yield place, False
            allowed &= clear_of(picked[0], picked[1], picked[3])

    def _place(self, small, blocks, sums, y: int, x: int, inner: int, outer: int) -> list:
        """The levels around one place, and where the dark is in its box: in a list, empty if it is not dark enough."""
        n = self.s.shrink
        high, wide = small.shape
        in_rows, in_columns = _around(y, inner, high), _around(x, inner, wide)
        rows, columns = _around(y, outer, high), _around(x, outer, wide)
        ring = np.ones((high, wide), dtype=bool)
        ring[in_rows, in_columns] = False
        inside = _ranked(small[in_rows, in_columns].ravel(), 8)
        around = _ranked(small[rows, columns][ring[rows, columns]], 2)
        end = inside + ENDS_AT * (around - inside)

        dark = small[in_rows, in_columns] <= end
        squares = (blocks[in_rows][:, :, in_columns] ** 2).sum((1, 3))[dark]
        spread = squares * (n * n) - sums[in_rows, in_columns][dark] ** 2  # n^2 (n^2 - 1) times the variance
        variance = _ranked(spread, 2) / (n * n * (n * n - 1)) / _median_of_variance(n * n - 1)
        levels = _Levels(float(inside), float(around), max(math.sqrt(variance), SMALLEST_NOISE))
        if not levels.contrast >= CONTRAST_NOISES * levels.noise:
            return []
        down, right = np.nonzero(small[rows, columns] <= end)
        count = len(down)
        return [(
            ((float((right + columns.start).sum()) / count + 0.5) * n - 0.5,
             (float((down + rows.start).sum()) / count + 0.5) * n - 0.5),
            levels,
        )]

    # 2. The pupil's edge

    def pupil(self, rough: tuple[float, float], levels: _Levels) -> tuple[_Ellipse | None, int]:
        """The ellipse through the pupil's edge, and how many rays end on it. Lids cut the edge off above
        and below, so it is first fitted with several arcs there left out, and the one that most rays
        agree with is kept."""
        away, dx, dy = self._edges(rough, levels, (0.0,))
        best, most = None, 0.0
        for above in LID_HIDES_DEG:
            for below in LID_HIDES_DEG:
                use = np.isfinite(away) & (-dy < _cos(above)) & (dy < _cos(below))
                fitted = self._through(rough, away, dx, dy, use)
                if fitted is None:
                    continue
                _, agree = self._on(fitted, rough, away, dx, dy)
                if agree > most:
                    best, most = fitted, agree
        if best is None:
            return None, 0
        # Again from the ellipse's own center, so the rays are spread evenly along the edge.
        center = (best.x, best.y)
        beside = self.px(BESIDE_RAY_MM)
        away, dx, dy = self._edges(center, levels, (-beside, 0.0, beside))
        for _ in range(REFITS):
            on, _ = self._on(best, center, away, dx, dy)
            # A ray beside one that misses is left out too: a lid leaves the pupil's edge gradually.
            best = self._through(center, away, dx, dy, on & np.roll(on, 1) & np.roll(on, -1))
            if best is None:
                return None, 0
        on, _ = self._on(best, center, away, dx, dy)
        used = int(on.sum())
        return (best, used) if used >= self.s.edge_part * self.s.pupil_rays else (None, 0)

    def _edges(self, start, levels: _Levels, lines: tuple[float, ...]) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """Along each ray from `start`: how far, in px, the dark ends, or NaN. Each ray is the mean of
        parallel `lines`, this many px beside it. One that ends on a reflection, or far from where the
        rays around it end, is dropped."""
        rays = self.s.pupil_rays
        angle = np.arange(rays) * (2 * math.pi / rays)
        dx, dy = np.cos(angle), np.sin(angle)
        count = math.ceil(self.px(0.55 * self.s.pupil_mm[1])) + 1
        along = np.arange(count)
        total, steps = np.zeros((rays, count)), np.full(rays, count)
        for line in lines:
            x = start[0] + dx[:, None] * along - dy[:, None] * line
            y = start[1] + dy[:, None] * along + dx[:, None] * line
            inside = (x >= 0) & (x <= self.wide - 1) & (y >= 0) & (y <= self.high - 1)
            steps = np.minimum(steps, np.where(inside.all(1), count, inside.argmin(1)))
            x, y = np.where(inside, x, 0.0), np.where(inside, y, 0.0)
            x0, y0 = np.minimum(x.astype(int), self.wide - 2), np.minimum(y.astype(int), self.high - 2)
            fx, fy, im = x - x0, y - y0, self.image
            total += (im[y0, x0] * (1 - fx) + im[y0, x0 + 1] * fx) * (1 - fy) + (
                im[y0 + 1, x0] * (1 - fx) + im[y0 + 1, x0 + 1] * fx) * fy
        away = np.array([self._edge(total[k, : steps[k]] / len(lines), levels) for k in range(rays)])
        usual = np.array([_ranked_of_finite(away.take(range(k - 2, k + 3), mode="wrap")) for k in range(rays)])
        with np.errstate(invalid="ignore"):
            away[~(np.abs(away - usual) <= self.px(ODD_RAY_MM))] = math.nan
        return away, dx, dy

    def _edge(self, v: np.ndarray, levels: _Levels) -> float:
        """Where along `v` the dark ends: the first place that is dark for a stretch before and lighter
        for two stretches after, so P4 does not end it; then where it passes the level between the
        stretch before and the first one after, between samples."""
        near = self.whole(BESIDE_MM[0], 2)
        far = max(near + 1, round_half_up(self.px(BESIDE_MM[1])))
        n = len(v)
        later, last = (self.whole(mm, far + 1) for mm in BEYOND_MM)
        if n < far + last + 1:
            return math.nan
        smooth = v.copy()
        smooth[1:-1] = (v[:-2] + 2 * v[1:-1] + v[2:]) / 4
        total = np.r_[0.0, v.cumsum()]
        bright = np.r_[0, (v >= levels.bright).cumsum()]
        j = np.arange(far, n - last)
        before = (total[j - near + 1] - total[j - far]) / (far - near + 1)
        after = (total[j + far] - total[j + near - 1]) / (far - near + 1)
        ok = (
            (smooth[j - 1] <= levels.end) & (smooth[j] > levels.end)
            & (before < levels.end) & (after > levels.end)
            & (total[j + last] - total[j + later] > (last - later) * levels.end)
            & (after - before >= EDGE_STEP * levels.contrast) & (bright[j + last] == bright[j - far])
        )
        if not ok.any():
            return math.nan
        k = int(ok.argmax())
        return _crossing(smooth, int(j[k]), before[k] + EDGE_AT * (after[k] - before[k]), 3)

    def _through(self, start, away, dx, dy, use) -> _Ellipse | None:
        fitted = _fit_ellipse(start[0] + away[use] * dx[use], start[1] + away[use] * dy[use])
        if fitted is None or fitted.short < FLATTEST * fitted.long:
            return None
        smallest, largest = (self.px(mm) / 2 for mm in self.s.pupil_mm)
        return fitted if smallest <= fitted.long <= largest else None

    def _on(self, ellipse: _Ellipse, start, away, dx, dy) -> tuple[np.ndarray, float]:
        """Which rays end on the ellipse, and how well they agree with it in all: 1 for a ray that ends
        on it, down to 0 for one that misses by the most allowed."""
        miss = (away - ellipse.along(start[0], start[1], dx, dy)) / self.px(self.s.edge_miss_mm)
        on = np.abs(miss) <= 1
        return on, float((1 - miss[on] ** 2).sum())

    # 3. Lids

    def lids(self, pupil: _Ellipse, x: float, levels: _Levels) -> tuple[float, float]:
        """Where the upper and the lower lid cross the picture's column `x`, mm from the pupil's center,
        up positive; NaN where not seen."""
        strip, tall = self.px(LID_STRIP_MM), self.px(LID_FAR_MM)
        left, right = max(round_half_up(x - strip), 0), min(round_half_up(x + strip), self.wide - 1)
        top, bottom = max(round_half_up(pupil.y - tall), 0), min(round_half_up(pupil.y + tall), self.high - 1)
        if right - left < 4 or bottom - top < 4:
            return NAN2
        # The middle of every second pixel of the strip in each row, so a hair or a spot counts for little.
        strips = np.sort(self.image[top : bottom + 1, left : right + 1 : 2], axis=1)
        v = strips[:, (strips.shape[1] - 1) // 2].astype(float)
        middle, half = pupil.column(x)
        start = min(max(round_half_up(middle) - top, 0), len(v) - 1)
        if half > 0:  # Start from what shows of the pupil: a lid may hide its center.
            low, high = max(math.ceil(middle - half) - top, 0), min(math.floor(middle + half) - top, len(v) - 1)
            first, count = 0, 0
            since = low
            for k in range(low, high + 1):
                if v[k] > levels.end:
                    since = k + 1
                elif k + 1 - since > count:
                    first, count = since, k + 1 - since
            if count == 0:
                return NAN2
            start = first + count // 2
        beside = self._beside(pupil, x, top + start, levels) if half > 0 else levels.around

        def mm(steps: float, way: int) -> float:
            return (pupil.y - (top + start + way * steps)) * self.um / 1000

        above = top + start - (middle - half) if half > 0 else 0.0  # from the start to the pupil's edge
        below = middle + half - (top + start) if half > 0 else 0.0
        # Toward the pupil's side its edge runs ever steeper through the columns, and ends each less exactly.
        short_by = self.px(LID_ON_PUPIL_MM) * pupil.column(pupil.x)[1] / half if half > 0 else 0.0
        return (
            mm(self._lid(v[start::-1], above, short_by, beside, levels), UP),
            mm(self._lid(v[start:], below, short_by, beside, levels), DOWN),
        )

    def _lid(self, v: np.ndarray, edge: float, short_by: float, beside: float, levels: _Levels) -> float:
        """Where along `v` the lid is. Either the dark ends short of the pupil's edge, which is `edge`
        away, by more than `short_by`; or it is the sharpest step beyond that edge. `edge` 0 is a column beside the pupil."""
        begin = 0
        if edge > 0:
            ends = self._edge(v, levels)
            if ends < edge - short_by:
                return ends
            begin = min(math.ceil(edge) + 2, len(v))
            # What lies between the pupil and the lid is iris. Where that is nothing, the step is from
            # the iris seen beside the pupil.
            v = np.r_[np.full(begin, beside), v[begin:]]
        stretch = self.whole(LID_STRETCH_MM, 3)
        total = np.r_[0.0, v.cumsum()]
        d = np.arange(max(begin, 2), len(v) - 1)
        if len(d) == 0:
            return math.nan
        low, high = np.maximum(d - stretch, 0), np.minimum(d + stretch, len(v))
        before, after = (total[d] - total[low]) / (d - low), (total[high] - total[d]) / (high - d)
        step = np.abs(after - before)
        k = int(step.argmax())
        if step[k] < LID_STEP * levels.contrast:
            return math.nan
        up = 1 if after[k] > before[k] else -1
        ends = _crossing(up * v, int(d[k]), up * (before[k] + after[k]) / 2, stretch // 2)
        return ends if math.isfinite(ends) else d[k] - 0.5

    def _beside(self, pupil: _Ellipse, x: float, row: int, levels: _Levels) -> float:
        """The iris's level just left and right of the pupil, level with `(x, row)` inside it."""
        near, far, up = (round_half_up(self.px(mm)) for mm in IRIS_MM)
        left = round_half_up(x - float(pupil.along(x, row, -1.0, 0.0)))
        right = round_half_up(x + float(pupil.along(x, row, 1.0, 0.0)))
        rows = range(max(row - up, 0), min(row + up, self.high - 1) + 1)
        columns = [k for k in (*range(left - far, left - near + 1), *range(right + near, right + far + 1))
                   if 0 <= k < self.wide]
        return float(_ranked(self.image[rows.start : rows.stop, columns].ravel(), 2)) if columns else levels.around

    def on_a_lid(self, spot: _Spot, pupil: _Ellipse, levels: _Levels) -> bool:
        """Whether the spot sits on a lid's edge, or past it, where P1 cannot be. The lid is measured to
        each side of the spot, whose own light would hide it."""
        up = (pupil.y - spot.y) * self.um / 1000
        side = self.px(BESIDE_SPOT_MM)
        (a, c), (b, d) = self.lids(pupil, spot.x - side, levels), self.lids(pupil, spot.x + side, levels)
        upper = (a + b) / 2 if math.isfinite(a + b) else a if math.isfinite(a) else b
        lower = (c + d) / 2 if math.isfinite(c + d) else c if math.isfinite(c) else d
        return up > upper - LID_CLEAR_MM or up < lower + LID_CLEAR_MM  # False beside a NaN

    # 4. and 5. The reflections

    def full_spots(self, middle: tuple[float, float]) -> list[tuple[tuple[float, float], bool]]:
        """The middles of the small patches of full pixels within P1's reach, in reading order, and whether each is longer than
        round: P1 only as a streak. One more than `SPOTS` at most, which says that there are too many."""
        reach = self.px(self.s.p1_reach_mm)
        x0, x1 = max(math.ceil(middle[0] - reach), 0), min(math.floor(middle[0] + reach), self.wide - 1)
        y0, y1 = max(math.ceil(middle[1] - reach), 0), min(math.floor(middle[1] + reach), self.high - 1)
        if x0 > x1 or y0 > y1:
            return []
        spots = []
        smallest, largest = (self.px(mm) for mm in self.s.p1_full_mm)
        for patch in _patches(self.image[y0 : y1 + 1, x0 : x1 + 1] >= self.s.full_dn):
            rows, columns = [y for y, _ in patch], [x for _, x in patch]
            long, short = sorted((max(rows) - min(rows) + 1, max(columns) - min(columns) + 1), reverse=True)
            across = math.sqrt(4 * len(patch) / math.pi)
            at = (x0 + sum(columns) / len(patch), y0 + sum(rows) / len(patch))
            if not smallest <= across <= largest or long > 1.4 * short + 1 + self.px(SMEAR_P1_MM):
                continue
            if math.hypot(at[0] - middle[0], at[1] - middle[1]) > reach:
                continue
            spots.append((at, long > 1.4 * short + 1))
            if len(spots) > SPOTS:
                break
        return spots

    def dim_spots(self, middle: tuple[float, float], levels: _Levels) -> list[tuple[float, float]]:
        """The middles of the small round patches, brightest first found kept, that stand out from the eye's own light by more than
        its contrast, within P1's reach: where a P1 without full pixels may be."""
        reach = self.px(self.s.p1_reach_mm)
        x0, x1 = max(math.ceil(middle[0] - reach), 0), min(math.floor(middle[0] + reach), self.wide - 1)
        y0, y1 = max(math.ceil(middle[1] - reach), 0), min(math.floor(middle[1] + reach), self.high - 1)
        if x0 > x1 or y0 > y1:
            return []
        kept: list[tuple[int, tuple[float, float]]] = []
        for patch in _patches(self.image[y0 : y1 + 1, x0 : x1 + 1] >= levels.bright):
            rows, columns = [y for y, _ in patch], [x for _, x in patch]
            long, short = sorted((max(rows) - min(rows) + 1, max(columns) - min(columns) + 1), reverse=True)
            at = (x0 + sum(columns) / len(patch), y0 + sum(rows) / len(patch))
            if len(patch) < DIM_PIXELS or math.sqrt(4 * len(patch) / math.pi) > self.px(self.s.p1_full_mm[1]) or long > 1.4 * short + 1:
                continue
            if math.hypot(at[0] - middle[0], at[1] - middle[1]) > reach:
                continue
            top = max(int(self.image[y0 + y, x0 + x]) for y, x in patch)
            if len(kept) < SPOTS:
                kept.append((top, at))
                continue
            least = min(range(SPOTS), key=lambda k: kept[k][0])
            if top > kept[least][0]:
                kept[least] = (top, at)
        return [at for _, at in kept]

    def p4(self, p1: _Spot, pupil: _Ellipse | None, previous: Found | None, levels: _Levels, upper: float,
           full: list[tuple[float, float]]) -> _Spot | None:
        """The brightest spot near where P4 should be, fitted, and clear of the upper lid, which is `upper` mm above the pupil's
        center and may be brighter (XY-110), and of every spot in `full`, which may be P1 itself: the P4 of a second reflection can be
        looked for just there. Without a pupil, P4 should be as far from P1 as it last was."""
        if pupil is not None:
            u, v = ((at - to) * self.um / 1000 for at, to in ((p1.x, pupil.x), (p1.y, pupil.y)))
            a, b, c, d, e, f = self.s.p4_model
            x, y = pupil.x + self.px(a + b * u + c * v), pupil.y + self.px(d + e * u + f * v)
        elif previous is not None and math.isfinite(previous.p4[0]) and math.isfinite(previous.p1[0]):
            x, y = p1.x + previous.p4[0] - previous.p1[0], p1.y + previous.p4[1] - previous.p1[1]
        else:
            return None
        half, reach = self.half(self.s.p4_patch_mm), self.px(self.s.p4_search_mm)
        x0, x1 = max(math.ceil(x - reach), half), min(math.floor(x + reach), self.wide - 1 - half)
        y0, y1 = max(math.ceil(y - reach), half), min(math.floor(y + reach), self.high - 1 - half)
        if x0 > x1 or y0 > y1:
            return None
        rows, columns = np.mgrid[y0 : y1 + 1, x0 : x1 + 1]
        use = (columns - x) ** 2 + (rows - y) ** 2 <= reach**2
        clear = self.px(P4_CLEAR_OF_P1_MM)
        for other in ((p1.x, p1.y), *full):
            use &= (columns - other[0]) ** 2 + (rows - other[1]) ** 2 > clear**2
        if pupil is not None:
            inner = pupil.shrunk(self.px(P4_INSIDE_MM))
            if inner is None:
                return None
            use &= inner.holds(columns, rows)
            if math.isfinite(upper):
                use &= rows > pupil.y - self.px(upper - P4_BELOW_LID_MM)
        if not use.any():
            return None
        window = self.image[y0 - 1 : y1 + 2, x0 - 1 : x1 + 2].astype(np.int64)
        nine = sum(window[i : i + use.shape[0], k : k + use.shape[1]] for i in range(3) for k in range(3))
        at = int(np.where(use, nine, -1).argmax())
        found = self.fit((float(columns.flat[at]), float(rows.flat[at])), half, levels.noise, leave_full_out=False)
        length = math.hypot(*p1.smear)
        sure = length >= self.px(SMEAR_SURE_MM)
        if length > 0 and (sure or found is None or found.misfit > SMEAR_TRIED):
            # P1 is a streak in this image, so P4 is one too, along the same line, and needs a wider patch.
            again = self.fit_smeared(
                (float(columns.flat[at]), float(rows.flat[at])) if found is None else (found.x, found.y), self.half(self.s.p1_patch_mm),
                levels.noise, tuple(SMEAR_P4_OVER_P1 * v for v in p1.smear))
            if again is not None:
                aside = abs(again.smear[0] * p1.smear[1] - again.smear[1] * p1.smear[0])
                far = math.hypot(*again.smear)
                if aside <= SMEAR_ASIDE * length * far and SMEAR_P4_RATIO[0] * length <= far <= SMEAR_P4_RATIO[1] * length:
                    return again
            if sure:
                return None  # not moving with P1: part of a streak, or not this eye's P4
        # A fit begun beside a far brighter spot runs up its side.
        return None if found is None or any(math.dist((found.x, found.y), other) <= clear for other in full) else found

    def fit(self, start: tuple[float, float], half: int, noise: float, leave_full_out: bool) -> _Spot | None:
        """A round bell on a tilted background, least squares, every pixel alike, a fixed number of steps.
        Each step moves place and width together, then solves height and background exactly. If the
        answer is nearer another pixel, the patch moves there and the fit is done once more."""
        x, y, sigma = start[0], start[1], self.px(self.s.spot_sigma_mm)
        narrow, broad = 0.4 * sigma, 2.5 * sigma
        for _ in range(2):
            cx, cy = round_half_up(x), round_half_up(y)
            if not (half <= cx < self.wide - half and half <= cy < self.high - half):
                return None
            z = self.image[cy - half : cy + half + 1, cx - half : cx + half + 1].astype(float)
            use = z < self.s.full_dn if leave_full_out else np.ones_like(z, dtype=bool)
            if use.sum() < 12:
                return None
            down, right = np.mgrid[-half : half + 1, -half : half + 1].astype(float)
            flat = np.stack([np.ones_like(z), right, down], -1)
            for step in range(self.s.fit_steps + 1):
                a, a_move, a_widen = _bell(x, sigma, cx - half, 2 * half + 1)
                b, b_move, b_widen = _bell(y, sigma, cy - half, 2 * half + 1)
                shape = np.outer(b, a)
                linear = np.concatenate([shape[..., None], flat], -1)[use]
                answer = _solve(linear, z[use])
                if answer is None:
                    return None
                left = z[use] - linear @ answer
                if step == self.s.fit_steps:
                    break
                moves = answer[0] * np.stack(
                    [np.outer(b, a_move), np.outer(b_move, a), np.outer(b, a_widen) + np.outer(b_widen, a)], -1)[use]
                change = _solve(np.concatenate([moves, linear], 1), left)
                if change is None:
                    return None
                x += min(max(change[0], -1.0), 1.0)
                y += min(max(change[1], -1.0), 1.0)
                sigma = min(max(sigma + change[2], narrow), broad)
                if not (abs(x - cx) <= half and abs(y - cy) <= half):
                    return None
            if round_half_up(x) == cx and round_half_up(y) == cy:
                break
        height = answer[0] * shape.max()
        if not height > 0:
            return None
        spare = int(use.sum()) - 7
        misfit = math.sqrt(float(left @ left) / spare) / noise
        stretch = 0.0 if leave_full_out else self._stretch(answer[0], sigma, (a, a_move, a_widen), (b, b_move, b_widen), linear, left, use)
        return _Spot(x, y, float(height), float(sigma), misfit, stretch=stretch)

    @staticmethod
    def _stretch(height, sigma: float, across, down, linear: np.ndarray, left: np.ndarray, use: np.ndarray) -> float:
        """How far from round what a round bell was fitted to is: the spread along its long way less that along its short one, as a
        length (the root of the difference of the variances), px. One more linear step from where the fit settled, with two more ways for
        the bell to change: wider across and narrower down, and leaning. Two like spots d apart are d/2 by this."""
        (a, a_move, a_widen), (b, b_move, b_widen) = across, down
        more = height * np.stack([
            np.outer(b, a_move), np.outer(b_move, a), np.outer(b, a_widen) + np.outer(b_widen, a),
            np.outer(b, a_widen) - np.outer(b_widen, a), np.outer(b_move, a_move)], -1)[use]
        change = _solve(np.concatenate([more, linear], 1), left)
        return 0.0 if change is None else math.sqrt(math.hypot(4 * sigma * change[3], 2 * change[4]))

    def fit_p1(self, start: tuple[float, float], noise: float, before: tuple[float, float] | None) -> _Spot | None:
        """P1 near `start`: as a round bell, and as a blurred square from where the bell settled; the better fit of the two; or, where
        neither fits well, as a streak, if P1 moved at least half as far as it is long since the picture before, where it was at `before`. Two
        reflections side by side at rest are as long, and as well fitted by a streak that is right for neither.
        Its height is always the bell's, where there is one: the lamp's warning compares it from image to image, and the
        square's is about 5% lower on the same round P1."""
        half = self.half(self.s.p1_patch_mm)
        bell = self.fit(start, half, noise, leave_full_out=True)
        square = self.fit_square(start if bell is None else (bell.x, bell.y), half, noise)
        best = bell
        if square is not None and not (bell is not None and bell.misfit <= square.misfit):
            best = square if bell is None else replace(square, height=bell.height)
        if (best is None or best.misfit > SMEAR_TRIED) and before is not None and math.dist(start, before) <= self.px(SMEAR_FROM_MM):
            self.streaks += 1
            if self.streaks > STREAKS:
                return None
            streak = self.fit_smeared(start, half, noise, None)
            moved = 0.0 if streak is None else math.dist((streak.x, streak.y), before)
            if streak is not None and moved >= math.hypot(*streak.smear) / 2 and (best is None or streak.misfit < best.misfit):
                best = streak if bell is None else replace(streak, height=bell.height)
        return best

    def fit_smeared(self, start: tuple[float, float], half: int, noise: float, along: tuple[float, float] | None) -> _Spot | None:
        """P1 or P4 as a streak: what it is at rest, spread evenly along a straight line. P1 (`along` None) is at rest the
        blurred square of `fit_square`, its full pixels left out, and the line starts from how those lie; P4 is at rest a round bell,
        and its line starts from `along`, P1's. Damped steps as in `fit_square`, on one patch."""
        is_p1 = along is None
        cx, cy = round_half_up(start[0]), round_half_up(start[1])
        if not (half <= cx < self.wide - half and half <= cy < self.high - half):
            return None
        z = self.image[cy - half : cy + half + 1, cx - half : cx + half + 1].astype(float)
        use = z < self.s.full_dn if is_p1 else np.ones_like(z, dtype=bool)
        full = np.argwhere(~use)
        if use.sum() < 16 or (is_p1 and len(full) < 3):
            return None
        spot = self.px(self.s.spot_sigma_mm)
        broad, least, most = 2.5 * spot, SQUARE_SMALLEST * spot, self.px(self.s.p1_full_mm[1]) / 2
        longest = self.px(SMEAR_P1_MM if is_p1 else SMEAR_P4_MM)
        if is_p1:
            y, x = cy - half + float(full[:, 0].mean()), cx - half + float(full[:, 1].mean())
            yy, xx = float(full[:, 0].var()), float(full[:, 1].var())
            xy = float((full[:, 0] * full[:, 1]).mean() - full[:, 0].mean() * full[:, 1].mean())
            size, turn = math.hypot((xx - yy) / 2, xy), 0.5 * math.atan2(2 * xy, xx - yy)
            wide, narrow = (math.sqrt(12 * max((xx + yy) / 2 + way * size, 0.0)) for way in (1, -1))
            far = max(wide - narrow, 1.0)
            vx, vy = far * math.cos(turn), far * math.sin(turn)
            sharpest, sigma, half_side = SQUARE_SHARPEST * spot, SQUARE_START * spot, min(max(narrow / 2, least), most)
        else:
            x, y, (vx, vy) = start[0], start[1], along
            sharpest, sigma, half_side = 0.4 * spot, spot, math.nan
        down, right = np.mgrid[-half : half + 1, -half : half + 1].astype(float)
        flat = np.stack([np.ones_like(z), right, down], -1)

        def side(center: float, half_side: float, sigma: float, first: int):
            if is_p1:
                return _square(center, half_side, sigma, first, 2 * half + 1)
            return _bell(center, sigma, first, 2 * half + 1)

        def at(x: float, y: float, sigma: float, half_side: float, vx: float, vy: float):
            """What this streak leaves, and its shape's slopes along x, y, blur, half side and the line's two parts."""
            shape, slopes = np.zeros_like(z), [np.zeros_like(z) for _ in range(6)]
            for t, part in zip(SMEAR_AT, SMEAR_PART, strict=True):
                a, b = side(x + t * vx, half_side, sigma, cx - half), side(y + t * vy, half_side, sigma, cy - half)
                over, under = np.outer(b[0], a[1]), np.outer(b[1], a[0])
                shape += part * np.outer(b[0], a[0])
                slopes[0] += part * over
                slopes[1] += part * under
                slopes[2] += part * (np.outer(b[0], a[2]) + np.outer(b[2], a[0]))
                if is_p1:
                    slopes[3] += part * (np.outer(b[0], a[3]) + np.outer(b[3], a[0]))
                slopes[4] += part * t * over
                slopes[5] += part * t * under
            linear = np.concatenate([shape[..., None], flat], -1)[use]
            answer = _solve(linear, z[use])
            if answer is None:
                return None
            left = z[use] - linear @ answer
            moves = np.stack([s for k, s in enumerate(slopes) if is_p1 or k != 3], -1)[use]
            return float(left @ left), answer, left, moves, linear, float(shape.max())

        now = at(x, y, sigma, half_side, vx, vy)
        if now is None:
            return None
        damp = SQUARE_DAMP
        for _ in range(SMEAR_STEPS):
            cost, answer, left, moves, linear, _ = now
            change = _solve_damped(np.concatenate([answer[0] * moves, linear], 1), left, damp)
            if change is None:
                return None
            step = [min(max(float(c), -1.0), 1.0) for c in change[: moves.shape[1]]]
            if not is_p1:
                step.insert(3, 0.0)
            nx, ny, nvx, nvy = x + step[0], y + step[1], vx + step[4], vy + step[5]
            ns, nh = min(max(sigma + step[2], sharpest), broad), min(max(half_side + step[3], least), most) if is_p1 else math.nan
            far = math.hypot(nvx, nvy)
            if far > longest:
                nvx, nvy = nvx * longest / far, nvy * longest / far
            then = at(nx, ny, ns, nh, nvx, nvy) if abs(nx - cx) <= half and abs(ny - cy) <= half else None
            settled = (then is not None and max(abs(nx - x), abs(ny - y)) < SQUARE_SETTLED_PX
                       and then[0] > (1 - SQUARE_SETTLED_PART) * cost)
            if then is not None and then[0] < cost:
                x, y, sigma, half_side, vx, vy, now, damp = nx, ny, ns, nh, nvx, nvy, then, damp * SQUARE_EASIER
            else:
                damp *= SQUARE_HARDER
            if settled:
                break
        far = math.hypot(vx, vy)
        height = float(now[1][0]) * now[5]
        if not height > 0 or not self.px(SMEAR_LEAST_MM) <= far < 0.999 * longest:  # at the longest, it may be longer
            return None
        spread = math.sqrt(sigma**2 + ((2 * half_side) ** 2 / 12 if is_p1 else 0.0) + far**2 / 24)
        spare = int(use.sum()) - (10 if is_p1 else 9)
        return _Spot(x, y, height, spread, math.sqrt(now[0] / spare) / noise, (vx, vy))

    def fit_square(self, start: tuple[float, float], half: int, noise: float) -> _Spot | None:
        """P1 as the lamp's die makes it when it is sharp and full: a square, blurred by a bell, on a tilted background,
        full pixels left out (XY-037). Least squares by Levenberg and Marquardt's damped steps, never more than a fixed number, on
        one patch; it starts at the middle of the patch's full pixels, a square as large as they are. Its `sigma` is the
        bell's that has the same spread, so the limits on P1's width hold for both."""
        cx, cy = round_half_up(start[0]), round_half_up(start[1])
        if not (half <= cx < self.wide - half and half <= cy < self.high - half):
            return None
        z = self.image[cy - half : cy + half + 1, cx - half : cx + half + 1].astype(float)
        use = z < self.s.full_dn
        full = np.argwhere(~use)
        if use.sum() < 12 or len(full) == 0:
            return None
        sigma = self.px(self.s.spot_sigma_mm)
        narrow, broad = SQUARE_SHARPEST * sigma, 2.5 * sigma
        least, most = SQUARE_SMALLEST * sigma, self.px(self.s.p1_full_mm[1]) / 2
        y, x = cy - half + float(full[:, 0].mean()), cx - half + float(full[:, 1].mean())
        sigma, half_side = SQUARE_START * sigma, min(max(0.5 * math.sqrt(len(full)) - 0.5, least), most)
        down, right = np.mgrid[-half : half + 1, -half : half + 1].astype(float)
        flat = np.stack([np.ones_like(z), right, down], -1)

        def at(x: float, y: float, sigma: float, half_side: float):
            a, b = _square(x, half_side, sigma, cx - half, 2 * half + 1), _square(y, half_side, sigma, cy - half, 2 * half + 1)
            linear = np.concatenate([np.outer(b[0], a[0])[..., None], flat], -1)[use]
            answer = _solve(linear, z[use])
            if answer is None:
                return None
            left = z[use] - linear @ answer
            return float(left @ left), answer, left, a, b, linear

        now = at(x, y, sigma, half_side)
        if now is None:
            return None
        damp = SQUARE_DAMP
        for _ in range(SQUARE_STEPS):
            cost, answer, left, a, b, linear = now
            moves = answer[0] * np.stack([
                np.outer(b[0], a[1]), np.outer(b[1], a[0]),
                np.outer(b[0], a[2]) + np.outer(b[2], a[0]), np.outer(b[0], a[3]) + np.outer(b[3], a[0]),
            ], -1)[use]
            change = _solve_damped(np.concatenate([moves, linear], 1), left, damp)
            if change is None:
                return None
            nx, ny = x + min(max(change[0], -1.0), 1.0), y + min(max(change[1], -1.0), 1.0)
            ns, nh = min(max(sigma + change[2], narrow), broad), min(max(half_side + change[3], least), most)
            then = at(nx, ny, ns, nh) if abs(nx - cx) <= half and abs(ny - cy) <= half else None
            settled = (then is not None and max(abs(nx - x), abs(ny - y)) < SQUARE_SETTLED_PX
                       and then[0] > (1 - SQUARE_SETTLED_PART) * cost)
            if then is not None and then[0] < cost:
                x, y, sigma, half_side, now, damp = nx, ny, ns, nh, then, damp * SQUARE_EASIER
            else:
                damp *= SQUARE_HARDER
            if settled:
                break
        cost, answer, _, a, b, _ = now
        height = answer[0] * float(np.outer(b[0], a[0]).max())
        if not height > 0:
            return None
        spread = math.sqrt(sigma**2 + (2 * half_side) ** 2 / 12)
        return _Spot(x, y, height, spread, math.sqrt(cost / (int(use.sum()) - 8)) / noise)


def _cos(degrees: float) -> float:
    """The part of a ray that points straight up beyond which it is left out; 0 degrees leaves out none."""
    return math.cos(math.radians(degrees)) if degrees else 2.0


def _around(middle: int, half: int, size: int) -> slice:
    return slice(max(middle - half, 0), min(middle + half + 1, size))


def _ranked(values: np.ndarray, part: int) -> int:
    """The whole number one `part`th of the way up from the smallest: 2 gives the middle one."""
    at = (len(values) - 1) // part
    return int(np.partition(values, at)[at])


def _median_of_variance(freedom: int) -> float:
    """The middle of many measured variances over the true one (Wilson and Hilferty's approximation)."""
    return (1 - 2 / (9 * freedom)) ** 3


def _ranked_of_finite(values: np.ndarray) -> float:
    """The middle of those that are numbers; of an even count, the lower of the two."""
    numbers = sorted(v for v in values.tolist() if math.isfinite(v))
    return numbers[(len(numbers) - 1) // 2] if numbers else math.nan


def _crossing(v: np.ndarray, at: int, level: float, reach: int) -> float:
    """Where `v` first rises through `level`, nearest to `at`, between samples; NaN if not within `reach`."""
    for away in range(reach + 1):
        for k in (at - away, at + away):
            if 1 <= k < len(v) and v[k - 1] <= level < v[k]:
                return float(k - 1 + (level - v[k - 1]) / (v[k] - v[k - 1]))
    return math.nan


def _solve(columns: np.ndarray, values: np.ndarray) -> np.ndarray | None:
    """Least squares; nothing if the columns do not settle it."""
    try:
        np.linalg.cholesky(columns.T @ columns)
    except np.linalg.LinAlgError:
        return None
    return np.linalg.solve(columns.T @ columns, columns.T @ values)


def _solve_damped(columns: np.ndarray, values: np.ndarray, damp: float) -> np.ndarray | None:
    """Least squares with each of its own squares grown by `damp` of itself (Marquardt 1963); nothing if unsettled."""
    m = columns.T @ columns
    m = m + damp * np.diag(np.diag(m))
    try:
        np.linalg.cholesky(m)
    except np.linalg.LinAlgError:
        return None
    return np.linalg.solve(m, columns.T @ values)
