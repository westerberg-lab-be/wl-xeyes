"""Ours against OpenIris, the program it is to replace: four tests on the same images (the design's §8), and their report.

    python -m wl_xgaze.compare images --recording NAME XEYES STORAGE ... --out images.csv   # for whoever runs OpenIris
    python -m wl_xgaze.compare table  --recording NAME XEYES STORAGE ... --out ours.csv     # ours, from `xgaze-retrack`
    python -m wl_xgaze.compare report --ours ours.csv --theirs theirs.csv --labels one.csv two.csv --dots dots.csv --out FOLDER

**Until every test passes in both eyes, no data of ours is analyzed.** So a test has three answers, and "not enough" is the one for
too little data, for unlike things, and for whatever rests on one person's word. Every number that decides is a field of `Limits`.
`docs/contracts/comparing.md` says in words what each test does and what each person hands over.

**The files. Each is a CSV that may begin with lines `# name: value`; the columns are exactly these, in this order.**

A program's table (`read_table`), one line for each image that the program was given, in order:

    # program: OpenIris 1.2          # rate_hz: 500          # filter: none          # usable: when its user would use a sample, in words
    session,eye,image,fine_x,fine_y,fine_usable,coarse_x,coarse_y,coarse_usable,blink

- `image` is the number `images.csv` gives that image: the pulses of the recording, counted from 0. Both tables say the same number for the
  same image, or nothing here means anything. An image that the program dropped has no line.
- `fine` is P1 - P4 and `coarse` pupil - P1, both in the camera's pixels as the picture has them: x to its right, y **down**; `nan` for none.
- `fine_usable`, `coarse_usable`, `blink`: 1 or 0. A number may stand beside `usable` 0. How "usable" is decided is fixed **before** anybody sees a
  result, and is the same for the whole table.

One person's labels (`read_labels`), made from the images alone:

    # labeler: A                     # saw_programs: no
    session,eye,first,last,state     first and last image, both included

`open`: no lid over the pupil; `moving`: a lid over part of it; `closed`: a lid over its middle; `unclear`. What is not labeled is not used.

The dots the animal looked at (`read_dots`), in degrees to the right and up, each time it held one, from its first image to its last:

    session,x_deg,y_deg,first,last
"""

from __future__ import annotations

import argparse
import dataclasses
import hashlib
import io
import json
import math
import sys
from dataclasses import dataclass, field
from datetime import UTC, datetime
from pathlib import Path

import numpy as np

from wl_xgaze import __version__, files, improved
from wl_xgaze.live import Mark
from wl_xgaze.rawvideo import Eye

PASS, FAIL, NOT_ENOUGH = "pass", "fail", "not enough"
EYES = ("left", "right")
#: Each test, and what it asks.
TESTS = {
    "noise": "While the animal holds its gaze on a dot, does our position jitter no more from image to image than OpenIris’s?",
    "place": "Do both programs put the eye in the same place at every dot, and do they agree how far apart the dots are?",
    "usable": "While the eye is open, do we give a usable position at least as often as OpenIris?",
    "blinks": "Do we see the blinks that two people see in the images, and no others?",
}
COLUMNS = ["session", "eye", "image", "fine_x", "fine_y", "fine_usable", "coarse_x", "coarse_y", "coarse_usable", "blink"]
STATES = ("", "open", "moving", "closed", "unclear")  #: by number; 0 is not labeled
OPEN, MOVING, CLOSED, UNCLEAR = 1, 2, 3, 4


class TableError(ValueError):
    """A file that is not what it should be, or two that cannot be compared."""


def _limit(default: float, whose: str, unit: str, says: str):
    return field(default=default, metadata={"whose": whose, "unit": unit, "says": says})


@dataclass(frozen=True)
class Limits:
    """Every number that decides. Those of the design are the PI's; the others are ours, and only ever turn a pass into "not enough"."""

    noise_ratio: float = _limit(1.0, "the design", "times", "our jitter over OpenIris’s, at most, to two decimals")
    offset_arcmin: float = _limit(1.0, "the design", "′", "offset at any dot, at most")
    scale_percent: float = _limit(1.0, "the design", "%", "difference in scale, at most")
    within_deg: float = _limit(10.0, "the design", "°", "from straight ahead: how far out usable images are counted")
    caught_percent: float = _limit(99.0, "the design", "%", "share of the blinks that we catch, at least")
    called_good_percent: float = _limit(1.0, "the design", "%", "share of the images with the pupil covered that we call good, at most")
    false_in_10_min: float = _limit(1.0, "the design", "", "false blinks in 10 minutes of open eye, at most")
    blinks: int = _limit(200, "the design", "", "blinks that both people saw, in each eye, at least")
    sessions: int = _limit(3, "the design", "", "sessions, at least")
    session_minutes: float = _limit(30.0, "the design", "min", "length of each session, at least")
    open_minutes: float = _limit(10.0, "ours", "min", "images that both people call open, in each eye, at least")
    noise_spread: float = _limit(1.05, "ours", "times", "our jitter over OpenIris’s: the top of its 95% range, at most, for a pass")
    noise_worst_arcmin: float = _limit(1.0, "ours", "′", "jitter of either program, at most: above it, equal jitter shows nothing")
    noise_seconds: float = _limit(60.0, "ours", "s", "steady gaze in each session, at least, to measure jitter")
    fixation_share: float = _limit(50.0, "ours", "%", "share of OpenIris’s usable images at the dots that we can use too, at least")
    dots: int = _limit(5, "ours", "", "dots in each session, at least")
    dot_seconds: float = _limit(1.0, "ours", "s", "images at each dot, at least")
    dot_visits: int = _limit(3, "ours", "", "looks at each dot, at least")
    map_miss_deg: float = _limit(1.0, "ours", "°", "how far the dots may lie from where OpenIris’s numbers put them")
    lost_by_both_percent: float = _limit(5.0, "ours", "%", "share of the open images that neither program can use, at most")
    unclear_percent: float = _limit(5.0, "ours", "%", "share of the labeled images that a person calls unclear, at most")
    one_only_percent: float = _limit(1.0, "ours", "%", "share of a session’s images that only one of the two programs has, at most")


# The files ----------------------------------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Track:
    """One eye in one session: one entry for each image that the program was given."""

    image: np.ndarray
    fine: np.ndarray  #: (images, 2), px
    fine_usable: np.ndarray
    coarse: np.ndarray
    coarse_usable: np.ndarray
    blink: np.ndarray


@dataclass(frozen=True)
class Trace:
    """One program's results, as its table has them."""

    program: str
    rate_hz: float
    header: dict[str, str]  #: `filter`, `usable`, and whatever else its first lines say
    tracks: dict[tuple[str, str], Track]  #: by session and eye


@dataclass(frozen=True)
class Span:
    first: int
    last: int
    state: str


@dataclass(frozen=True)
class Labels:
    """What one person saw in the images."""

    labeler: str
    saw_programs: bool
    spans: dict[tuple[str, str], list[Span]]
    header: dict[str, str] = field(default_factory=dict)


@dataclass(frozen=True)
class Dot:
    x_deg: float
    y_deg: float
    first: int
    last: int


def _read(path: str | Path, columns: list[str], kinds: list[str]) -> tuple[dict[str, str], np.ndarray]:
    """The lines `# name: value` at its head with the file's name and sum, and its rows."""
    path = Path(path)
    try:
        data = path.read_bytes()
        text = data.decode("utf-8-sig")
    except (OSError, UnicodeDecodeError) as e:
        raise TableError(f"{path.name}: cannot be read: {e}") from e
    header, at = {}, 0
    while text.startswith("#", at):
        end = text.find("\n", at) + 1 or len(text)
        name, colon, value = text[at + 1 : end].partition(":")
        if colon:
            header[name.strip()] = value.strip()
        at = end
    end = text.find("\n", at) + 1 or len(text)
    if [c.strip() for c in text[at:end].split(",")] != columns:
        raise TableError(f"{path.name}: its columns are not {','.join(columns)}")
    try:
        rows = np.loadtxt(io.StringIO(text[end:]), delimiter=",", dtype=list(zip(columns, kinds, strict=True)), ndmin=1, comments=None) if text[end:].strip() else \
            np.empty(0, dtype=list(zip(columns, kinds, strict=True)))
    except ValueError as e:
        raise TableError(f"{path.name}: a line that cannot be read: {e}") from e
    return header | {"file": path.name, "sha256": hashlib.sha256(data).hexdigest()}, rows


def _by_key(name: str, rows: np.ndarray) -> dict[tuple[str, str], np.ndarray]:
    """Rows by session and eye, in their order."""
    wrong = ~np.isin(rows["eye"], EYES)
    if wrong.any():
        raise TableError(f"{name}: eye {str(rows['eye'][wrong.argmax()])!r}: it is left or right")
    if not len(rows):
        return {}
    turns = np.flatnonzero(np.r_[True, (rows["session"][1:] != rows["session"][:-1]) | (rows["eye"][1:] != rows["eye"][:-1])])
    out: dict[tuple[str, str], list[np.ndarray]] = {}
    for part in np.split(rows, turns[1:]):
        out.setdefault((str(part["session"][0]), str(part["eye"][0])), []).append(part)
    return {key: np.concatenate(parts) for key, parts in out.items()}


def read_table(path: str | Path) -> Trace:
    """A program's results (the head of this file says what is in it). Raises `TableError`, with the line's image number where it can."""
    name = Path(path).name
    header, rows = _read(path, COLUMNS, ["U64", "U8", "i8", "f8", "f8", "i1", "f8", "f8", "i1", "i1"])
    for needed in ("program", "rate_hz", "filter", "usable"):
        if not header.get(needed):
            raise TableError(f"{name}: it begins with no line `# {needed}: ...`")
    try:
        rate = float(header["rate_hz"])
    except ValueError:
        rate = 0
    if not 1 <= rate <= 10_000:
        raise TableError(f"{name}: rate_hz {header['rate_hz']}: not a number of images a second")
    tracks = {}
    for (session, eye), some in _by_key(name, rows).items():
        where, image = f"{name}: session {session}, {eye} eye", some["image"]
        back = np.flatnonzero(np.diff(image, prepend=-1) <= 0)
        if len(back):
            raise TableError(f"{where}: image {image[back[0]]} does not come after the one before it")
        columns = {}
        for signal in ("fine", "coarse"):
            xy, usable = np.stack([some[f"{signal}_x"], some[f"{signal}_y"]], 1).astype(np.float32), some[f"{signal}_usable"]
            if np.isinf(xy).any():
                raise TableError(f"{where}: {signal} is inf at image {image[np.isinf(xy).any(1).argmax()]}")
            wrong = (usable != 0) & ((usable != 1) | np.isnan(xy).any(1))
            if wrong.any():
                raise TableError(f"{where}: {signal}_usable at image {image[wrong.argmax()]} is not 0, nor 1 beside two numbers")
            columns |= {signal: xy, f"{signal}_usable": usable == 1}
        if not np.isin(some["blink"], (0, 1)).all():
            raise TableError(f"{where}: blink is 1 or 0")
        tracks[session, eye] = Track(image=image.copy(), blink=some["blink"] == 1, **columns)
    return Trace(header.pop("program"), rate, {k: v for k, v in header.items() if k != "rate_hz"}, tracks)


def write_table(trace: Trace, path: str | Path) -> None:
    head = {"program": trace.program, "rate_hz": trace.rate_hz} | {k: v for k, v in trace.header.items() if k not in ("file", "sha256")}
    with Path(path).open("w", encoding="utf-8", newline="\n") as out:
        out.writelines(f"# {name}: {value}\n" for name, value in head.items())
        out.write(",".join(COLUMNS) + "\n")
        for (session, eye), t in trace.tracks.items():
            rows = zip(t.image.tolist(), *t.fine.T.tolist(), t.fine_usable.astype(int).tolist(), *t.coarse.T.tolist(), t.coarse_usable.astype(int).tolist(),
                       t.blink.astype(int).tolist(), strict=True)
            out.writelines(f"{session},{eye},{n},{fx:.9g},{fy:.9g},{f},{cx:.9g},{cy:.9g},{c},{b}\n" for n, fx, fy, f, cx, cy, c, b in rows)


def read_labels(path: str | Path) -> Labels:
    """One person's labels. Raises `TableError`."""
    name = Path(path).name
    header, rows = _read(path, ["session", "eye", "first", "last", "state"], ["U64", "U8", "i8", "i8", "U8"])
    if not header.get("labeler"):
        raise TableError(f"{name}: it begins with no line `# labeler: ...`")
    if header.get("saw_programs") not in ("yes", "no"):
        raise TableError(f"{name}: it begins with no line `# saw_programs: no` (or yes): whether the person saw what a program made of these images")
    spans = {}
    for (session, eye), some in _by_key(name, rows).items():
        some, where = np.sort(some, order="first"), f"{name}: session {session}, {eye} eye"
        for one in some:
            if str(one["state"]) not in STATES[1:]:
                raise TableError(f"{where}: state {str(one['state'])!r}: it is one of {', '.join(STATES[1:])}")
            if one["last"] < one["first"]:
                raise TableError(f"{where}: the label at image {one['first']} ends before it begins")
        over = np.flatnonzero(some["first"][1:] <= some["last"][:-1])
        if len(over):
            raise TableError(f"{where}: two labels for image {some['first'][over[0] + 1]}")
        spans[session, eye] = [Span(int(one["first"]), int(one["last"]), str(one["state"])) for one in some]
    return Labels(header["labeler"], header["saw_programs"] == "yes", spans, header)


def read_dots(path: str | Path) -> dict[str, list[Dot]]:
    """The dots by session. Raises `TableError`."""
    name = Path(path).name
    _, rows = _read(path, ["session", "x_deg", "y_deg", "first", "last"], ["U64", "f8", "f8", "i8", "i8"])
    out: dict[str, list[Dot]] = {}
    for one in np.sort(rows, order=["session", "first"]):
        dots = out.setdefault(str(one["session"]), [])
        if one["last"] < one["first"] or (dots and one["first"] <= dots[-1].last):
            raise TableError(f"{name}: session {one['session']}: the look at a dot at image {one['first']} ends before it begins, or begins before the last one's end")
        if not (abs(one["x_deg"]) < 90 and abs(one["y_deg"]) < 90):
            raise TableError(f"{name}: session {one['session']}: a dot at {one['x_deg']}, {one['y_deg']} degrees")
        dots.append(Dot(float(one["x_deg"]), float(one["y_deg"]), int(one["first"]), int(one["last"])))
    return out


# Ours, and the numbers of the images ----------------------------------------------------------------------------------------------


def our_table(recordings: list[tuple[str, str, str]]) -> Trace:
    """Ours, from the newest re-read of each recording (a name for the session, its `xeyes` folder, its storage folder). **Only images
    read again from the video:** what came from patches was never the same image to both programs."""
    tracks, rates, said = {}, set(), []
    for name, xeyes, storage in recordings:
        session, again = files.Session(Path(xeyes), files.open(xeyes).about), improved.open(storage)
        if wrong := again.check(session):
            raise TableError(f"{name}: its re-read is not whole, or not of this recording: {wrong[0]}")
        rates.add(float(session.about["rate_hz"]))
        said.append(f"{name} {again.about['number']} (settings {again.about['settings']['number']})")
        place = session.position()
        for eye in EYES:
            rows = again.rows
            at = np.flatnonzero(rows[f"{eye}_source"] == improved.Source.VIDEO)
            if (name, eye) in tracks:
                raise TableError(f"two recordings are called {name}")
            if not len(at):
                continue
            columns = {}
            for signal in ("fine", "coarse"):
                columns |= {signal: np.stack([rows[f"{eye}_{signal}_{axis}"][at] for axis in "xy"], 1), f"{signal}_usable": rows[f"{eye}_{signal}_mark"][at] == Mark.GOOD}
            tracks[name, eye] = Track(image=place[at], blink=rows[f"{eye}_fine_mark"][at] == Mark.BLINK, **columns)
    if len(rates) != 1:
        raise TableError(f"recordings at {sorted(rates)} images a second do not go in one table")
    header = {"filter": "none", "usable": "its own mark is good: docs/contracts/live-sample.md", "re-reads": ", ".join(said)}
    return Trace(f"wl-xeyes {__version__}", rates.pop(), header, tracks)


def image_numbers(recordings: list[tuple[str, str, str]]) -> list[str]:
    """`images.csv`: for each image of each eye's video, in the video's order, its number. -1 for one that belongs to no row: leave it out."""
    out = ["session,eye,place,image,file"]
    for name, xeyes, storage in recordings:
        session = files.open(xeyes)
        stored = Path(storage)
        root = stored.parents[len(Path(session.about["storage"]["path"]).parts) - 1]
        session = files.open(xeyes, root)
        if session.storage.resolve() != stored.resolve():
            raise TableError(f"{name}: {stored.name} is not where this recording's live.json has its video")
        rows, place = session.rows, session.position()
        for eye in Eye.LEFT, Eye.RIGHT:
            side, n = eye.name.lower(), 0
            came = np.flatnonzero(rows[f"{side}_came"])
            keys = files._known_by(rows["pulse"], rows[f"{side}_camera_ns"], rows[f"{side}_arrived_ns"])[came]
            known = dict(zip(map(tuple, keys.tolist()), place[came].tolist(), strict=True))
            for file in session.video_files(eye):
                headers = file.looked.headers
                for key in map(tuple, files._known_by(headers["pulse"], headers["camera_ns"], headers["arrived_ns"]).tolist()):
                    out.append(f"{name},{side},{n},{known.get(key, -1)},{file.path.name}")
                    n += 1
    return out


# The measures ----------------------------------------------------------------------------------------------------------------------

BAND_HZ = (200.0, 250.0)  #: above what an eye does, and below half of 500/s, which every trace here has
PIECE_S = 0.128


def _spectrum(pieces: np.ndarray, rate_hz: float) -> np.ndarray:
    """Power per Hz of each piece (the last axis is time), a straight line taken out: as much at 1000/s as at 500/s."""
    n = pieces.shape[-1]
    t = np.arange(n) - (n - 1) / 2
    flat = pieces - pieces.mean(-1, keepdims=True)
    flat = flat - (flat @ t)[..., None] * (t / (t @ t))
    window = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(n) / n)
    return np.abs(np.fft.rfft(flat * window)) ** 2 / (rate_hz * (window @ window))


def _in_band(rate_hz: float, n: int) -> np.ndarray:
    """The weight of each frequency: those of the band alike, and its upper end, of which half lies past it, half."""
    if rate_hz < 2 * BAND_HZ[1]:
        raise ValueError(f"{rate_hz:g} images a second: noise from 200 to 250 Hz needs at least 500")
    f = np.fft.rfftfreq(n, 1 / rate_hz)
    weight = ((f >= BAND_HZ[0]) & (f <= BAND_HZ[1])).astype(float)
    weight[np.isclose(f, BAND_HZ[1])] = 0.5
    return weight / weight.sum()


def _as_noise(density: np.ndarray) -> np.ndarray:
    """What a trace of that power per Hz jitters by from image to image, RMS, at 500 images a second: the number Ressmeyer 2026 gives."""
    return np.sqrt(density * 2 * BAND_HZ[1])


def _pieces(rate_hz: float) -> tuple[int, int]:
    n = round(PIECE_S * rate_hz)
    return n, n // 2


def frame_noise(x: np.ndarray, rate_hz: float) -> float:
    """The noise of one unbroken trace from image to image, RMS, in its own unit, **as 500 images a second would show it**, whatever `rate_hz`:
    from its power between 200 and 250 Hz, where an eye does nothing. Half of 0.39 and 0.44 arcmin is not better, it is another bandwidth."""
    n, step = _pieces(rate_hz)
    weight = _in_band(rate_hz, n)
    return float(_as_noise((_spectrum(np.lib.stride_tricks.sliding_window_view(x, n)[::step], rate_hz) @ weight).mean()))


def joined_from(fine: np.ndarray, coarse: np.ndarray, rate_hz: float, back_s: float = 0.050) -> np.ndarray:
    """Which signal wl-xcon would use for each image pulse, by `docs/contracts/joining.md`: 1 fine, 2 coarse, 0 neither. `join.Joiner` without the numbers."""
    out = np.where(coarse, 2, 0).astype(np.uint8)
    waits, bridges = math.ceil(back_s * rate_hz - 1e-6), math.floor(back_s * rate_hz + 1e-6)
    seen = np.r_[0, np.cumsum(coarse)]
    edges = np.flatnonzero(np.diff(np.r_[False, fine, False]))
    on, last, end = True, None, 0
    for a, b in zip(edges[::2].tolist(), edges[1::2].tolist(), strict=True):
        if seen[a] > seen[end] or (last is not None and a - last > bridges):
            on = False
        start = a if on else a + waits
        on = start < b
        if on:
            out[start:b], last = 1, b - 1
        end = b
    return out


def _runs(is_: np.ndarray) -> np.ndarray:
    """First and one past the last of each run of true."""
    return np.flatnonzero(np.diff(np.r_[False, is_, False])).reshape(-1, 2)


def _moves(gaze: np.ndarray, rate_hz: float, steady: np.ndarray) -> np.ndarray:
    """Where the eye makes a movement, however small, and 10 ms around it: faster than 6 times its usual speed for 6 ms, as Engbert and Kliegl (2003) find
    them. `gaze` is the mean of both programs', so neither decides; `steady` says where its usual speed is taken."""
    h = max(1, round(0.004 * rate_hz))
    total = np.cumsum(np.vstack([np.zeros(2), np.nan_to_num(gaze)]), 0)
    speed = np.zeros_like(gaze)
    n = np.arange(h, len(gaze) - h)
    speed[n] = (total[n + h + 1] - total[n + 1] - total[n] + total[n - h]) / h * rate_hz / (h + 1)
    known = np.cumsum(np.r_[0, np.isnan(gaze[:, 0])])
    valid = np.zeros(len(gaze), dtype=bool)
    valid[n] = known[n + h + 1] == known[n - h]
    usual = speed[valid & steady]
    if not len(usual):
        return np.zeros(len(gaze), dtype=bool)
    spread = np.sqrt(np.maximum(np.median(usual**2, 0) - np.median(usual, 0) ** 2, 1e-12))
    fast = valid & (((speed / (6 * spread)) ** 2).sum(1) > 1)
    out = np.zeros(len(gaze), dtype=bool)
    around = round(0.010 * rate_hz)
    for a, b in _runs(fast):
        if b - a >= max(1, round(0.006 * rate_hz)):
            out[max(0, a - around) : b + around] = True
    return out


# One eye in one session, both programs on one line of images ----------------------------------------------------------------------------


def _on_grid(track: Track, first: int, length: int) -> dict[str, np.ndarray]:
    at = track.image - first
    out = {"fine": np.full((length, 2), np.nan), "have": np.zeros(length, dtype=bool)}
    out["fine"][at], out["have"][at] = track.fine, True
    for name in ("fine_usable", "coarse_usable", "blink"):
        out[name] = np.zeros(length, dtype=bool)
        out[name][at] = getattr(track, name)
    return out


class _Part:
    """One eye in one session. Every array has one place for each image pulse from the first to the last that either program has."""

    def __init__(self, session: str, eye: str, ours: Track, theirs: Track, labels: list[Labels], dots: list[Dot], rate_hz: float, limits: Limits):
        self.session, self.rate = session, rate_hz
        first, last = (int(pick(getattr(t, "image")[k] for t in (ours, theirs))) for pick, k in ((min, 0), (max, -1)))
        length = last - first + 1
        self.ours, self.theirs = _on_grid(ours, first, length), _on_grid(theirs, first, length)
        self.both = self.ours["have"] & self.theirs["have"]
        matched = np.flatnonzero(self.both)
        self.minutes = (matched[-1] - matched[0] + 1) / rate_hz / 60 if len(matched) else 0.0
        self.labels, self.labels_outside = [], 0
        for one in labels:
            state = np.zeros(length, dtype=np.uint8)
            for span in one.spans.get((session, eye), []):
                a, b = max(0, span.first - first), min(length, span.last + 1 - first)
                state[a : max(a, b)] = STATES.index(span.state)
                self.labels_outside += span.last + 1 - span.first - max(0, b - a)
            self.labels.append(state)
        self.covered = np.any([state > OPEN for state in self.labels], 0) if labels else np.zeros(length, dtype=bool)

        # Looks at the dots.
        self.places = sorted({(d.x_deg, d.y_deg) for d in dots})
        self.look = np.full(length, -1, dtype=np.int32)
        self.looks = []  # the dot of each look, by its place in `places`, and its images
        for d in dots:
            a, b = max(0, d.first - first), min(length, d.last + 1 - first)
            if a < b:
                self.look[a:b] = len(self.looks)
                self.looks.append((self.places.index((d.x_deg, d.y_deg)), a, b))
        self.map, self.map_wrong = self._map(limits)

    def _middles(self, values: np.ndarray, use: np.ndarray) -> np.ndarray:
        """The middle value in each look at a dot; NaN where fewer than 50 ms are to be used."""
        out = np.full((len(self.looks), 2), np.nan)
        for n, (_, a, b) in enumerate(self.looks):
            some = values[a:b][use[a:b]]
            if len(some) >= 0.05 * self.rate:
                out[n] = np.median(some, 0)
        return out

    def _map(self, limits: Limits) -> tuple[np.ndarray | None, str]:
        """From pixels to degrees: the flat map that best puts **OpenIris's** middle at each dot on that dot. The same one for both programs, so a
        difference in pixels is a difference in degrees, and no map can hide it."""
        middles = self._middles(self.theirs["fine"], self.theirs["fine_usable"] & ~self.covered)
        which = np.array([dot for dot, _, _ in self.looks], dtype=int)
        there = [k for k in range(len(self.places)) if np.isfinite(middles[which == k, 0]).any()] if len(self.looks) else []
        if len(there) < 3:
            return None, f"session {self.session}: OpenIris’s numbers are usable at {len(there)} dots, and a map to degrees takes 3 at least"
        at = np.array([np.nanmedian(middles[which == k], 0) for k in there])
        to = np.array([self.places[k] for k in there])
        table = np.c_[at - at.mean(0), np.ones(len(at))]
        answer, _, rank, size = np.linalg.lstsq(table, to, rcond=None)
        if rank < 3 or size[0] > 1e6 * size[-1] or abs(np.linalg.det(answer[:2])) < 1e-9:
            return None, f"session {self.session}: the dots lie on one line"
        answer[2] -= at.mean(0) @ answer[:2]
        miss = float(np.sqrt(((table @ np.r_[answer[:2], [answer[2] + at.mean(0) @ answer[:2]]] - to) ** 2).sum(1).mean()))
        if miss > limits.map_miss_deg:
            return None, f"session {self.session}: OpenIris’s numbers do not fit the dots: they miss them by {miss:.1f}°"
        return answer, ""

    def degrees(self, fine: np.ndarray) -> np.ndarray:
        return fine @ self.map[:2] + self.map[2]

    def ours_in_their_scale(self) -> np.ndarray | None:
        """Our numbers as OpenIris would have scaled them, by a flat map between the two over the looks at the dots; None where there are too few. Only for
        noise: a program whose numbers are 5% too small jitters 5% less, and is no better for it."""
        use = self.ours["fine_usable"] & self.theirs["fine_usable"] & ~self.covered
        ours, theirs = (self._middles(side["fine"], use) for side in (self.ours, self.theirs))
        seen = np.isfinite(ours[:, 0])
        if not seen.any():
            return None
        middle = ours[seen].mean(0)
        answer, _, rank, size = np.linalg.lstsq(np.c_[ours[seen] - middle, np.ones(int(seen.sum()))], theirs[seen], rcond=None)
        if rank < 3 or abs(np.linalg.det(answer[:2])) < 1e-9:
            return None
        return (self.ours["fine"] - middle) @ answer[:2] + answer[2]

    def near(self, limits: Limits) -> np.ndarray:
        """Whether gaze is near straight ahead. The place is the mean of both programs' in that tenth of a second; where neither has one, that of the nearest
        tenth that has. So no program can take an image out of the count by not having it."""
        size = max(1, round(self.rate / 10))
        starts = np.arange(0, len(self.both), size)
        total, count = np.zeros((len(starts), 2)), np.zeros(len(starts))
        for side in (self.ours, self.theirs):
            use = side["fine_usable"]
            total += np.add.reduceat(np.where(use[:, None], self.degrees(side["fine"]), 0), starts)
            count += np.add.reduceat(use, starts)
        known = np.flatnonzero(count)
        if not len(known):
            return np.zeros(len(self.both), dtype=bool)
        right = np.clip(np.searchsorted(known, np.arange(len(starts))), 0, len(known) - 1)
        left = np.maximum(right - 1, 0)
        nearest = np.where(np.abs(known[left] - np.arange(len(starts))) <= np.abs(known[right] - np.arange(len(starts))), known[left], known[right])
        away = np.hypot(*(total[nearest] / count[nearest][:, None]).T)
        return np.repeat(away <= limits.within_deg, size)[: len(self.both)]

    def slipped(self) -> tuple[int, str]:
        """By how many images the two are apart in any one minute, up to half a second, and what is wrong; by how both see the eye move."""
        usable = [s["fine_usable"][2:] & s["fine_usable"][:-2] for s in (self.ours, self.theirs)]
        ours, theirs = (np.where(u[:, None], np.nan_to_num(s["fine"][2:] - s["fine"][:-2]), 0) for u, s in zip(usable, (self.ours, self.theirs), strict=True))
        size, reach, apart, minutes, unlike = round(60 * self.rate), round(0.5 * self.rate), 0, 0, 0
        for a in range(0, max(1, len(ours) - size // 2), size):
            o, t = ours[a : a + size], theirs[a : a + size]
            if (usable[0] & usable[1])[a : a + size].mean() < 0.25:
                continue
            room = 2 ** math.ceil(math.log2(len(o) + reach))
            match = np.fft.irfft((np.conj(np.fft.rfft(o, room, 0)) * np.fft.rfft(t, room, 0)).sum(1), room) / (math.sqrt((o**2).sum() * (t**2).sum()) or 1)
            match = np.r_[match[-reach:], match[: reach + 1]]
            best = int(np.argmax(np.abs(match)))
            minutes += 1
            unlike += abs(match[best]) < 0.3
            if abs(match[best]) >= 0.3 and best != reach and not apart:
                apart = best - reach
        if apart:
            return apart, f"session {self.session}: the two are {abs(apart)} image{'s' * (abs(apart) != 1)} apart: their image numbers do not mean the same images"
        if not minutes or unlike > minutes / 10:
            return 0, f"session {self.session}: the two traces do not move together in {unlike} of {minutes} minutes"
        return 0, ""


# The four tests ----------------------------------------------------------------------------------------------------------------------------

DRAWS = 1000  #: for each 95% range (Efron 1979): the looks at the dots are drawn again this often, as each look is one piece of evidence


def _percent(part: float, of: float) -> float:
    return 100 * part / of if of else math.nan


def _signed(value: float) -> str:
    """Two decimals and its sign, and none for nothing."""
    said = f"{value:+.2f}"
    return said if float(said) else "0.00"


def _eye_result(verdict: str, why: list[str], numbers: dict, left_out: list[dict] | None = None, **more) -> dict:
    return {"verdict": verdict, "why": why, "numbers": numbers, "left_out": left_out or [], **more}


def _noise(parts: list[_Part], headers: list[dict], limits: Limits) -> dict:
    """1. Both traces in the same degrees, the same pieces of 0.128 s of steady gaze, the same band."""
    short, powers, weights, counted, spectra, left = [], [], [], [], [], {}
    rate = parts[0].rate
    for which, header in zip(("ours", "theirs"), headers, strict=True):
        if header.get("filter", "").strip().lower() != "none":
            short.append(f"{which} went through a filter ({header.get('filter') or 'not said which'}), and a smoothed trace is quieter for nothing")
    if rate < 2 * BAND_HZ[1]:
        short.append(f"{rate:g} images a second: noise above 200 Hz needs at least 500")
    for p in parts:
        if p.map is None:
            short.append(p.map_wrong)
            continue
        if rate < 2 * BAND_HZ[1]:
            continue
        scaled = p.ours_in_their_scale()
        if scaled is None:
            short.append(f"session {p.session}: both are usable at too few dots to bring their numbers to one scale")
            continue
        n, step = _pieces(rate)
        o, t = p.degrees(scaled), p.degrees(p.theirs["fine"])
        at_dot, left_now = p.look >= 0, p.look >= 0
        usable = p.ours["fine_usable"] & p.theirs["fine_usable"]
        moves = _moves(np.where(usable[:, None], (o + t) / 2, np.nan), rate, at_dot & usable)
        for why, out in (("a person saw a lid over the pupil, or could not tell", p.covered), ("theirs is not usable", ~p.theirs["fine_usable"]),
                         ("ours is not usable", ~p.ours["fine_usable"]), ("the eye made a small movement", moves)):
            left[why] = left.get(why, 0) + float((left_now & out).sum() / rate)
            left_now = left_now & ~out
        of = at_dot & ~p.covered & p.theirs["fine_usable"]
        share = _percent(float((of & p.ours["fine_usable"]).sum()), float(of.sum()))
        if not share >= limits.fixation_share:
            short.append(f"session {p.session}: ours is usable in {share:.0f}% of the fixation time in which theirs is, and the rest may be the hard part")
        bad = np.cumsum(np.r_[0, ~left_now])
        starts = np.arange(0, len(left_now) - n + 1, step)
        starts = starts[(bad[starts + n] == bad[starts]) & (p.look[starts] == p.look[starts + n - 1])]
        used = np.zeros(len(left_now), dtype=bool)
        used[(starts[:, None] + np.arange(n)).ravel()] = True
        seconds = float(used.sum() / rate)
        left["no unbroken 0.128 s is left"] = left.get("no unbroken 0.128 s is left", 0) + float((left_now & ~used).sum() / rate)
        if seconds < limits.noise_seconds:
            short.append(f"session {p.session}: {seconds:.0f} s of steady gaze, and {limits.noise_seconds:g} are needed")
        if not len(starts):
            continue
        density = np.stack([_spectrum(np.lib.stride_tricks.sliding_window_view(x * 60, n, 0)[starts], rate) for x in (o, t)], 1)  # piece, program, axis, Hz
        band = density @ _in_band(rate, n)
        look = p.look[starts]
        of_look = np.zeros((len(p.looks), 2, 2))
        np.add.at(of_look, look, band)
        count = np.bincount(look, minlength=len(p.looks))
        powers.append(of_look[count > 0]), weights.append(count[count > 0]), counted.append({"session": p.session, "seconds": seconds, "looks": int((count > 0).sum())})
        spectra.append(density.sum(0))
    left_out = [{"why": why, "seconds": seconds} for why, seconds in left.items()]
    if not powers:
        return _eye_result(NOT_ENOUGH, short or ["no steady gaze on any dot"], {}, left_out)
    power, weight = np.concatenate(powers), np.concatenate(weights)
    ours, theirs = _as_noise(power.sum(0) / weight.sum())
    draws = np.random.default_rng(1).multinomial(len(power), np.full(len(power), 1 / len(power)), DRAWS) @ power.reshape(len(power), 4)
    ratio, ranges = ours / theirs, np.percentile(np.sqrt(draws[:, :2] / draws[:, 2:]), (2.5, 97.5), 0)
    numbers = {"ours_arcmin": ours.tolist(), "theirs_arcmin": theirs.tolist(), "ratio": ratio.tolist(), "ratio_range": ranges.T.tolist(), "sessions": counted,
               "seconds": sum(one["seconds"] for one in counted), "looks": len(power)}
    if max(ours.max(), theirs.max()) > limits.noise_worst_arcmin:
        short.append(f"both jitter too much to learn from: {max(ours.max(), theirs.max()):.2f}′, and above {limits.noise_worst_arcmin:g}′ equal noise shows nothing")
    over = np.round(ratio, 2) > limits.noise_ratio
    why = [f"{axis}: ours {a:.2f}′, OpenIris’s {b:.2f}′: {r:.2f} times (95% sure: {low:.2f} to {high:.2f}){': too much' * int(more)}"
           for axis, a, b, r, low, high, more in zip(("sideways", "up and down"), ours, theirs, ratio, *ranges, over, strict=True)]
    if short:
        verdict = NOT_ENOUGH
    elif (over & (ranges[0] > limits.noise_ratio)).any():
        verdict = FAIL
    elif over.any() or (ranges[1] > limits.noise_spread).any():
        verdict, short = NOT_ENOUGH, ["the two are too close for this much data to tell"]
    else:
        verdict = PASS
    n, _ = _pieces(rate)
    total = np.sum(spectra, 0).mean(1) / weight.sum()
    figure = {"hz": np.fft.rfftfreq(n, 1 / rate)[1:].tolist(), "ours": np.sqrt(total[0, 1:]).tolist(), "theirs": np.sqrt(total[1, 1:]).tolist()}
    return _eye_result(verdict, short + why, numbers, left_out, spectrum=figure)


def _slope(x: np.ndarray, y: np.ndarray) -> np.ndarray:
    """The middle of the slopes between every two dots at least 2° apart in `x` (Theil and Sen): one bad dot does not move it. The last axis is dots."""
    a, b = np.triu_indices(x.shape[-1], 1)
    across = x[..., b] - x[..., a]
    return np.nanmedian(np.where(np.abs(across) >= 2, (y[..., b] - y[..., a]) / np.where(across == 0, np.nan, across), np.nan), -1)


def _at(place: tuple[float, float]) -> str:
    return f"the dot at {place[0]:g}, {place[1]:g}°"


def _place(parts: list[_Part], limits: Limits) -> dict:
    """2. Our place less theirs on the same images, at each dot of each session; then scale and what is left of it."""
    short, close, failed, dots, scales, figure, left = [], [], [], 0, [], [], {}
    worst = (-1.0, "")
    for p in parts:
        if p.map is None:
            short.append(p.map_wrong)
            continue
        use = p.ours["fine_usable"] & p.theirs["fine_usable"] & ~p.covered
        at_dot = p.look >= 0
        for why, out in (("a person saw a lid over the pupil, or could not tell", p.covered), ("not usable in both", ~p.covered & ~use)):
            left[why] = left.get(why, 0) + float((at_dot & out).sum() / p.rate)
        apart = p._middles((p.ours["fine"] - p.theirs["fine"]) @ p.map[:2] * 60, use)
        there = p._middles(p.degrees(p.theirs["fine"]), use)
        which = np.array([dot for dot, _, _ in p.looks], dtype=int)
        looks = np.maximum.accumulate(p.look)  # only where `at_dot`
        of_dot = np.where(at_dot, which[np.maximum(looks, 0)] if len(which) else 0, -1)
        judged, rng = [], np.random.default_rng(2)
        for k, place in enumerate(p.places):
            here = of_dot == k
            seconds = float((here & use).sum() / p.rate)
            seen = np.flatnonzero((which == k) & np.isfinite(apart[:, 0]))
            share = _percent(float((here & use).sum()), float((here & ~p.covered & p.theirs["fine_usable"]).sum()))
            if seconds < limits.dot_seconds or len(seen) < limits.dot_visits:
                short.append(f"session {p.session}: {_at(place)} has {seconds:.1f} s in {len(seen)} looks that both can use; {limits.dot_seconds:g} s in {limits.dot_visits} are needed")
            elif share < limits.fixation_share:
                short.append(f"session {p.session}: at {_at(place)} ours is usable in {share:.0f}% of the images in which theirs is, and the rest may lie elsewhere")
            else:
                judged.append((place, seen, seconds))
        spread = np.ptp(np.array([place for place, _, _ in judged]), 0) if judged else np.zeros(2)
        if len(judged) < limits.dots or (spread < 4).any():
            short.append(f"session {p.session}: {len(judged)} dots can be judged, {spread[0]:g}° wide and {spread[1]:g}° high; {limits.dots} are needed, over 4° each way")
            continue
        dots += len(judged)
        # (draw, dot, axis), the first draw being the looks as they are.
        offs, ats = np.empty((DRAWS + 1, len(judged), 2)), np.empty((len(judged), 2))
        for n, (_, seen, _) in enumerate(judged):
            offs[0, n], ats[n] = np.median(apart[seen], 0), np.median(there[seen], 0)
            offs[1:, n] = np.median(apart[seen][rng.integers(0, len(seen), (DRAWS, len(seen)))], 1)
        scale = np.stack([_slope(ats[:, axis], offs[..., axis]) for axis in (0, 1)], 1)  # arcmin a degree
        rest = np.hypot(*np.moveaxis(offs - scale[:, None, :] * ats, 2, 0))
        percent = scale / 60 * 100
        (low, high), (near, far) = (np.percentile(v[1:], (2.5, 97.5), 0) for v in (percent, rest))
        for axis, name in enumerate(("sideways", "up and down")):
            one = percent[0, axis]
            scales.append({"session": p.session, "axis": name, "percent": float(one), "range": [float(low[axis]), float(high[axis])]})
            if abs(one) > limits.scale_percent and min(abs(low[axis]), abs(high[axis])) > limits.scale_percent:
                failed.append(f"session {p.session}: {name}, our scale is {_signed(one)}% off")
                if one < -100:
                    failed.append(f"session {p.session}: {name}, the two are mirrored: one of the tables has that axis the other way round")
            elif max(abs(one), abs(low[axis]), abs(high[axis])) > limits.scale_percent:
                close.append(f"session {p.session}: {name}, our scale is {_signed(one)}% off, between {_signed(low[axis])} and {_signed(high[axis])}: too close to tell")
        for n, (place, _, seconds) in enumerate(judged):
            off = float(rest[0, n])
            worst = max(worst, (off, f"{_at(place)} in session {p.session}"))
            figure.append({"session": p.session, "dot": place, "seconds": seconds, "raw_arcmin": offs[0, n].tolist(), "left_arcmin": (offs[0, n] - scale[0] * ats[n]).tolist(),
                           "off_arcmin": off, "range": [float(near[n]), float(far[n])]})
            if off > limits.offset_arcmin and near[n] > limits.offset_arcmin:
                failed.append(f"session {p.session}: {off:.2f}′ apart at {_at(place)}")
            elif max(off, far[n]) > limits.offset_arcmin:
                close.append(f"session {p.session}: {off:.2f}′ apart at {_at(place)}, between {near[n]:.2f} and {far[n]:.2f}: too close to tell")
    left_out = [{"why": why, "seconds": seconds} for why, seconds in left.items()]
    numbers = {"dots": dots, "scales": scales, "seconds": sum(one["seconds"] for one in figure)}
    if figure:
        by_axis = [max((s["percent"] for s in scales if s["axis"] == name), key=abs) for name in ("sideways", "up and down")]
        numbers |= {"worst_offset_arcmin": worst[0], "worst_at": worst[1], "scale_percent": by_axis}
        why = [f"the largest difference is {worst[0]:.2f}′, at {worst[1]}, of {len(figure)} dots judged",
               f"our scale differs by {_signed(by_axis[0])}% sideways and {_signed(by_axis[1])}% up and down where it differs most"]
    else:
        why = []
    verdict = NOT_ENOUGH if short else FAIL if failed else NOT_ENOUGH if close else PASS
    return _eye_result(verdict, short + failed + close + why, numbers, left_out, dots=figure)


def _both_and_each(masks: list[np.ndarray]) -> list[tuple[str, int]]:
    return [("where both people agree", -1)] * (len(masks) == 2) + [(f"by person {n + 1} alone", n) for n in range(len(masks))]


def _three_ways(answers: list[tuple[str, dict]]) -> tuple[str, list[str]]:
    """One answer from the labels both agree on and from each person's alone: no pass rests on what one of them saw."""
    verdicts = [one["verdict"] for _, one in answers]
    first = answers[0][1]
    if all(v == PASS for v in verdicts):
        return PASS, first["why"]
    if verdicts[0] == FAIL and FAIL in verdicts[1:]:
        return FAIL, first["why"]
    if verdicts[0] == NOT_ENOUGH:
        return NOT_ENOUGH, first["why"]
    others = [f"{name}: {one['verdict']}. {one['why'][0]}" for name, one in answers[1:] if one["verdict"] != verdicts[0]]
    return NOT_ENOUGH, [f"where both people agree it is a {verdicts[0]}, and it depends on which of them one believes", *others, *first["why"]]


def _labels_wrong(labels: list[Labels]) -> list[str]:
    out = []
    if len(labels) != 2:
        out.append(f"labels of {'one person' if len(labels) == 1 else f'{len(labels)} people'}, and two are needed")
    elif labels[0].labeler == labels[1].labeler:
        out.append("both files of labels are by the same person")
    elif labels[0].spans == labels[1].spans:
        out.append("both people's labels are the same to the image, which two people's never are: one is a copy")
    out += [f"person {n} saw what a program made of these images" for n, one in enumerate(labels, 1) if one.saw_programs]
    return out


def _labels_short(parts: list[_Part], limits: Limits) -> list[str]:
    """What is wrong with how much was labeled, and how surely."""
    out = [f"session {p.session}: not labeled by both people" for p in parts if not all((one != 0).any() for one in p.labels)]
    for n in range(len(parts[0].labels)):
        labeled, unclear = (sum(int(((p.labels[n] != 0) if any_ else (p.labels[n] == UNCLEAR)).sum()) for p in parts) for any_ in (True, False))
        if _percent(unclear, labeled) > limits.unclear_percent:
            out.append(f"person {n + 1} calls {_percent(unclear, labeled):.1f}% of the images unclear, and those may be the hard ones")
    return out


def _is(p: _Part, whom: int, state: int) -> np.ndarray:
    """The images in that state by one person's labels, or (-1) by both's."""
    if whom >= 0:
        return p.labels[whom] == state
    return np.all([one == state for one in p.labels], 0)


def _usable(parts: list[_Part], limits: Limits) -> dict:
    """3. Of the images with an open eye near straight ahead, how many each can use. What ours has not, it could not use."""
    short = [p.map_wrong for p in parts if p.map is None] + _labels_short(parts, limits)
    near = [p.near(limits) if p.map is not None else np.zeros(len(p.both), dtype=bool) for p in parts]

    def answer(whom: int) -> dict:
        n = dict.fromkeys(("open", "ours", "theirs", "neither", "theirs_has_not", "ours_has_not", "far"), 0)
        each = []
        for p, inside in zip(parts, near, strict=True):
            is_open = _is(p, whom, OPEN) & (p.ours["have"] | p.theirs["have"])
            here = is_open & inside
            o, t = here & p.ours["fine_usable"], here & p.theirs["fine_usable"]
            now = {"open": here, "ours": o, "theirs": t, "neither": here & ~o & ~t, "theirs_has_not": here & ~p.theirs["have"], "ours_has_not": here & ~p.ours["have"], "far": is_open & ~inside}
            for name, mask in now.items():
                n[name] += int(mask.sum())
            each.append({"session": p.session, "open": int(here.sum()), "ours_percent": _percent(int(o.sum()), int(here.sum())), "theirs_percent": _percent(int(t.sum()), int(here.sum()))})
        minutes = n["open"] / parts[0].rate / 60
        ours, theirs, lost = (_percent(n[name], n["open"]) for name in ("ours", "theirs", "neither"))
        numbers = {"open_images": n["open"], "minutes": minutes, "ours_percent": ours, "theirs_percent": theirs, "difference_points": ours - theirs, "lost_by_both_percent": lost,
                   "theirs_has_not": n["theirs_has_not"], "farther_out": n["far"], "ours_has_not": n["ours_has_not"], "sessions": each}
        why = [f"ours {ours:.2f}%, OpenIris’s {theirs:.2f}% of {minutes:.1f} minutes with the eye open, within {limits.within_deg:g}° of straight ahead"]
        if minutes < limits.open_minutes:
            return {"verdict": NOT_ENOUGH, "why": [f"{minutes:.1f} minutes are labeled open there, and {limits.open_minutes:g} are needed", *why], "numbers": numbers}
        if lost > limits.lost_by_both_percent:
            return {"verdict": NOT_ENOUGH, "why": [f"both lose {lost:.1f}% of the open images together: being as good as the other shows nothing then", *why], "numbers": numbers}
        if n["ours"] < n["theirs"]:
            return {"verdict": FAIL, "why": why, "numbers": numbers}
        if n["ours"] < n["theirs"] + n["theirs_has_not"]:
            return {"verdict": NOT_ENOUGH, "why": [f"OpenIris’s table has not {n['theirs_has_not']} of these images, and it would depend on them", *why], "numbers": numbers}
        return {"verdict": PASS, "why": why, "numbers": numbers}

    answers = [(name, answer(whom)) for name, whom in _both_and_each(parts[0].labels)]
    verdict, why = _three_ways(answers)
    return _eye_result(NOT_ENOUGH if short else verdict, short + why, answers[0][1]["numbers"], ways=[{"labels": name, **one} for name, one in answers])


def _blink_runs(p: _Part, whom: int) -> tuple[list[tuple[int, int]], int]:
    """First and one past the last image of each blink, and how many were seen by one person only. A blink is a run of images that are not open with a
    covered pupil in it. Where both are asked, one counts if each saw one there, from the earlier beginning to the later end."""
    def of(state: np.ndarray) -> list[tuple[int, int]]:
        closed = np.cumsum(np.r_[0, state == CLOSED])
        return [(int(a), int(b)) for a, b in _runs((state == MOVING) | (state == CLOSED)) if closed[b] > closed[a]]

    if whom >= 0:
        return of(p.labels[whom]), 0
    if len(p.labels) != 2:
        return [], 0
    one, other = (of(state) for state in p.labels)
    agreed, alone, k = [], 0, 0
    used = set()
    for a, b in one:
        while k < len(other) and other[k][1] <= a:
            k += 1
        hit = [n for n in range(k, len(other)) if other[n][0] < b] if k < len(other) and other[k][0] < b else []
        if hit:
            used.update(hit)
            agreed.append((min(a, other[hit[0]][0]), max(b, other[hit[-1]][1])))
        else:
            alone += 1
    return agreed, alone + len(other) - len(used)


def _blinks(parts: list[_Part], limits: Limits) -> dict:
    """4. The blinks two people saw, the images with the pupil covered, and the blinks nobody saw."""
    short = _labels_short(parts, limits)

    def answer(whom: int) -> dict:
        n = dict.fromkeys(("blinks", "caught", "one_only", "closed", "called_good", "theirs_called_good", "moving", "moving_good", "open", "false", "half"), 0)
        missed = []
        for p in parts:
            runs, alone = _blink_runs(p, whom)
            ours = np.cumsum(np.r_[0, p.ours["blink"]])
            good = [side["fine_usable"] | side["coarse_usable"] for side in (p.ours, p.theirs)]
            caught = [ours[b] > ours[a] for a, b in runs]
            missed += [{"session": p.session, "image": a} for (a, _), one in zip(runs, caught, strict=True) if not one]
            closed, moving, is_open = (_is(p, whom, state) for state in (CLOSED, MOVING, OPEN))
            covered = np.any([one > OPEN for one in p.labels], 0) if whom < 0 else p.labels[whom] > OPEN
            lid = np.cumsum(np.r_[0, covered])
            seen = np.cumsum(np.r_[0, is_open])
            joined = _joined_runs(_runs(p.ours["blink"]), round(0.050 * p.rate))
            n["blinks"] += len(runs)
            n["caught"] += int(sum(caught))
            n["one_only"] += alone
            n["closed"] += int(closed.sum())
            n["called_good"] += int((closed & good[0]).sum())
            n["theirs_called_good"] += int((closed & good[1]).sum())
            n["moving"] += int(moving.sum())
            n["moving_good"] += int((moving & good[0]).sum())
            n["open"] += int(is_open.sum())
            n["false"] += sum(1 for a, b in joined if lid[b] == lid[a] and seen[b] > seen[a])
            n["half"] += sum(1 for a, b in _runs(moving) if not any(x < b and a < y for x, y in runs)) if whom >= 0 else 0
        minutes = n["open"] / parts[0].rate / 60
        numbers = {"blinks": n["blinks"], "caught": n["caught"], "caught_percent": _percent(n["caught"], n["blinks"]), "missed": missed[:50], "blinks_of_one_only": n["one_only"],
                   "covered_images": n["closed"], "called_good_percent": _percent(n["called_good"], n["closed"]),
                   "theirs_called_good_percent": _percent(n["theirs_called_good"], n["closed"]), "moving_images": n["moving"],
                   "moving_called_good_percent": _percent(n["moving_good"], n["moving"]), "false_blinks": n["false"], "open_minutes": minutes,
                   "false_in_10_min": n["false"] / minutes * 10 if minutes else math.nan, "half_blinks": n["half"]}
        few = n["caught"] * 100 < limits.caught_percent * n["blinks"]
        good_too_often = n["called_good"] * 100 > limits.called_good_percent * n["closed"]
        many = n["false"] * 10 > limits.false_in_10_min * minutes
        why = [f"{n['caught']} of {n['blinks']} blinks caught{': too few' * few}",
               f"{numbers['called_good_percent']:.2f}% of {n['closed']:,} images with the pupil covered called good{': too many' * good_too_often}",
               f"{n['false']} blinks reported in {minutes:.1f} minutes of open eye that nobody saw{': too many' * many}"]
        less = []
        if n["blinks"] < limits.blinks:
            less.append(f"{n['blinks']} blinks, and {limits.blinks} are needed")
        if minutes < limits.open_minutes:
            less.append(f"{minutes:.1f} minutes are labeled open, and {limits.open_minutes:g} are needed")
        return {"verdict": NOT_ENOUGH if less else FAIL if few or good_too_often or many else PASS, "why": less + why, "numbers": numbers}

    answers = [(name, answer(whom)) for name, whom in _both_and_each(parts[0].labels)]
    verdict, why = _three_ways(answers)
    return _eye_result(NOT_ENOUGH if short else verdict, short + why, answers[0][1]["numbers"], ways=[{"labels": name, **one} for name, one in answers])


def _joined_runs(runs: np.ndarray, gap: int) -> list[tuple[int, int]]:
    """Runs less than `gap` apart are one: a mark that flickers is one false blink, not many."""
    out: list[list[int]] = []
    for a, b in runs.tolist():
        if out and a - out[-1][1] < gap:
            out[-1][1] = b
        else:
            out.append([a, b])
    return [(a, b) for a, b in out]


# The report ------------------------------------------------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Report:
    """`about` holds everything that the page shows, and `json` writes it."""

    about: dict

    def verdict(self, test: str, eye: str) -> str:
        return self.about["tests"][test]["eyes"][eye]["verdict"]

    def why(self, test: str, eye: str) -> list[str]:
        return self.about["tests"][test]["eyes"][eye]["why"]

    def json(self) -> str:
        return json.dumps(self.about, indent=1, ensure_ascii=False)

    def page(self) -> str:
        from wl_xgaze import comparepage

        return comparepage.page(self.about)

    def write(self, folder: str | Path) -> None:
        """`compare.json` and `compare.html`."""
        folder = Path(folder)
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "compare.json").write_text(self.json() + "\n", encoding="utf-8")
        (folder / "compare.html").write_text(self.page(), encoding="utf-8")


def _shared(eye: str, ours: Trace, theirs: Trace, parts: list[_Part], limits: Limits) -> tuple[list[str], dict]:
    """What stands against any answer at all for that eye, and how its images were matched."""
    out = []
    both = {session for session, its in ours.tracks if its == eye} & {session for session, its in theirs.tracks if its == eye}
    either = {session for session, its in [*ours.tracks, *theirs.tracks] if its == eye}
    if either - both:
        out.append(f"only one of the two has session {', '.join(sorted(either - both))}")
    if not parts:
        return [*out, f"no images of the {eye} eye in both tables"], {}
    if len(parts) < limits.sessions:
        out.append(f"{len(parts)} session{'s' * (len(parts) != 1)}, and {limits.sessions} are needed")
    counts = {"both": 0, "only_ours": 0, "only_theirs": 0, "neither": 0, "sessions": []}
    for p in parts:
        o, t = p.ours["have"], p.theirs["have"]
        now = {"both": int((o & t).sum()), "only_ours": int((o & ~t).sum()), "only_theirs": int((t & ~o).sum()), "neither": int((~o & ~t).sum())}
        for name, count in now.items():
            counts[name] += count
        apart, wrong = p.slipped()
        counts["sessions"].append({"session": p.session, "minutes": p.minutes, "images_apart": apart, **now})
        if p.minutes < limits.session_minutes - 1e-9:
            out.append(f"session {p.session} is {p.minutes:.1f} minutes long, and {limits.session_minutes:g} are needed")
        alone = _percent(now["only_ours"] + now["only_theirs"], sum(now.values()) - now["neither"])
        if alone > limits.one_only_percent:
            out.append(f"session {p.session}: {alone:.1f}% of the images are in only one of the two tables")
        if wrong:
            out.append(wrong)
        used = p.ours["fine_usable"] & p.theirs["fine_usable"]
        same = (p.ours["fine"] == p.theirs["fine"]).all(1) & used
        if _percent(int(same.sum()), int(used.sum())) > 1:
            out.append(f"session {p.session}: both tables hold the very same numbers: one is made from the other")
    return out, counts


def _label_counts(parts: list[_Part]) -> dict:
    """What the two people labeled, and where they differ."""
    if not parts or not parts[0].labels:
        return {}
    out = {"people": [{STATES[k]: sum(int((p.labels[n] == k).sum()) for p in parts) for k in range(1, 5)} for n in range(len(parts[0].labels))],
           "outside": sum(p.labels_outside for p in parts)}
    if len(parts[0].labels) == 2:
        both = [(p.labels[0] != 0) & (p.labels[1] != 0) for p in parts]
        differ = [b & (p.labels[0] != p.labels[1]) for b, p in zip(both, parts, strict=True)]
        shared = sum(int(b.sum()) for b in both)
        runs = [_blink_runs(p, -1) for p in parts]
        examples = [{"session": p.session, "image": int(a), "images": int(b - a)} for d, p in zip(differ, parts, strict=True) for a, b in _runs(d)]
        out |= {"both_labeled": shared, "by_one_only": sum(int(((p.labels[0] != 0) != (p.labels[1] != 0)).sum()) for p in parts), "disputed_images": sum(int(d.sum()) for d in differ),
                "blinks_of_both": sum(len(agreed) for agreed, _ in runs), "blinks_of_one_only": sum(alone for _, alone in runs),
                "longest_disputes": sorted(examples, key=lambda one: -one["images"])[:10]}
        out["disputed_percent"] = _percent(out["disputed_images"], shared)
    return out


def _coarse_share(parts: list[_Part], limits: Limits) -> dict:
    """Of the images with an open eye near straight ahead, what wl-xcon would take from each signal (pitfall P17)."""
    out = {}
    for name in ("ours", "theirs"):
        counts = np.zeros(3, dtype=int)
        for p in parts:
            side = getattr(p, name)
            here = _is(p, -1, OPEN) & p.near(limits) if p.map is not None and p.labels else np.zeros(len(p.both), dtype=bool)
            counts += np.bincount(joined_from(side["fine_usable"], side["coarse_usable"], p.rate)[here], minlength=3)
        total = int(counts.sum())
        out[name] = {"images": total, "percent_none": _percent(int(counts[0]), total), "percent_fine": _percent(int(counts[1]), total), "percent_coarse": _percent(int(counts[2]), total)}
    return out


def report(ours: Trace, theirs: Trace, hand_labels: list[Labels], dots: dict[str, list[Dot]], limits: Limits | None = None) -> Report:
    """The four tests, for each eye. Raises `TableError` for two tables that nobody could compare."""
    limits = limits or Limits()
    if ours.program == theirs.program:
        raise TableError(f"both tables are from {ours.program}: a program is not compared with itself")
    if ours.rate_hz != theirs.rate_hz:
        raise TableError(f"{ours.rate_hz} and {theirs.rate_hz} images a second: these are not the same images")
    labels = list(hand_labels)
    if not labels:
        raise TableError("no labels: only people say when an eye was open")
    labels_wrong = _labels_wrong(labels)
    about: dict = {
        "format": "xeyes-compare", "version": 0, "made": datetime.now(UTC).strftime("%Y-%m-%d %H:%M UTC"), "made_by": f"wl-xeyes {__version__}", "rate_hz": ours.rate_hz,
        "programs": {"ours": {"program": ours.program, **ours.header}, "theirs": {"program": theirs.program, **theirs.header}},
        "inputs": [{"is": what, "file": h["file"], "sha256": h["sha256"]} for what, h in
                   (("ours", ours.header), ("OpenIris’s", theirs.header), *((f"labels of person {n}", one.header) for n, one in enumerate(labels, 1))) if "file" in h],
        "limits": [{"name": f.name, "value": getattr(limits, f.name), **f.metadata} for f in dataclasses.fields(Limits)],
        "changed_limits": [{"name": f.name, "value": getattr(limits, f.name), "was": f.default, **f.metadata} for f in dataclasses.fields(Limits) if getattr(limits, f.name) != f.default],
        "tests": {name: {"asks": asks, "eyes": {}} for name, asks in TESTS.items()}, "matching": {}, "labels": {}, "coarse_share": {},
    }
    for eye in EYES:
        sessions = sorted({s for s, its in ours.tracks if its == eye} & {s for s, its in theirs.tracks if its == eye})
        parts = [_Part(s, eye, ours.tracks[s, eye], theirs.tracks[s, eye], labels, dots.get(s, []), ours.rate_hz, limits) for s in sessions]
        against, about["matching"][eye] = _shared(eye, ours, theirs, parts, limits)
        about["labels"][eye], about["coarse_share"][eye] = _label_counts(parts), _coarse_share(parts, limits) if parts else {}
        results = {
            "noise": lambda parts=parts: _noise(parts, [ours.header, theirs.header], limits),
            "place": lambda parts=parts: _place(parts, limits),
            "usable": lambda parts=parts: _usable(parts, limits),
            "blinks": lambda parts=parts: _blinks(parts, limits),
        }
        for name, result in results.items():
            one = result() if parts else _eye_result(NOT_ENOUGH, [], {})
            wrong = against + (labels_wrong if name in ("usable", "blinks") else [])
            if wrong:
                one = {**one, "verdict": NOT_ENOUGH, "why": wrong + one["why"], "would_be": one["verdict"]}
            about["tests"][name]["eyes"][eye] = one
    verdicts = [one["verdict"] for test in about["tests"].values() for one in test["eyes"].values()]
    about["verdict"] = FAIL if FAIL in verdicts else PASS if all(v == PASS for v in verdicts) else NOT_ENOUGH
    return Report(_plain(about))


def _plain(value):
    """Only what JSON has, and no number that is none."""
    if isinstance(value, dict):
        return {str(k): _plain(v) for k, v in value.items()}
    if isinstance(value, (list, tuple)):
        return [_plain(v) for v in value]
    if isinstance(value, np.generic):
        value = value.item()
    return None if isinstance(value, float) and not math.isfinite(value) else value


# From the command line ----------------------------------------------------------------------------------------------------------------------------


def _limits(given: list[str]) -> Limits:
    kinds, out = {f.name: type(f.default) for f in dataclasses.fields(Limits)}, {}
    for one in given:
        name, _, value = one.partition("=")
        if name not in kinds:
            raise TableError(f"--set {one}: no limit of that name. There are {', '.join(kinds)}")
        try:
            out[name] = kinds[name](value)
        except ValueError as e:
            raise TableError(f"--set {one}: not a number") from e
    return Limits(**out)


def main(args: list[str] | None = None) -> int:
    """0 if every test passed or the table was written, 1 for a report that is no pass, 2 for what cannot be done."""
    parser = argparse.ArgumentParser(prog="python -m wl_xgaze.compare", description="Ours against OpenIris: docs/contracts/comparing.md.")
    commands = parser.add_subparsers(dest="do", required=True)
    for name, says in (("images", "which image of the video has which number"), ("table", "our results as a table, from the newest re-read")):
        one = commands.add_parser(name, help=says)
        one.add_argument("--recording", nargs=3, action="append", required=True, metavar=("NAME", "XEYES", "STORAGE"), help="a name for the session, and the recording's two folders")
        one.add_argument("--out", required=True)
    one = commands.add_parser("report", help="the four tests")
    for name in ("ours", "theirs", "dots", "out"):
        one.add_argument(f"--{name}", required=True)
    one.add_argument("--labels", nargs="+", required=True, metavar="FILE", help="one file for each person")
    one.add_argument("--set", action="append", default=[], metavar="LIMIT=NUMBER", help="another limit than the design's; the report says so at its top")
    given = parser.parse_args(args)
    try:
        if given.do == "images":
            Path(given.out).write_text("\n".join(image_numbers(given.recording)) + "\n", encoding="utf-8")
            return 0
        if given.do == "table":
            write_table(our_table(given.recording), given.out)
            return 0
        out = report(read_table(given.ours), read_table(given.theirs), [read_labels(path) for path in given.labels], read_dots(given.dots), _limits(given.set))
        out.about["inputs"].append({"is": "dots", "file": Path(given.dots).name, "sha256": hashlib.sha256(Path(given.dots).read_bytes()).hexdigest()})
        out.write(given.out)
    except (TableError, files.FormatError) as e:
        print(f"nothing was written: {e}", file=sys.stderr)
        return 2
    print(f"{out.about['verdict']}: {Path(given.out) / 'compare.html'}")
    return 0 if out.about["verdict"] == PASS else 1


if __name__ == "__main__":
    sys.exit(main())
