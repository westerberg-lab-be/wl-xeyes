"""The live sample: what the tracker sends wl-xcon for every image pulse.

`docs/contracts/live-sample.md` is the format, byte by byte; `include/xgaze/live.hpp` is the same in C++.
`Reader` is the reference for wl-xcon's. Nothing here comes from OpenIris's message."""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass
from enum import IntEnum, IntFlag

FORMAT_VERSION = 1
MAX_SAMPLES = 5
ERROR_UNKNOWN = 0xFFFFFFFF
GAP_MAX = 0xFFFF


class FormatError(ValueError):
    """Not a message of this format, or one that says something the format forbids."""


class Mark(IntEnum):
    GOOD = 0
    BLINK = 1
    P1_LOST = 2
    P4_LOST = 3
    PUPIL_LOST = 4
    LATE = 5
    NOT_BELIEVABLE = 6
    NO_IMAGE = 7


class Tracker(IntEnum):
    WL_XGAZE = 1
    WL_XEYES = 1  # the old name, for as long as the package `wl_xeyes` is kept
    OPENIRIS = 2


class SaidBy(IntEnum):
    MEASURED = 1
    INFERRED = 2


class Barcode(IntEnum):
    LOW = 0
    HIGH = 1
    UNKNOWN = 2


class Flag(IntFlag):
    IN_STEP = 1
    CLOCK_TRUSTED = 2
    ARRIVAL_TIME = 4


class PulseMark(IntEnum):
    """Whether it is certain which pulse an eye's image belongs to. 1 and 2 always mean that the clock is good."""

    NOT_STATED = 0
    CERTAIN = 1
    NOT_CERTAIN = 2


class Use(IntEnum):
    """What a reader does with one eye of a sample."""

    DO_NOT_USE = 0
    USE = 1
    USE_MARKED = 2  #: score it, and record it as marked: its time may be off by one or more pulses


@dataclass(frozen=True, slots=True)
class EyeSample:
    fine_mark: Mark
    coarse_mark: Mark
    said_by: SaidBy
    lamp: int
    fine: tuple[float, float]
    coarse: tuple[float, float]
    fine_confidence: float
    coarse_confidence: float
    pupil_mm: float
    lid_upper_mm: float
    lid_lower_mm: float
    torsion_deg: float
    p1: tuple[float, float]
    pulse_mark: PulseMark = PulseMark.NOT_STATED


@dataclass(frozen=True, slots=True)
class Sample:
    pulse: int
    mid_ns: int
    error_ns: int
    gap: int
    barcode: Barcode
    flags: Flag
    left: EyeSample
    right: EyeSample


@dataclass(frozen=True, slots=True)
class Message:
    tracker: Tracker
    version: tuple[int, int, int]
    setup: int
    settings: int
    run: int
    rate_hz: int
    um_per_px: tuple[float, float]
    optical_setup: int  #: the optical setup's id (docs/contracts/xeyes-files.md); 0 not stated
    sent_ns: int
    samples: tuple[Sample, ...]


# One letter a field, in the contract's order; `x` is a reserved byte. "<" adds no padding of its own.
_HEADER = struct.Struct("<4sHBB3HHIIH2x2fIq")
_SAMPLE = struct.Struct("<QqIHBB")
_EYE = struct.Struct("<4B2f2f2f3ff2fB3x")
_MAGIC = b"XEYE"
#: Marks about the whole eye: neither signal can be good, and there is no P1 to report.
_WHOLE_EYE = (Mark.BLINK, Mark.P1_LOST, Mark.LATE, Mark.NO_IMAGE)
_FLAGS = 0b111
_PULSE_MARKS = frozenset(PulseMark)


def pulse_mark(*, box: bool, clock_good: bool, arrival_time: bool, image: bool, in_doubt: bool) -> PulseMark:
    """What one eye of a sample says of its pulse. Every cause is asked for, so none is forgotten.

    `box`: the tracker was run with an eye box, silent or not. `clock_good`: flag bit 1 would be on if no pulse were in
    doubt, the limit on the error included; **not bit 1 itself**, which is off for a pulse in doubt too. `image`: this
    eye's image is in the sample. `in_doubt`: it is not certain which pulse that image belongs to."""
    if not box or not clock_good or arrival_time or not image:
        return PulseMark.NOT_STATED
    return PulseMark.NOT_CERTAIN if in_doubt else PulseMark.CERTAIN


def use_of(*, flags: int, mark: int) -> Use:
    """What a reader does with an eye whose `pulse_mark` is `mark`, in a sample with these `flags`. About the time only:
    whether the eye has a position is its two marks' to say."""
    if flags & Flag.CLOCK_TRUSTED or mark == PulseMark.CERTAIN:
        return Use.USE
    return Use.USE_MARKED if mark == PulseMark.NOT_CERTAIN else Use.DO_NOT_USE


def pack(message: Message) -> bytes:
    """The message's bytes. Raises `FormatError` if the format forbids it."""
    m = message
    try:
        parts = [_HEADER.pack(
            _MAGIC, FORMAT_VERSION, len(m.samples), m.tracker, *m.version, m.setup, m.settings, m.run, m.rate_hz,
            *_floats(*m.um_per_px), m.optical_setup, m.sent_ns,
        )]
        for s in m.samples:
            if s.flags & ~_FLAGS:
                raise FormatError(f"flags {s.flags:#x}: bits 3-7 are reserved")
            parts.append(_SAMPLE.pack(s.pulse, s.mid_ns, s.error_ns, s.gap, s.barcode, s.flags))
            parts += [_pack_eye(s.left), _pack_eye(s.right)]
    except (struct.error, TypeError, ValueError, OverflowError) as e:
        if isinstance(e, FormatError):
            raise
        raise FormatError(f"a value does not fit its field: {e}") from e
    data = b"".join(parts)
    unpack(data)  # one set of rules, applied to what is really sent
    return data


def _pack_eye(e: EyeSample) -> bytes:
    return _EYE.pack(e.fine_mark, e.coarse_mark, e.said_by, e.lamp, *_floats(
        *e.fine, *e.coarse, e.fine_confidence, e.coarse_confidence, e.pupil_mm, e.lid_upper_mm, e.lid_lower_mm,
        e.torsion_deg, *e.p1,
    ), _one_of(PulseMark, e.pulse_mark))  # here, for `unpack` lets any value pass


def _floats(*values: float) -> list[float]:
    """Every NaN as the one NaN, so a message has one set of bytes."""
    return [math.nan if math.isnan(v) else v for v in values]


def unpack(data: bytes) -> Message:
    """The message in `data`. Raises `FormatError`, and nothing else, if it is not exactly one."""
    if len(data) < _HEADER.size:
        raise FormatError(f"{len(data)} bytes: shorter than a header")
    magic, form, count, tracker, *version, setup, settings, run, rate, left, right, optical, sent = _HEADER.unpack_from(data)
    if magic != _MAGIC:
        raise FormatError(f"starts with {magic!r}, not {_MAGIC!r}")
    if form != FORMAT_VERSION:
        raise FormatError(f"format version {form}, not {FORMAT_VERSION}")
    if not 1 <= count <= MAX_SAMPLES:
        raise FormatError(f"{count} samples, not 1 to {MAX_SAMPLES}")
    each = _SAMPLE.size + 2 * _EYE.size
    if len(data) != _HEADER.size + count * each:
        raise FormatError(f"{len(data)} bytes, not the {_HEADER.size + count * each} of {count} samples")
    samples = tuple(_unpack_sample(data, _HEADER.size + n * each) for n in range(count))
    if any(older.pulse >= newer.pulse for newer, older in zip(samples, samples[1:])):
        raise FormatError(f"pulses {[s.pulse for s in samples]} are not newest first")
    for scale in (left, right):
        if not (math.isnan(scale) or 0 < scale < math.inf):
            raise FormatError(f"{scale} µm per pixel")
    return Message(_one_of(Tracker, tracker), tuple(version), setup, settings, run, rate, (left, right), optical, sent, samples)


def _unpack_sample(data: bytes, at: int) -> Sample:
    pulse, mid, error, gap, barcode, flags = _SAMPLE.unpack_from(data, at)
    at += _SAMPLE.size
    left, right = _unpack_eye(data, at, "left"), _unpack_eye(data, at + _EYE.size, "right")
    return Sample(pulse, mid, error, gap, _one_of(Barcode, barcode), Flag(flags & _FLAGS), left, right)


def _unpack_eye(data: bytes, at: int, side: str) -> EyeSample:
    (fine_mark, coarse_mark, said_by, lamp, fx, fy, cx, cy, fine_confidence, coarse_confidence,
     *rest, px, py, pulse) = _EYE.unpack_from(data, at)
    eye = EyeSample(
        _one_of(Mark, fine_mark), _one_of(Mark, coarse_mark), _one_of(SaidBy, said_by), lamp,
        (fx, fy), (cx, cy), fine_confidence, coarse_confidence, *rest, (px, py),
        PulseMark(pulse) if pulse in _PULSE_MARKS else PulseMark.NOT_STATED,  # never refused for it
    )
    _check_signal(f"{side} fine", eye.fine_mark, eye.fine, fine_confidence)
    _check_signal(f"{side} coarse", eye.coarse_mark, eye.coarse, coarse_confidence)
    if lamp == 0:
        raise FormatError(f"{side} eye: lamp 0")
    if any(math.isinf(v) for v in (*rest, px, py)):
        raise FormatError(f"{side} eye: an infinite number")
    marks = (eye.fine_mark, eye.coarse_mark)
    if any(mark in _WHOLE_EYE for mark in marks):
        if Mark.GOOD in marks:
            raise FormatError(f"{side} eye: marked {marks[0].name} and {marks[1].name}, and one is the whole eye's")
        if not (math.isnan(px) and math.isnan(py)):
            raise FormatError(f"{side} eye: marked {marks[0].name} and {marks[1].name}, with a P1")
    if Mark.BLINK in marks and said_by == SaidBy.INFERRED:
        raise FormatError(f"{side} eye: a blink nobody measured")
    return eye


def _check_signal(what: str, mark: Mark, pair: tuple[float, float], confidence: float) -> None:
    """A number beside a good mark, none beside any other."""
    if mark == Mark.GOOD:
        if not all(map(math.isfinite, pair)):
            raise FormatError(f"{what}: good, at {pair}")
        if not 0 <= confidence <= 1:
            raise FormatError(f"{what}: confidence {confidence}")
    elif not all(map(math.isnan, pair)) or confidence != 0:
        raise FormatError(f"{what}: {mark.name}, yet {pair} with confidence {confidence}")


def _one_of(kind: type[IntEnum], value: int) -> IntEnum:
    try:
        return kind(value)
    except ValueError:
        raise FormatError(f"{value} is no {kind.__name__}") from None


class Reader:
    """Takes messages as they arrive and gives each sample once, oldest first. The reference for wl-xcon's.

    It only goes forward: a late message of this run, or of the run before, gives nothing."""

    def __init__(self) -> None:
        self.lost = 0  #: pulses between the samples given for which none came
        self.restarts = 0  #: new run numbers after the first
        self._run: int | None = None
        self._run_before: int | None = None
        self._pulse: int | None = None  # the last sample given, in this run

    def accept(self, data: bytes) -> list[Sample]:
        """The samples in `data` not given before. Raises `FormatError`, changing nothing, if it is refused."""
        message = unpack(data)
        if message.run != self._run:
            if message.run == self._run_before:
                return []
            if self._run is not None:
                self.restarts += 1
            self._run_before, self._run, self._pulse = self._run, message.run, None
        new = []
        for sample in reversed(message.samples):
            if self._pulse is not None:
                if sample.pulse <= self._pulse:
                    continue
                self.lost += sample.pulse - self._pulse - 1
            self._pulse = sample.pulse
            new.append(sample)
        return new
