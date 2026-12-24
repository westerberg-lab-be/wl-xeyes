"""Good, or not good and why, for each eye in each picture. Never a guess at a position.

`include/xeyes/validity.hpp` is the same in C++; a fix made in one is made in the other, in the same
commit. Every rule is ours (the design's §4.4). Distances are in mm at the eye and times in ms, so the
rules hold for any camera at any rate.
"""

from __future__ import annotations

import math
from collections import deque
from collections.abc import Sequence
from dataclasses import dataclass, fields

import numpy as np

from wl_xeyes.finder import NAN2, Found
from wl_xeyes.live import EyeSample, Mark, SaidBy


#: The eye's usual opening is the middle one of this long, blinks left out.
USUAL_MS = 1000.0
#: How long noise makes a round P4, squared, px: this times its width, px, over its brightness in noises (`Judge._split`).
SPLIT_NOISE = 12.5
#: A signal not good for this long has a gap: the first value after it must be agreed with by the next (`Judge._believed`). By then an eye may
#: be 1.2 mm away, 14 degrees in fine, at the limit of believable speed. Ours.
GAP_MS = 10.0


@dataclass(frozen=True)
class Limits:
    """Starting values, set on simulated eyes; re-set on the bench (XY-008)."""

    #: P4 is lost if it is dimmer than this many noises, wider or worse fitted than this,
    p4_min_snr: float = 8.0
    p4_widest_mm: float = 0.060
    #: or narrower than any P4 can be (XY-090). P4 is the lamp's image through the eye, no narrower than the die's own
    #: image: a 1 mm die behind a 60 mm lens (the design, §3.2) is 16.7 mrad, and the traced eye of `reach` puts P4 3.4 to
    #: 3.8 mm a radian, so 57 to 63 um across, which the bell fits at 0.0167 mm or wider at 30 um a pixel and wider still
    #: at finer pixels. A single bright pixel is fitted at the fit's narrowest, 0.4 times `spot_sigma_mm`: 0.014 mm. The
    #: limit lies between (`docs/measurements/simulation/2026-12-21-comparison-fixes.md`).
    p4_narrowest_mm: float = 0.015
    p4_worst_misfit: float = 3.0
    #: or longer one way than the other by more than this and what noise does to it (weakness A7): two peaks fitted as one put P4 between
    #: them. In these terms two like peaks are half as long as they are apart, so this is two that are a P4's width (SD, 0.032 mm)
    #: apart. A P4 that moved half its length or more since the image before is long because the eye turned, and is kept.
    p4_longest_mm: float = 0.016
    #: this near the pupil's edge, or this near P1.
    p4_edge_mm: float = 0.15
    p4_from_p1_mm: float = 0.40
    #: P1 is lost if it is wider or worse fitted than this. A glint on a lid is often a little wider.
    p1_widest_mm: float = 0.050
    p1_worst_misfit: float = 10.0
    #: A signal is not believable if it moved faster than this since it was last good.
    speed_mm_per_ms: float = 0.12
    #: A blink: the opening between the lids falls by this part of its usual size within this time, or
    #: the upper lid hides this part of the pupil's edge. The fine signal is kept all the same while it is clearly
    #: seen: P1 and P4 hold, and for `blink_ends_ms` since this began the lid has not fallen so, nor hidden the pupil's
    #: middle, nor come within `p4_edge_mm` of P4, nor been about to at the speed it falls. The coarse signal is then marked lost (XY-020).
    lid_drop: float = 0.30
    lid_drop_ms: float = 10.0
    covered: float = 0.25
    #: It ends when neither has held for this long: the lids are seen open again. A pupil that stays
    #: away, or an opening that stays small, is a blink for this long at most; after that the eye is
    #: lost, or rests another way.
    blink_ends_ms: float = 10.0
    blink_longest_ms: float = 1000.0

    def __post_init__(self):
        if not all(0 < getattr(self, f.name) < math.inf for f in fields(self)):
            raise ValueError("every limit is above 0")
        if self.lid_drop >= 1 or self.covered >= 1:
            raise ValueError("lid_drop and covered are parts, under 1")
        if self.p4_narrowest_mm >= self.p4_widest_mm:
            raise ValueError("p4_narrowest_mm is under p4_widest_mm")
        if self.lid_drop_ms > USUAL_MS:
            raise ValueError("lid_drop_ms is at most 1000")


class Judge:
    """One eye's judge. It keeps what it needs between pictures; give it every picture, in order."""

    def __init__(self, limits: Limits, rate_hz: float):
        if not 1 <= rate_hz <= 10_000:
            raise ValueError(f"{rate_hz} pictures a second")
        self._limits, self._ms = limits, 1000 / rate_hz
        self._forget()

    def change(self, limits: Limits) -> None:
        """Other limits from the next picture on. What it knows of the lids and of the last good places stays."""
        self._limits = limits

    def _forget(self) -> None:
        self._pulse: int | None = None
        second = max(1, math.ceil(USUAL_MS / self._ms))
        self._openings: deque[float] = deque(maxlen=second)
        self._uppers: deque[float] = deque(maxlen=second)
        self._recent: deque[tuple[int, float]] = deque()
        self._blinking = False
        self._began = self._held = self._unclear = 0
        self._fell = 0.0  # how far the opening shrank within `lid_drop_ms`, in mm
        self._p4: tuple[int, float, float] | None = None  # where P4 last was in the picture, good or not
        self._good = False  # the image before gave a good signal
        self._fine, self._coarse = _Trail(), _Trail()

    def judge(self, found: Found, um_per_px: float, pulse: int) -> EyeSample:
        """This picture's sample. A pulse count that does not rise starts over, as after a restart."""
        if self._pulse is not None and pulse <= self._pulse:
            self._forget()
        self._pulse = pulse
        mm = um_per_px / 1000
        has_pupil = math.isfinite(found.pupil[0])
        has_p1 = (
            math.isfinite(found.p1[0])
            and _width_at_rest(found.p1_sigma_px, found.p1_smear_px) * mm <= self._limits.p1_widest_mm
            and found.p1_misfit <= self._limits.p1_worst_misfit
        )
        hidden = _hidden(found, mm) if has_pupil else 0.0

        fine = coarse = NAN2
        if self._blink(found, has_pupil, hidden, pulse):
            fine_mark = coarse_mark = Mark.BLINK
            if not self._clear_of_the_lid(found, mm):
                self._unclear = pulse
            clear = (pulse - self._unclear) * self._ms >= self._limits.blink_ends_ms
            if clear and has_p1 and self._p4_holds(found, has_pupil, mm):
                # Welfare item 3. A lid that rests over part of the pupil: the fine signal is kept while P1 and P4 are
                # clearly seen, and the coarse one, whose pupil the lid hides, is marked lost (the PI, 2026-12-21; XY-020).
                kept = (found.p1[0] - found.p4[0], found.p1[1] - found.p4[1])
                if self._believed(kept, self._fine, mm, pulse) == Mark.GOOD:
                    fine, fine_mark, coarse_mark = kept, Mark.GOOD, Mark.PUPIL_LOST
        elif not has_p1:
            fine_mark = coarse_mark = Mark.P1_LOST
        else:
            fine_mark, coarse_mark = Mark.P4_LOST, Mark.PUPIL_LOST
            if self._p4_holds(found, has_pupil, mm):
                fine = (found.p1[0] - found.p4[0], found.p1[1] - found.p4[1])
                fine_mark = self._believed(fine, self._fine, mm, pulse)
            if has_pupil:
                coarse = (found.pupil[0] - found.p1[0], found.pupil[1] - found.p1[1])
                coarse_mark = self._believed(coarse, self._coarse, mm, pulse)
        if math.isfinite(found.p4[0]):
            self._p4 = (pulse, *found.p4)
        self._good = Mark.GOOD in (fine_mark, coarse_mark)
        good_fine, good_coarse = fine_mark == Mark.GOOD, coarse_mark == Mark.GOOD
        whole_eye = fine_mark in (Mark.BLINK, Mark.P1_LOST)
        return EyeSample(
            fine_mark=fine_mark, coarse_mark=coarse_mark, said_by=SaidBy.MEASURED, lamp=1,
            fine=fine if good_fine else NAN2, coarse=coarse if good_coarse else NAN2,
            # How far above the dimmest P4 allowed; and how much of the pupil's edge the lid leaves.
            fine_confidence=1 - self._limits.p4_min_snr * found.noise_dn / found.p4_height if good_fine else 0.0,
            coarse_confidence=1 - hidden if good_coarse else 0.0,
            pupil_mm=found.axes_px[0] * mm, lid_upper_mm=found.lid_upper_mm, lid_lower_mm=found.lid_lower_mm,
            torsion_deg=math.nan, p1=NAN2 if whole_eye else found.p1,
        )

    def p1_held(self, pulse: int) -> bool:
        """Whether the image just before `pulse`, and no older one, gave a good signal, and so a P1 that was believed. For the finder,
        before it looks at the image of `pulse`: only then may P1's place say which of two spots is P1 (`finder.find`)."""
        return self._good and self._pulse is not None and pulse == self._pulse + 1

    def _blink(self, found: Found, has_pupil: bool, hidden: float, pulse: int) -> bool:
        limits = self._limits
        opening = found.lid_upper_mm - found.lid_lower_mm  # NaN unless both are seen
        usual, usual_upper = _middle(self._openings), _middle(self._uppers)
        while self._recent and (pulse - self._recent[0][0]) * self._ms > limits.lid_drop_ms:
            self._recent.popleft()
        widest = max((was for _, was in self._recent), default=math.nan)
        if math.isfinite(opening):
            self._recent.append((pulse, opening))

        holds = hidden >= limits.covered
        dropped = widest - opening >= limits.lid_drop * usual  # False beside a NaN
        if dropped:
            self._unclear = pulse
        self._fell = max(widest - opening, 0.0) if math.isfinite(widest - opening) else 0.0
        if not self._blinking:
            holds = holds or dropped
            if holds:
                self._blinking, self._began, self._unclear = True, pulse, pulse  # a blink until it is seen to rest
        elif (pulse - self._began) * self._ms <= limits.blink_longest_ms:
            # Over only once the lids are seen open again: both, or the upper where the lower is not in view;
            # where no lid ever is, once the pupil is back.
            part = 1 - limits.lid_drop
            if math.isfinite(opening) and math.isfinite(usual):
                opened = opening >= part * usual
            elif math.isfinite(usual_upper):
                opened = found.lid_upper_mm >= part * usual_upper
            else:
                opened = has_pupil
            holds = holds or not opened
        if holds:
            self._held = pulse
        elif self._blinking and (pulse - self._held) * self._ms >= limits.blink_ends_ms:
            self._blinking = False
            if (pulse - self._began) * self._ms > limits.blink_longest_ms:
                self._openings.clear()  # the eye now rests another way
                self._uppers.clear()
        if not self._blinking and math.isfinite(opening):
            self._openings.append(opening)
        if not self._blinking and math.isfinite(found.lid_upper_mm):
            self._uppers.append(found.lid_upper_mm)
        return self._blinking

    def _p4_holds(self, found: Found, has_pupil: bool, mm: float) -> bool:
        limits = self._limits
        return (
            math.isfinite(found.p4[0])
            and found.p4_height >= limits.p4_min_snr * found.noise_dn
            and limits.p4_narrowest_mm <= _width_at_rest(found.p4_sigma_px, found.p4_smear_px) * mm <= limits.p4_widest_mm
            and found.p4_misfit <= limits.p4_worst_misfit
            and not self._split(found, mm)
            and math.hypot(found.p1[0] - found.p4[0], found.p1[1] - found.p4[1]) * mm >= limits.p4_from_p1_mm
            and (not has_pupil or _inside(found, found.p4) * mm >= limits.p4_edge_mm)
        )

    def _split(self, found: Found, mm: float) -> bool:
        """Whether P4 is too long to be one spot, and did not move so far since the last picture that this is why."""
        # What noise makes of a round one, by its brightness, width and pixel: none of 5400 simulated was longer than this
        # with `p4_longest_mm` (docs/measurements/simulation/2026-12-21-comparison-fixes.md).
        noise = SPLIT_NOISE * found.p4_sigma_px * found.noise_dn / found.p4_height
        if not found.p4_stretch_px**2 > (self._limits.p4_longest_mm / mm) ** 2 + noise:
            return False
        if self._p4 is None:
            return False
        # A streak of length L is L / sqrt(12) long in these terms, and the eye moved at least half of L from one middle to the next.
        moved = math.hypot(found.p4[0] - self._p4[1], found.p4[1] - self._p4[2])
        return moved < math.sqrt(3) * found.p4_stretch_px

    def _clear_of_the_lid(self, found: Found, mm: float) -> bool:
        """Whether the upper lid is above the pupil's middle and `p4_edge_mm` or more above P4, as P4 must be from the
        pupil's edge, and would be if it fell as far again as in the last `lid_drop_ms`. False where the lid, or P4, is
        not seen."""
        return found.lid_upper_mm > 0 and found.lid_upper_mm - (found.pupil[1] - found.p4[1]) * mm - self._fell >= self._limits.p4_edge_mm

    def _believed(self, now, trail: _Trail, mm: float, pulse: int) -> Mark:
        """The mark for a signal at `now`, which `trail` then goes on from. It is good if it is no farther from where it was last good
        than an eye can have moved since. After a gap that is almost anywhere, so there one value alone is not believed: the next one
        must agree with it (weakness A8), and less than `GAP_MS` later: images that keep coming farther apart give no signal (the PI,
        2026-12-24). Nor does the very first of all bind the next."""

        def reached(at) -> bool:
            return math.hypot(now[0] - at[1], now[1] - at[2]) * mm <= self._limits.speed_mm_per_ms * (pulse - at[0]) * self._ms

        def long_ago(at) -> bool:
            return pulse - at[0] > 1 and (pulse - at[0]) * self._ms >= GAP_MS

        here = (pulse, *now)
        if trail.at is None:
            trail.at = here
            return Mark.GOOD
        if not reached(trail.at):
            trail.waits = here  # those refused may agree with each other, so that the first one in reach is good
            if not trail.sure:
                trail.at = here  # one of the first two is wrong, and nothing says which
            return Mark.NOT_BELIEVABLE
        if long_ago(trail.at) and (trail.waits is None or long_ago(trail.waits) or not reached(trail.waits)):
            trail.waits = here
            return Mark.NOT_BELIEVABLE
        trail.at, trail.waits, trail.sure = here, None, True
        return Mark.GOOD


class _Trail:
    """Where a signal was last good, as (pulse, x, y), px; whether a second value agreed with it; and the newest refused, which the next may agree with."""

    def __init__(self) -> None:
        self.at: tuple[int, float, float] | None = None
        self.waits: tuple[int, float, float] | None = None
        self.sure = False


def _middle(values: Sequence[float]) -> float:
    """The middle one; of an even count, the lower of the two; NaN of none."""
    return float(np.sort(values)[(len(values) - 1) // 2]) if values else math.nan


def _width_at_rest(sigma: float, smear: float) -> float:
    """A spot's width without its streak: the eye's movement during the exposure is no fault of the spot. A streak of length L adds
    L^2/12 to the spread along it, so half that to the mean of the two ways."""
    return math.sqrt(max(sigma**2 - smear**2 / 24, 0.0))


def _hidden(found: Found, mm: float) -> float:
    """The part of the pupil's edge, 0 to 1, that the upper lid hides; 0 if that lid is not seen."""
    c, s = math.cos(found.angle_rad), math.sin(found.angle_rad)
    half = math.hypot(found.axes_px[0] * s, found.axes_px[1] * c) / 2 * mm
    return math.acos(max(found.lid_upper_mm / half, -1.0)) / math.pi if found.lid_upper_mm < half else 0.0


def _inside(found: Found, at: tuple[float, float]) -> float:
    """How far inside the pupil's edge, in px, near the edge; to first order."""
    c, s = math.cos(found.angle_rad), math.sin(found.angle_rad)
    long, short = found.axes_px[0] / 2, found.axes_px[1] / 2
    dx, dy = at[0] - found.pupil[0], at[1] - found.pupil[1]
    u, v = (c * dx + s * dy) / long, (c * dy - s * dx) / short
    out = math.hypot(u, v)
    slope = math.hypot(u / long, v / short)
    return (1 - out) * out / slope if slope > 0 else short


def pad(marks: Sequence[Mark], rate_hz: float, before_ms: float = 50.0, after_ms: float = 80.0) -> np.ndarray:
    """Which samples lie in a blink, or this near one: `marks` holds one mark for each image pulse, in
    order. For a file, after the fact; the live mark never reaches back."""
    blink = np.asarray(marks, dtype=np.int64) == Mark.BLINK
    before, after = (math.ceil(ms * rate_hz / 1000 - 1e-9) for ms in (before_ms, after_ms))
    total = np.r_[0, blink.cumsum()]
    at = np.arange(len(blink))
    return total[np.minimum(at + before + 1, len(blink))] > total[np.maximum(at - after, 0)]
