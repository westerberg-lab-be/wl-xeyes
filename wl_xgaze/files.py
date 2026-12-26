"""Reads what a session left: `docs/contracts/xeyes-files.md` is the format, `include/xgaze/record.hpp` writes it.

    storage = "/where/the/storage/root/is/here"
    one = files.open("SESSION/xeyes/1", storage)                      # one recording
    good = one.rows[one.rows.left_fine_mark == Mark.GOOD]
    print("\\n".join(one.check()) or "whole")
    for one in files.recordings("SESSION/xeyes", storage): ...        # each of them, in order
    session = files.whole("SESSION/xeyes", storage)                   # or all as one
    print(session.gaps)                                               # and where it has nothing

The columns come from `live.json`, not from this file, and nothing here changes a recording. Video that `xgaze-copy` has packed
is read as if it were not; `storage` is then where the lab's storage is here."""

from __future__ import annotations

import json
import math
import re
import zlib
from collections.abc import Iterator
from dataclasses import dataclass
from datetime import datetime
from functools import cached_property
from pathlib import Path, PurePosixPath

import numpy as np

from wl_xgaze import packed, rawvideo
from wl_xgaze.live import Flag, Mark
from wl_xgaze.rawvideo import Eye, Record

FORMAT = "xeyes-files"
#: 0 until wl-xsavefile has agreed to the format (`docs/asks/wl-xpreproc.md`).
FORMAT_VERSION = 1
#: What two cameras on one trigger may differ by (`kTogetherNs`), and what a camera's clock may gain on this PC's in 1 s
#: (`ClockPair::kFastest` and `kWander`): for `Session.middles`.
TOGETHER_NS, FASTEST = 20_000, 520e-6
#: How long before the trust in the rig's clock ended no sample counts as promised (`docs/contracts/time-messages.md`).
DOUBTED_NS = 1_000_000_000

_IMAGE_HEADER_V1 = [
    ("magic", "S4"), ("version", "<u2"), ("eye", "u1"), ("barcode", "u1"), ("frame", "<u8"), ("pulse", "<u8"),
    ("camera_ns", "<i8"), ("exposure_ns", "<u4"), ("width", "<u2"), ("height", "<u2"), ("arrived_ns", "<i8"),
]
#: Version 2, which `Looked.headers` has whatever the file's: version 1's as raw video's contract reads them.
_IMAGE_HEADER = [
    *_IMAGE_HEADER_V1, ("bits", "u1"), ("pixel_format", "u1"), ("lines", "<u2"), ("lines_read", "<u2"), ("reserved", "<u2"),
    ("triggers", "<u8"), ("gain_mdb", "<i4"), ("more_reserved", "<u4"),
]
_IMAGE_HEADERS = {1: _IMAGE_HEADER_V1, 2: _IMAGE_HEADER}
PACKED = ".ximz"


class FormatError(ValueError):
    """Not a session of this format."""


@dataclass(frozen=True)
class Patch:
    """`pixels[0, 0]` is the image's pixel at column `at[0]`, row `at[1]`."""

    at: tuple[int, int]
    pixels: np.ndarray


@dataclass(frozen=True)
class EyePatches:
    """Around P1 and P4 as one image gave them; None where one was not found, or no patch was kept."""

    p1: Patch | None = None
    p4: Patch | None = None


@dataclass(frozen=True)
class VideoFile:
    """One file of one eye's video, packed or not, and what its description says; None if it was never finished."""

    path: Path
    eye: Eye
    number: int
    about: dict | None

    @property
    def packed(self) -> bool:
        return self.path.suffix == PACKED

    def records(self) -> Iterator[Record]:
        """Each whole image, in order. A cut file raises `rawvideo.CutShort` after them, a damaged packed one `packed.Damaged`."""
        return rawvideo.records(packed.Unpacked(self.path), self.path) if self.packed else rawvideo.read(self.path)

    @cached_property
    def looked(self) -> Looked:
        """What is in it, every byte read."""
        headers, held, size, crc, wrong = [], b"", 0, 0, ""
        pieces = packed.blocks(self.path) if self.packed else _pieces(self.path)
        try:
            for piece in pieces:
                crc, size = zlib.crc32(piece, crc), size + len(piece)
                held = _headers(held + piece, headers)
        except packed.Damaged as e:
            wrong = str(e.__cause__ or e)
        return Looked(np.concatenate([np.empty(0, _IMAGE_HEADER), *headers]), len(held), size, crc, wrong)


@dataclass(frozen=True)
class Looked:
    """What a video file holds, unpacked: each whole image's header, the bytes of a cut one after them, and the sum of all."""

    headers: np.ndarray
    over: int
    bytes: int
    crc32: int
    wrong: str  #: why not all of it can be unpacked; empty if it can


def _known_by(pulse: np.ndarray, camera_ns: np.ndarray, arrived_ns: np.ndarray) -> np.ndarray:
    """What an image is known by, a line each: its pulse and its camera's time, for pulses repeat once their count starts over; and
    when it arrived, where its camera gave no time (else 0)."""
    return np.stack([pulse.astype(np.int64), camera_ns, np.where(rawvideo.knows_time(camera_ns), 0, arrived_ns)], 1)


def _headers(data: bytes, out: list[np.ndarray]) -> bytes:
    """Puts the headers of the whole images in `data` into `out`, and gives what is left after them."""
    while len(data) >= 6:
        try:
            header_bytes = rawvideo.header_bytes(data[:6])
        except rawvideo.FormatError:
            return data
        if len(data) < header_bytes:
            return data
        fields = _IMAGE_HEADERS[1 if header_bytes == rawvideo.HEADER_BYTES[1] else 2]
        head = np.frombuffer(data, fields, count=1)[0]
        deep = "pixel_format" in head.dtype.names
        pixel_format = int(head["pixel_format"]) if deep else 0
        if pixel_format not in iter(rawvideo.PixelFormat):
            return data
        size = header_bytes + rawvideo.pixel_bytes(int(head["width"]), int(head["height"]), rawvideo.PixelFormat(pixel_format))
        count = len(data) // size
        if not count:
            return data
        some = np.frombuffer(data, np.dtype([*fields, ("pixels", "u1", (size - header_bytes,))]), count=count)
        same = (some["magic"] == b"XIMG") & (some["version"] == head["version"]) & (some["height"] == head["height"]) & (
            some["width"] == head["width"])
        if deep:
            same &= some["pixel_format"] == head["pixel_format"]
        count = count if same.all() else int(np.argmin(same))
        kept = np.zeros(count, _IMAGE_HEADER)
        if not deep:
            kept["bits"], kept["triggers"], kept["gain_mdb"] = 8, rawvideo.TRIGGERS_UNKNOWN, rawvideo.GAIN_UNKNOWN
        for name, _ in fields:
            kept[name] = some[name][:count]
        out.append(kept)
        data = data[count * size :]
    return data


def _pieces(path: Path) -> Iterator[bytes]:
    with path.open("rb") as file:
        while piece := file.read(1 << 24):
            yield piece


def dtype_of(described: dict) -> np.dtype:
    """A row's layout, from what the JSON says of its columns."""
    columns = described["columns"]
    return np.dtype({
        "names": [c["name"] for c in columns],
        "formats": [(f"<{c['type'][0]}{int(c['type'][1:]) // 8}", tuple(c.get("shape", ()))) for c in columns],
        "offsets": [c["offset"] for c in columns],
        "itemsize": described["bytes"],
    })


def _rows_of(path: Path, dtype: np.dtype) -> np.ndarray:
    """Every whole row, read from the file as it is used."""
    count = path.stat().st_size // dtype.itemsize if path.is_file() else 0
    if not count:
        return np.empty(0, dtype=dtype)
    return np.memmap(path, dtype=dtype, mode="r", shape=(count,))


def _lines(path: Path) -> tuple[list[dict], list[str]]:
    """Every whole line, and what is wrong with the others."""
    if not path.is_file():
        return [], [f"{path.name}: not there"]
    text = path.read_bytes()
    *whole, rest = text.split(b"\n")
    lines, wrong = [], [f"{path.name}: cut {len(rest)} bytes into its last line"] if rest else []
    for number, line in enumerate(whole, 1):
        try:
            lines.append(json.loads(line))
        except ValueError:
            wrong.append(f"{path.name}: line {number} is damaged")
    return lines, wrong


def open(folder: str | Path, storage: str | Path | None = None, session: str | None = None) -> Session:
    """The recording in that folder, `SESSION/xeyes/1`. `storage` is where the storage root that `live.json` names is on
    this machine; without it there are measurements, and no patches or video. **`session` is the id of the session it
    should be:** files of another, or that name none, are then refused. Raises `FormatError`."""
    folder = Path(folder)
    if not (folder / "live.json").is_file() and (there := _numbers(folder)):
        raise FormatError(f"{folder}: no live.json here, but the recordings {', '.join(map(str, there))}. "
                          f"Open one of them, {folder / str(there[0])}, or all with files.whole")
    try:
        about = json.loads((folder / "live.json").read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise FormatError(f"{folder}: no session's live.json: {e}") from e
    if not isinstance(about, dict) or about.get("format") != FORMAT or about.get("version") != FORMAT_VERSION:
        raise FormatError(f"{folder}: not {FORMAT} version {FORMAT_VERSION}")
    if session is not None and about.get("session") != session:
        raise FormatError(f"{folder}: the files of session {about.get('session')}, not of {session}")
    return Session(folder, about, None if storage is None else Path(storage))


def _numbers(folder: Path) -> list[int]:
    """The recordings that have a folder there, whatever is in it."""
    if not folder.is_dir():
        return []
    return sorted(int(p.name) for p in folder.iterdir() if p.is_dir() and re.fullmatch(r"[1-9]\d{0,8}", p.name))


def recordings(folder: str | Path, storage: str | Path | None = None, session: str | None = None) -> list[Session]:
    """Every recording of the session in that `xeyes/` folder, in order. One that was killed before it had written what it is
    has no measurement, and is left out: `whole(...).check()` names it."""
    folder = Path(folder)
    there = _numbers(folder)
    if not there:
        raise FormatError(f"{folder}: no recordings there: no folder 1, 2, ...")
    return [open(folder / str(n), storage, session) for n in there if (folder / str(n) / "live.json").is_file()]


def whole(folder: str | Path, storage: str | Path | None = None, session: str | None = None) -> Whole:
    """The same, read as one."""
    return Whole(Path(folder), tuple(recordings(folder, storage, session)))


@dataclass(frozen=True)
class Gap:
    """A time between two recordings of which nothing is known. **Nothing is ever put there.** By the lab's clock: from the
    last row before it to the first one after, so a killed recording's last 0.3 s, whose rows it still held, are in it."""

    after: int  #: that recording's number
    before: int
    from_ns: int
    until_ns: int
    closed: bool  #: whether the recording before it ended in order, as by a person's word. If not, its program was stopped

    @property
    def seconds(self) -> float:
        return (self.until_ns - self.from_ns) / 1e9


@dataclass(frozen=True)
class Whole:
    """A session's recordings one after another. `rows` is a copy of them all; for a long session take them one by one.

    **A row is named by its recording, its `restarts` and its `pulse`:** each recording counts from its own beginning."""

    folder: Path
    recordings: tuple[Session, ...]

    @cached_property
    def rows(self) -> np.recarray:
        if not self.recordings:
            raise FormatError(f"{self.folder}: no recording there that can be read")
        every = [one.rows for one in self.recordings]
        if len(every) == 1:
            return every[0]
        if any(rows.dtype != every[0].dtype for rows in every):
            raise FormatError(f"{self.folder}: the recordings have different columns. Read them one by one")
        return np.concatenate(every).view(np.recarray)

    @cached_property
    def recording(self) -> np.ndarray:
        """Which recording each row is of."""
        return np.repeat([one.number for one in self.recordings], [len(one.rows) for one in self.recordings])

    @cached_property
    def trusted(self) -> np.ndarray:
        return np.concatenate([np.empty(0, bool), *(one.trusted for one in self.recordings)])

    @cached_property
    def promised(self) -> np.ndarray:
        return np.concatenate([np.empty(0, bool), *(one.promised for one in self.recordings)])

    @cached_property
    def gaps(self) -> list[Gap]:
        """Between each recording that has rows and the next one that has, in order."""
        out, last = [], None
        for one in self.recordings:
            at = one.rows["lab_ns"][one.rows["lab_ns"] != 0]
            if len(at):  # what a recording has nothing of belongs to the gap
                if last is not None:
                    out.append(Gap(last.number, one.number, int(until), int(at[0]), last.about["closed"] is not None))
                last, until = one, at[-1]
        return out

    def check(self) -> list[str]:
        """Each recording's own list, with its number, and what they do not agree on."""
        wrong = [f"{one.number}: {what}" for one in self.recordings for what in one.check()]
        read = [int(one.folder.name) for one in self.recordings]
        wrong += [f"{n}: no live.json: its program was stopped before it had begun" for n in _numbers(self.folder) if n not in read]
        for one in self.recordings:
            if one.number != int(one.folder.name):
                wrong.append(f"{one.folder.name}: says that it is recording {one.number}")
            for name in ("session", "animal"):
                if one.about[name] != self.recordings[0].about[name]:
                    wrong.append(f"{one.number}: of {name} {one.about[name]}, and recording {read[0]} of {self.recordings[0].about[name]}")
        return wrong


@dataclass(frozen=True)
class Session:
    """One recording."""

    folder: Path
    about: dict  #: live.json
    storage_root: Path | None = None

    @property
    def number(self) -> int:
        """Which of the session's recordings this is."""
        return self.about["number"]

    @cached_property
    def rows(self) -> np.recarray:
        """One row for every image pulse: the columns `live.json` names, as `rows.left_fine_x`."""
        return _rows_of(self.folder / "live.bin", dtype_of(self.about["rows"])).view(np.recarray)

    @cached_property
    def exchanges(self) -> np.recarray:
        """Every exchange of times with the rig: what `mid_ns` was made with, and can be made with again from `mid_pc_ns`."""
        return _rows_of(self.folder / "exchanges.bin", dtype_of(self.about["exchanges"])).view(np.recarray)

    @cached_property
    def trusted(self) -> np.ndarray:
        """Which rows' samples said that their time may be trusted, as they said it live."""
        return (self.rows["sample_flags"] & Flag.CLOCK_TRUSTED) != 0

    @cached_property
    def promised(self) -> np.ndarray:
        """**Which rows' `mid_ns` is right within `mid_error_ns`: the mask for an analysis.** Those that were trusted, less
        the whole second before the trust ended or the run number changed: a clock that was set shows only in the next answer,
        so the last samples before it may be wrong and not know (`docs/contracts/time-messages.md`)."""
        out, sampled = self.trusted.copy(), np.flatnonzero(self.rows["sent"])
        trusted, run, sent = out[sampled], self.rows["run"][sampled], self.rows["sent_pc_ns"][sampled]
        ends = np.flatnonzero(trusted[:-1] & (~trusted[1:] | (run[1:] != run[:-1]))) + 1
        for end in ends:
            out[sampled[np.searchsorted(sent, sent[end] - DOUBTED_NS) : end]] = False
        return out

    @cached_property
    def middles(self) -> tuple[np.ndarray, np.ndarray]:
        """`mid_pc_ns` and `mid_pc_error_ns`, with **a count's first half second worked back** from the first row that has them.
        Nobody can know them while it goes on: a camera's clock is placed on this PC's by the quickest image of half a second.
        Where they stay unknown it is 0 and 4294967295, as in the rows. An image whose camera gave no time of its own says nothing of
        its middle: the other eye's does, or nobody."""
        rows = self.rows
        middle, error = np.array(rows["mid_pc_ns"]), np.array(rows["mid_pc_error_ns"])
        shutters = {eye: rows[f"{eye}_camera_ns"] + rows[f"{eye}_exposure_ns"].astype(np.int64) // 2 for eye in ("left", "right")}
        timed = {eye: (rows[f"{eye}_came"] == 1) & rawvideo.knows_time(rows[f"{eye}_camera_ns"]) for eye in shutters}
        for count in np.unique(rows["restarts"]):
            of = np.flatnonzero(rows["restarts"] == count)
            first = int((middle[of] != 0).argmax())
            if middle[of[first]] == 0:
                continue
            made, off = np.zeros((2, first), np.int64), np.full((2, first), np.inf)
            for k, (eye, shutter) in enumerate(shutters.items()):
                came = timed[eye][of]
                early, anchors = np.flatnonzero(came[:first]), first + np.flatnonzero(came[first:] & (middle[of[first:]] != 0))
                if not len(anchors):
                    continue
                at = of[anchors[0]]
                before = shutter[at] - shutter[of[early]]
                made[k, early] = middle[at] - before
                off[k, early] = float(error[at]) + TOGETHER_NS + np.ceil(FASTEST * before)
            apart = np.isfinite(off).all(0) & (np.abs(made[0] - made[1]) > TOGETHER_NS + off.min(0))
            good = np.flatnonzero(np.isfinite(off).any(0) & ~apart)
            best = off[:, good].argmin(0)
            middle[of[good]], error[of[good]] = made[best, good], off[best, good]
        return middle, error

    @cached_property
    def settings(self) -> list[dict]:
        """Each change of a setting, in order."""
        return _lines(self.folder / "settings.jsonl")[0]

    @cached_property
    def events(self) -> list[dict]:
        return _lines(self.folder / "events.jsonl")[0]

    @cached_property
    def storage(self) -> Path | None:
        """This session's folder for patches and video; None if it was not said where the root is."""
        return None if self.storage_root is None else self.storage_root / self.about["storage"]["path"]

    @cached_property
    def _stored(self) -> dict:
        if self.storage is None:
            name = self.about["storage"]["root"]
            raise FormatError(f"say where the storage root {name!r} is: files.open(folder, storage=...)")
        try:
            stored = json.loads((self.storage / "storage.json").read_text(encoding="utf-8"))
        except (OSError, ValueError) as e:
            raise FormatError(f"{self.storage}: no storage.json: {e}") from e
        if stored.get("recording") != self.about["recording"]:
            raise FormatError(f"{self.storage}: another session's patches and video")
        return stored

    @cached_property
    def copies(self) -> list[dict]:
        """What `xgaze-copy` did with the files that were recorded here, line by line; empty on the lab's storage."""
        path = self.storage / "copies.jsonl"
        return _lines(path)[0] if path.is_file() else []

    @cached_property
    def moved(self) -> set[str]:
        """Files that are not here any more, since their copy on the lab's storage was checked: "video/left-0001.ximg"."""
        checked = {line["file"] for line in self.copies if line.get("event") == "checked"}
        return {name for name in checked if not (self.storage / name).is_file()}

    @cached_property
    def _patch_rows(self) -> np.ndarray:
        if "patches.bin" in self.moved:
            raise FormatError(f"{self.storage}: patches.bin is on the lab's storage now, and not here. Say where that is")
        return _rows_of(self.storage / "patches.bin", dtype_of(self._stored["patches"]))

    def patches(self, row: int) -> dict[str, EyePatches]:
        """The patches of that row of `rows`, by eye: "left" and "right"."""
        self._stored  # noqa: B018 -- says what is missing
        row = range(len(self.rows))[row]  # an IndexError for a row that is not there, and -1 is the last
        kept = self._patch_rows
        at = int(np.searchsorted(kept["row"], row))
        if at == len(kept) or kept["row"][at] != row:
            return {"left": EyePatches(), "right": EyePatches()}
        one = kept[at]

        def patch(name: str) -> Patch | None:
            x, y = one[f"{name}_at"].tolist()
            return None if x < 0 else Patch((x, y), np.array(one[name]))

        return {eye: EyePatches(patch(f"{eye}_p1"), patch(f"{eye}_p4")) for eye in ("left", "right")}

    def video_files(self, eye: Eye, every: bool = False) -> list[VideoFile]:
        """That eye's files, in order. With `every`, instead those of the images condensed video keeps so often whatever the
        eye does (`left-every-0001.ximg`): the same images may lie in a file of the others too, where the session's end kept them."""
        self._stored  # noqa: B018
        side, out = Eye(eye).name.lower(), []
        pattern = re.compile(rf"{side}-every-(\d+)" if every else rf"{side}-(\d+)")
        # An original beside its own packed copy goes first.
        paths = {path.stem: path for ending in (PACKED, ".ximg") for path in (self.storage / "video").glob(f"{side}-*{ending}")}
        for path in paths.values():
            if not (number := pattern.fullmatch(path.stem)):
                continue
            about = path.with_suffix(".json")
            out.append(VideoFile(path, Eye(eye), int(number[1]),
                                 json.loads(about.read_text(encoding="utf-8")) if about.is_file() else None))
        return sorted(out, key=lambda file: file.number)

    def video(self, eye: Eye, every: bool = False) -> Iterator[Record]:
        """Every whole image that was kept of that eye, in the order they came; with `every`, those of `video_files(every=True)`."""
        files = self.video_files(eye, every)
        if gone := self._moved_of(Eye(eye).name.lower()):
            raise FormatError(f"{self.storage}: {len(gone)} files of this video are on the lab's storage now, and not here. Say where that is")
        for file in files:
            try:
                yield from file.records()
            except rawvideo.CutShort:
                continue  # `check` names it

    def position(self) -> np.ndarray:
        """Each row's place in the session, in pulses from the first, though the pulse count starts over."""
        restarts, pulse = self.rows["restarts"], self.rows["pulse"].astype(np.int64)
        step = np.where(restarts[1:] == restarts[:-1], pulse[1:] - pulse[:-1], 1)
        return np.r_[0, step.cumsum()][: len(pulse)]

    # What is wrong -------------------------------------------------------------------------------------

    def check(self) -> list[str]:
        """Everything that is missing, cut or damaged, in words; an empty list for a whole recording. It reads
        every byte, the video's too. Without `storage` it says that patches and video were not looked at."""
        wrong = [*self._check_session(), *self._check_rows(), *self._check_losses()]
        if self.storage is None:
            root = self.about["storage"]["root"]
            return [*wrong, f"patches and video: not looked at, for it was not said where the storage root {root!r} is"]
        try:
            return [*wrong, *self._check_patches(), *self._check_video(Eye.LEFT), *self._check_video(Eye.RIGHT)]
        except FormatError as e:
            return [*wrong, str(e)]

    def _check_session(self) -> list[str]:
        closed, rows = self.about["closed"], self.rows
        wrong = []
        if closed is None:
            last = f"after pulse {rows['pulse'][-1]} of run {rows['run'][-1]}" if len(rows) else "before the first row"
            wrong.append(f"not closed: the recording stopped without its end, {last}")
        size = (self.folder / "live.bin").stat().st_size if (self.folder / "live.bin").is_file() else None
        if size is None:
            wrong.append("live.bin: not there")
        elif over := size % self.about["rows"]["bytes"]:
            wrong.append(f"live.bin: cut {over} bytes into row {len(rows)}")
        for name in ("events.jsonl", "settings.jsonl"):
            wrong += _lines(self.folder / name)[1]
        met = self.folder / "exchanges.bin"
        if not met.is_file():
            wrong.append("exchanges.bin: not there")
        elif over := met.stat().st_size % self.about["exchanges"]["bytes"]:
            wrong.append(f"exchanges.bin: cut {over} bytes into record {len(self.exchanges)}")
        for name in ("live.bin", "events.jsonl", "settings.jsonl", "exchanges.bin") if closed else ():
            wrong += _sum_differs(self.folder / name, closed[name])
        return wrong

    def _check_rows(self) -> list[str]:
        rows, wrong = self.rows, []
        if not len(rows):
            return wrong
        run, pulse = rows["run"], rows["pulse"]
        told = {(e["run"], e["first"], e["last"]) for e in self.events if e.get("event") == "absent"}
        same = rows["restarts"][1:] == rows["restarts"][:-1]
        for at in np.flatnonzero(same & (pulse[1:] != pulse[:-1] + 1)):
            before, after = int(pulse[at]), int(pulse[at + 1])
            if after <= before:
                wrong.append(f"live.bin: row {at + 1} goes back from pulse {before} to {after}")
            elif (int(run[at]), before + 1, after - 1) not in told:
                wrong.append(f"live.bin: no rows for pulses {before + 1} to {after - 1} of run {run[at]}")
        # No exposure ends after its image is here: a middle after every image of its row came is a clock placed wrong
        # (pitfall P46). After the last of them, since two exposures need not begin together and the row's middle is either's.
        came = [(rows[f"{eye}_came"] == 1, rows[f"{eye}_arrived_ns"].astype(np.int64)) for eye in ("left", "right")]
        last = np.maximum(*(np.where(here, arrived, -1) for here, arrived in came))
        late = (came[0][0] | came[1][0]) & (rows["mid_pc_ns"] != 0) & (rows["mid_pc_ns"].astype(np.int64) > last)
        if late.any():
            wrong.append(f"live.bin: the middle of the exposure after its images came, in {int(late.sum())} rows, first in row {int(late.argmax())}")
        for eye in ("left", "right"):
            for signal in ("fine", "coarse"):
                good = rows[f"{eye}_{signal}_mark"] == Mark.GOOD
                x, y = (np.isfinite(rows[f"{eye}_{signal}_{axis}"]) for axis in "xy")
                refused = np.isfinite(rows[f"{eye}_refused_{signal}_x"])
                for bad, what in (((good != x) | (good != y), "a mark and its number disagree"),
                                  (good & refused, "a refused number beside a good mark")):
                    if bad.any():
                        wrong.append(f"live.bin: {eye} {signal}: {what}, first in row {int(bad.argmax())}")
        return wrong

    def _check_losses(self) -> list[str]:
        """What the recorder itself said it could not write."""
        names = {"rows_lost": "rows", "patches_lost": "patches", "video_lost": "images of the video",
                 "notes_lost": "events or settings' changes", "not_noted": "words on images or samples",
                 "exchanges_lost": "exchanges of times with the rig"}
        lost: dict[str, int] = {}
        for event in self.events:
            if event.get("event") in names:
                what = names[event["event"]] + (f", {event['eye']} eye" if "eye" in event else "")
                lost[what] = lost.get(what, 0) + event["count"]
        return [f"lost while recording: {count} {what}" for what, count in lost.items()]

    def _check_patches(self) -> list[str]:
        path, rows, wrong = self.storage / "patches.bin", self.rows, []
        copied = self._stored.get("copied")
        if copied and not copied["whole"]:
            wrong.append("the copying to this storage has not come to its end. Run `xgaze-copy` again")
        for part in sorted([*self.storage.glob("*.part"), *(self.storage / "video").glob("*.part")]):
            wrong.append(f"{part.name}: never finished, or a copy that was never checked. Not used")
        if "patches.bin" in self.moved:
            return [*wrong, "patches.bin: on the lab's storage, where its copy was checked, and not here"]
        kept, closed = self._patch_rows, self._stored["closed"]
        if not path.is_file():
            return [*wrong, "patches.bin: not there"]
        if over := path.stat().st_size % self._stored["patches"]["bytes"]:
            wrong.append(f"patches.bin: cut {over} bytes into record {len(kept)}")
        if closed or (copied and copied["patches.bin"]):
            wrong += _sum_differs(path, closed["patches.bin"] if closed else copied["patches.bin"])
        found = np.zeros(len(rows), dtype=bool)
        for name in ("left_found_p1_x", "left_found_p4_x", "right_found_p1_x", "right_found_p4_x"):
            found |= np.isfinite(rows[name])
        stopped = [e["from_row"] for e in self.events if e.get("event") == "patches_stopped"]
        found[min(stopped, default=len(rows)):] = False
        at = kept["row"][kept["row"] < len(rows)].astype(np.int64)
        if (np.diff(at) <= 0).any() or (rows["pulse"][at] != kept["pulse"][: len(at)]).any():
            return [*wrong, "patches.bin: not in the order of the rows"]
        found[at] = False
        if found.any():
            wrong.append(f"patches.bin: none for {int(found.sum())} rows with something found, "
                         f"rows {int(found.argmax())} to {len(found) - 1 - int(found[::-1].argmax())}")
        return wrong

    def _check_video(self, eye: Eye) -> list[str]:
        side, wrong, there, twice = eye.name.lower(), [], [], 0
        for every in (False, True):
            wrong += self._check_files(self.video_files(eye, every), there)
            have = np.concatenate(there) if there else np.empty((0, 3), np.int64)
            twice += len(have) - len(np.unique(have, axis=0))
            if not every:
                kept, there = have, []
        gone = self._moved_of(side)
        if gone:
            wrong.append(f"video of the {side} eye: {len(gone)} files are on the lab's storage, where their copies were checked, and not here")
        for about in (self.storage / "video").glob(f"{side}-*.json"):
            if about.stem not in gone and not any(about.with_suffix(ending).is_file() for ending in (".ximg", PACKED)):
                if json.loads(about.read_text(encoding="utf-8"))["kept"] != "for now":
                    wrong.append(f"{about.stem}.ximg: not there")
        if twice:
            wrong.append(f"video of the {side} eye: {twice} images are there twice")
        return wrong + self._missing_images(side, np.concatenate([kept, *there]) if there else kept)

    @staticmethod
    def _check_files(files: list[VideoFile], there: list[np.ndarray]) -> list[str]:
        """What is wrong with each file, alone; what each one's images are known by goes into `there`."""
        wrong = []
        for file in files:
            name, about, looked = file.path.name, file.about, file.looked
            images = looked.headers
            there.append(_known_by(images["pulse"], images["camera_ns"], images["arrived_ns"]))
            if looked.wrong:
                wrong.append(f"{name}: damaged: {looked.wrong}")
            elif about is not None:
                wrong += _differs(name, looked.bytes, looked.crc32, about)
            if file.packed and about is None:
                wrong.append(f"{name}: a copy without its description: the copying was stopped. Run `xgaze-copy` again")
                continue
            if about is None or "images" not in about:
                cut = f", cut {looked.over} bytes into the next" if looked.over else ""
                wrong.append(f"{name}: not finished: {len(images)} whole images{cut}")
                continue
            first, last = about["first"], about["last"]
            if not looked.wrong and (len(images) != about["images"] or
                    (images["pulse"][0], images["pulse"][-1]) != (first["pulse"], last["pulse"])):
                wrong.append(f"{name}: holds other images than its description says")
        return wrong

    def _moved_of(self, side: str) -> set[str]:
        """That eye's video files that went to the lab's storage, by name without ending."""
        return {Path(name).stem for name in self.moved if name.startswith(f"video/{side}-")}

    def _missing_images(self, side: str, have: np.ndarray) -> list[str]:
        """Images that came, belong in the video as it was to be kept, and are not in it."""
        rows = self.rows
        wanted = rows[f"{side}_came"] == 1
        wanted[self._video_stops(side):] = False
        if any(e.get("event") == "condensed" for e in self.events) or self.about["video"]["kept"] == "condensed":
            wanted &= self.condensed_keeps()
        images = _known_by(rows["pulse"], rows[f"{side}_camera_ns"], rows[f"{side}_arrived_ns"])
        three = [("pulse", "i8"), ("camera_ns", "i8"), ("arrived_ns", "i8")]
        in_video = np.isin(images.copy().view(three).ravel(), have.copy().view(three).ravel())
        for stem in self._moved_of(side):
            if stem.startswith(f"{side}-every-"):
                continue  # one image in so many of its stretch: no image of the rest is known by it
            about = self.storage / "video" / f"{stem}.json"
            if not about.is_file():
                continue  # the last file of a killed program, which had none
            about = json.loads(about.read_text(encoding="utf-8"))
            in_video |= ((rows["restarts"] == about["restarts"]) & (rows["pulse"] >= about["first"]["pulse"]) &
                         (rows["pulse"] <= about["last"]["pulse"]))
        missing = np.flatnonzero(wanted & ~in_video)
        if not len(missing):
            return []
        return [f"video of the {side} eye: {len(missing)} images are not in it, "
                f"pulses {rows['pulse'][missing[0]]} to {rows['pulse'][missing[-1]]}"]

    def _video_stops(self, side: str) -> int:
        """The first row whose image was not wanted any more, as somebody or something stopped the video."""
        for event in self.events:
            if event.get("event") == "video_stopped":
                run = np.flatnonzero(self.rows["run"] == event["run"])
                if not len(run):
                    return 0
                count = np.flatnonzero(self.rows["restarts"] == self.rows["restarts"][run[0]])  # its pulses rise, whatever the run
                return int(count[0] + np.searchsorted(self.rows["pulse"][count], event[f"{side}_from"]))
        return len(self.rows)

    def condensed_keeps(self) -> np.ndarray:
        """Which rows' images condensed video holds for good: the first and last part, around every row where either
        eye has no good signal, and the stretches kept for an audit (`audits`). `live.json` says how long each is. Not
        the images it keeps so often whatever the eye does: those are in files of their own (`video_files(every=True)`)."""
        rows, place = self.rows, self.position()
        rule, rate = self.about["video"]["condensed"], self.about["rate_hz"]
        start, end, around = (math.ceil(rule[name] * rate - 1e-9) for name in ("start_s", "end_s", "around_s"))
        lost = rows["sent"] == 0
        for eye in ("left", "right"):
            lost = lost | (rows[f"{eye}_fine_mark"] != Mark.GOOD) | (rows[f"{eye}_coarse_mark"] != Mark.GOOD)
        at = place[lost]
        near = np.searchsorted(at, place + around, "right") > np.searchsorted(at, place - around, "left")
        stops = max(self._video_stops("left"), self._video_stops("right"))  # the video's end, and its last part before it
        length = place[stops - 1] + 1 if stops else 0
        return near | (place < start) | (place >= length - end) | self.audits()

    def audits(self) -> np.ndarray:
        """The rows whose images condensed video kept for an audit, and for nothing the tracker saw: a stretch at the start of
        each minute of the lab's clock, the same rows for both eyes (`audit` in `events.jsonl`). An image kept near a loss may
        lie in one too."""
        rows, place = self.rows, self.position()
        out = np.zeros(len(rows), dtype=bool)
        for event in self.events:
            if event.get("event") != "audit":
                continue
            first = np.flatnonzero((rows["restarts"] == event["restarts"]) & (rows["pulse"] == event["pulse"]))
            if len(first):
                out |= (place >= place[first[0]]) & (place < place[first[0]] + event["pulses"])
        return out


def _sum_differs(path: Path, said: dict) -> list[str]:
    """Whether the file is the one that was written."""
    if not path.is_file():
        return [f"{path.name}: not there"]
    crc, size = 0, 0
    with path.open("rb") as file:
        while block := file.read(1 << 22):
            crc, size = zlib.crc32(block, crc), size + len(block)
    return _differs(path.name, size, crc, said)


def _differs(name: str, size: int, crc: int, said: dict) -> list[str]:
    if size != said["bytes"]:
        return [f"{name}: {size} bytes, not the {said['bytes']} that were written"]
    return [] if f"0x{crc:08x}" == said["crc32"] else [f"{name}: damaged: its bytes are not those that were written"]


# A session's DONE ------------------------------------------------------------------------------------------------------


def done(session: str | Path) -> dict | None:
    """What `<session>/xeyes/DONE` says, or None while there is none: wl-xsavefile's DoneMarker, version 1, YAML, which `xgaze-copy --session`
    writes last, once the session is over and each recording is whole on the lab's storage (`docs/contracts/xeyes-files.md`, "DONE")."""
    import yaml  # tests and tools only: nothing in a session reads DONE

    path = Path(session) / "DONE"
    if not path.is_file():
        return None
    said = yaml.safe_load(path.read_text(encoding="utf-8"))
    if not isinstance(said, dict) or said.get("system") != "xeyes" or said.get("schema_version") != 1:
        raise FormatError(f"{path}: not a DoneMarker of xeyes, version 1")
    return said


def recordings_json(session: str | Path) -> dict | None:
    """What `<session>/xeyes/recordings.json` says, or None: each recording whole, missing or empty with its reason, and the sums of the
    stored files; written by the same run as DONE, and listed in it."""
    path = Path(session) / "recordings.json"
    if not path.is_file():
        return None
    said = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(said, dict) or said.get("format") != "xeyes-recordings" or said.get("version") != FORMAT_VERSION:
        raise FormatError(f"{path}: not the recordings of xeyes, version {FORMAT_VERSION}")
    return said


def check_done(session: str | Path, storage: str | Path) -> list[str]:
    """DONE and recordings.json against the folders, summed again with BLAKE3 by Python alone (`wl_xgaze.blake3`): what differs, in words; an
    empty list if nothing does. A file DONE lists that is not there fails, and so does a file there that DONE does not list. `storage` is
    where the lab's storage root that recordings.json names is here. Slow: it reads every byte in Python."""
    from wl_xgaze import blake3

    session = Path(session)
    said = done(session)
    if said is None:
        return [f"{session}: no DONE"]
    wrong: list[str] = []
    if list(said) != ["schema_version", "system", "transfer_finished_at", "files"]:
        wrong.append(f"DONE: its keys are {list(said)}")
    when = said.get("transfer_finished_at")
    if not isinstance(when, datetime) or when.tzinfo is None:
        wrong.append("DONE: transfer_finished_at has no time zone")
    listed: set[str] = set()
    for one in said.get("files", []):
        name = one["path"]
        if name.startswith("/") or ".." in PurePosixPath(name).parts or name in listed:
            wrong.append(f"DONE: {name}: not a path of the folder, or listed twice")
            continue
        listed.add(name)
        wrong += _same(session / name, name, one, blake3)
    for path in sorted(session.rglob("*")):
        name = path.relative_to(session).as_posix()
        if path.is_file() and name != "DONE" and name not in listed:
            wrong.append(f"{name}: there, and DONE does not list it")
    if "recordings.json" not in listed:
        return list(dict.fromkeys(wrong + ["DONE: does not list recordings.json"]))
    said = recordings_json(session)
    numbers = [one["number"] for one in said["recordings"]]
    if numbers != list(range(1, len(numbers) + 1)):
        wrong.append(f"recordings.json: the recordings are numbered {numbers}, not 1 to {len(numbers)}")
    there = {int(p.name) for p in session.iterdir() if p.is_dir() and p.name.isdigit()}
    if there - set(numbers):
        wrong.append(f"recordings.json: says nothing of recordings {sorted(there - set(numbers))}")
    for one in said["recordings"]:
        n = one["number"]
        if one["state"] != "whole":
            if n in there and (session / str(n) / "live.json").is_file():
                wrong.append(f"{n}: recordings.json says {one['state']}, and it holds a recording")
            continue
        for name, sum_ in one["session_files"].items():
            wrong += _same(session / str(n) / name, f"{n}/{name}", sum_, blake3)
        stored = Path(storage) / one["stored"]["path"]
        for name, sum_ in one["stored"]["files"].items():
            wrong += _same(stored / name, f"{one['stored']['path']}/{name}", sum_, blake3)
    return list(dict.fromkeys(wrong))  # a file that both name is told once


def _same(path: Path, name: str, sum_: dict, blake3) -> list[str]:
    if not path.is_file():
        return [f"{name}: not there"]
    if path.stat().st_size != sum_["bytes"] or blake3.of_file(path) != sum_["blake3"]:
        return [f"{name}: not the bytes DONE was written for"]
    return []
