"""The reference for how fine and coarse gaze join, and for the fast saccade rules. They run in wl-xcon.

`docs/contracts/joining.md` is the contract; `tests/golden/join-v1/` holds traces and their answers.
**One of each for each eye. One `step` for every image pulse, in order, a pulse with no sample included**
(as a lost one). Gaze is in degrees after the maps: across (right positive) and up, each along its own
axis of a flat screen, as wl-xcon has it. Times are seconds on the rig's clock.

This fixes the answers, not the method: a session's version must not allocate, and this one does.
Set on simulated eyes only. The 50 ms wait before an answer is scored is not here: wl-xcon builds it.
"""

from __future__ import annotations

import math
from collections import deque
from dataclasses import dataclass

#: A time further back than this is a clock set anew, not a sample out of order.
CLOCK_SET_S = 0.5
#: Two times this close are one: 50 ms on a clock of seconds is rarely exactly 0.05.
_ROUNDING_S = 1e-9
_NOWHERE = (math.nan, math.nan, None)


class _Timed:
    """Takes only times that go forward. A refused one changes nothing but `refused`."""

    def __init__(self) -> None:
        self.refused = 0  #: samples not used, their time being no number or not after the last one's
        self._t: float | None = None
        self._start_over()

    def _takes(self, t: float) -> bool:
        if math.isfinite(t):
            if self._t is not None and self._t - t > CLOCK_SET_S:
                self._start_over()
                self._t = None
            if self._t is None or t > self._t:
                self._t = t
                return True
        self.refused += 1
        return False

    def _start_over(self) -> None:
        raise NotImplementedError


class Joiner(_Timed):
    """One eye's gaze from its two signals: fine while it is good, else coarse, moved to meet it.

    - While fine is in use and both are good, their difference is kept for the last `keep_s`.
    - When fine goes, coarse is given, moved by the mean of that difference. `shift` is that move, and
      stands still until fine has come back and gone again. It is None until both were once seen together:
      coarse is then given as it came.
    - Fine is in use again once it has been good for `back_s` without a break.
    - A pulse with neither signal says nothing about P4. Fine stays in use if it is good again within
      `back_s` of its last sample; after longer, a blink for one, it waits like any other return.
    """

    def __init__(self, keep_s: float = 0.5, back_s: float = 0.050) -> None:
        if not 0 < keep_s < math.inf:
            raise ValueError(f"keep_s {keep_s}: not above 0")
        if not 0 <= back_s < math.inf:
            raise ValueError(f"back_s {back_s}: not 0 or more")
        self.keep_s, self.back_s = keep_s, back_s
        super().__init__()

    def _start_over(self) -> None:
        self.shift: tuple[float, float] | None = None
        self._on_fine = True
        self._fine_at: float | None = None  # the last fine sample given
        self._good_since: float | None = None  # while fine waits: its first good sample
        self._apart: deque[tuple[float, float, float]] = deque()  # (time, fine − coarse)

    def step(
        self, t: float, fine: tuple[float, float] | None, coarse: tuple[float, float] | None,
    ) -> tuple[float, float, str | None]:
        """Gaze at `t`, and the signal it came from: "fine", "coarse", or None beside two NaN."""
        if not self._takes(t):
            return _NOWHERE
        fine, coarse = _measured(fine), _measured(coarse)
        if fine is None:
            self._stop_waiting()
            if coarse is None:
                return _NOWHERE
            if self._on_fine:
                self._leave_fine()
            return self._moved(coarse)
        if self._on_fine and self._fine_at is not None and t - self._fine_at > self.back_s + _ROUNDING_S:
            self._leave_fine()
        if not self._on_fine:
            if self._good_since is None:
                self._good_since = t
            if t - self._good_since >= self.back_s - _ROUNDING_S:
                self._on_fine, self._good_since = True, None
        if coarse is not None:
            self._compare(t, fine, coarse)
        if self._on_fine:
            self._fine_at = t
            return (*fine, "fine")
        return _NOWHERE if coarse is None else self._moved(coarse)

    def _compare(self, t: float, fine: tuple[float, float], coarse: tuple[float, float]) -> None:
        self._apart.append((t, fine[0] - coarse[0], fine[1] - coarse[1]))
        while t - self._apart[0][0] >= self.keep_s - _ROUNDING_S:
            self._apart.popleft()

    def _stop_waiting(self) -> None:
        """Forget what was compared while fine waited: a P4 that did not last may have been a false one."""
        if self._good_since is not None:
            while self._apart and self._apart[-1][0] >= self._good_since:
                self._apart.pop()
            self._good_since = None

    def _leave_fine(self) -> None:
        self._on_fine = False
        if self._apart:
            self.shift = tuple(math.fsum(a[axis] for a in self._apart) / len(self._apart) for axis in (1, 2))

    def _moved(self, coarse: tuple[float, float]) -> tuple[float, float, str]:
        across, up = self.shift or (0.0, 0.0)
        return coarse[0] + across, coarse[1] + up, "coarse"


def _measured(pair: tuple[float, float] | None) -> tuple[float, float] | None:
    return pair if pair is not None and all(map(math.isfinite, pair)) else None


class _Running(_Timed):
    """Fires on the `samples`th yes running, once, then not before `samples` no running."""

    _starts_ready: bool

    def __init__(self, samples: int) -> None:
        if not isinstance(samples, int) or samples < 1:
            raise ValueError(f"samples {samples!r}: not a whole number above 0")
        self.samples = samples
        super().__init__()

    def _start_over(self) -> None:
        self._ready = self._starts_ready
        self._restart()

    def _restart(self) -> None:
        self._yes = self._no = 0

    def _count(self, yes: bool, t: float) -> float | None:
        if not yes:
            self._yes, self._no = 0, self._no + 1
            self._ready = self._ready or self._no >= self.samples
            return None
        self._yes, self._no = self._yes + 1, 0
        if not self._ready or self._yes < self.samples:
            return None
        self._ready = False
        return t


class Fast(_Running):
    """A saccade has started: `samples` speeds running above `speed_deg_s`.

    A speed is the true visual angle between two samples next to each other, over the time between them.
    So it fires on the 4th sample of a movement at the soonest with 3, and once a movement: again only
    after as many speeds running at or below the line. A lost sample has no speed, nor has the one after."""

    _starts_ready = True

    def __init__(self, speed_deg_s: float = 60.0, samples: int = 3) -> None:
        if not 0 < speed_deg_s < math.inf:
            raise ValueError(f"speed_deg_s {speed_deg_s}: not above 0")
        self.speed_deg_s = speed_deg_s
        super().__init__(samples)

    def _restart(self) -> None:
        super()._restart()
        self._last: tuple[float, tuple[float, float, float]] | None = None

    def step(self, t: float, x: float, y: float) -> float | None:
        """`t` if the rule fired on this sample, else None. NaN is a lost sample."""
        if not self._takes(t):
            return None
        if not _on_a_screen(x, y):
            self._restart()
            return None
        before, self._last = self._last, (t, _toward(x, y))
        if before is None:
            return None
        return self._count(_angle_deg(before[1], self._last[1]) > self.speed_deg_s * (t - before[0]), t)


@dataclass(frozen=True, slots=True)
class Line:
    """A line through `(x, y)`, in degrees. Past it is the side that `(toward_x, toward_y)` points to."""

    x: float
    y: float
    toward_x: float
    toward_y: float

    def __post_init__(self) -> None:
        if not all(map(math.isfinite, (self.x, self.y, self.toward_x, self.toward_y))):
            raise ValueError(f"{self}: a number that is none")
        if self.toward_x == self.toward_y == 0:
            raise ValueError(f"{self}: no side to cross to")

    def past(self, x: float, y: float) -> bool:
        return (x - self.x) * self.toward_x + (y - self.y) * self.toward_y > 0


class Crossed(_Running):
    """Gaze has crossed a line: `samples` running past it, after as many running on the near side."""

    _starts_ready = False

    def __init__(self, line: Line, samples: int = 2) -> None:
        self.line = line
        super().__init__(samples)

    def step(self, t: float, x: float, y: float) -> float | None:
        """`t` if the rule fired on this sample, else None. NaN is a lost sample."""
        if not self._takes(t):
            return None
        if not _on_a_screen(x, y):
            self._restart()
            return None
        return self._count(self.line.past(x, y), t)


def _on_a_screen(x: float, y: float) -> bool:
    """A position a flat screen can have. False for NaN."""
    return abs(x) < 90 and abs(y) < 90


def _toward(x: float, y: float) -> tuple[float, float, float]:
    """Where gaze points, of any length: across, up and ahead."""
    return math.tan(math.radians(x)), math.tan(math.radians(y)), 1.0


def _angle_deg(a: tuple[float, float, float], b: tuple[float, float, float]) -> float:
    across = a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]
    return math.degrees(math.atan2(math.hypot(*across), a[0] * b[0] + a[1] * b[1] + a[2] * b[2]))
