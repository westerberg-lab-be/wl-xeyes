"""Reads what a session left: `docs/contracts/xeyes-files.md` is the format, `include/xeyes/record.hpp` writes it.

    session = files.open("SESSION/xeyes", storage="/where/the/storage/root/is/here")
    good = session.rows[session.rows.left_fine_mark == Mark.GOOD]
    print("\\n".join(session.check()) or "whole")

The columns come from `live.json`, not from this file, and nothing here changes a recording."""

from __future__ import annotations

import json
import math
import zlib
from collections.abc import Iterator
from dataclasses import dataclass
from functools import cached_property
from pathlib import Path

import numpy as np

from wl_xeyes import rawvideo
from wl_xeyes.live import Flag, Mark
from wl_xeyes.rawvideo import Eye, Record

FORMAT = "xeyes-files"
#: 0 until wl-xpreproc has agreed to the format (`docs/asks/wl-xpreproc.md`).
FORMAT_VERSION = 0
#: How long before the trust in the rig's clock ended no sample counts as promised (`docs/contracts/time-messages.md`).
DOUBTED_NS = 1_000_000_000

_IMAGE_HEADER = [
    ("magic", "S4"), ("version", "<u2"), ("eye", "u1"), ("barcode", "u1"), ("frame", "<u8"), ("pulse", "<u8"),
    ("camera_ns", "<i8"), ("exposure_ns", "<u4"), ("width", "<u2"), ("height", "<u2"), ("arrived_ns", "<i8"),
]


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
    """One file of one eye's video, and what its description says; None if it was never finished."""

    path: Path
    eye: Eye
    number: int
    about: dict | None

    @cached_property
    def images(self) -> np.ndarray:
        """What is known of each whole image, as a record array with its `pixels`."""
        head = np.fromfile(self.path, dtype=_IMAGE_HEADER, count=1)
        if not len(head) or head["magic"][0] != b"XIMG":
            return np.empty(0, dtype=[*_IMAGE_HEADER, ("pixels", "u1", (0, 0))])
        dtype = np.dtype([*_IMAGE_HEADER, ("pixels", "u1", (int(head["height"][0]), int(head["width"][0])))])
        return _rows_of(self.path, dtype)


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
    """The session in that `xeyes/` folder. `storage` is where the storage root that `live.json` names is on
    this machine; without it there are measurements, and no patches or video. **`session` is the id of the session it
    should be:** files of another, or that name none, are then refused. Raises `FormatError`."""
    folder = Path(folder)
    try:
        about = json.loads((folder / "live.json").read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise FormatError(f"{folder}: no session's live.json: {e}") from e
    if not isinstance(about, dict) or about.get("format") != FORMAT or about.get("version") != FORMAT_VERSION:
        raise FormatError(f"{folder}: not {FORMAT} version {FORMAT_VERSION}")
    if session is not None and about.get("session") != session:
        raise FormatError(f"{folder}: the files of session {about.get('session')}, not of {session}")
    return Session(folder, about, None if storage is None else Path(storage))


@dataclass(frozen=True)
class Session:
    folder: Path
    about: dict  #: live.json
    storage_root: Path | None = None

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
        the second before the trust ended or the run number changed: a clock that was set shows only in the next answer,
        so the last samples before it may be wrong and not know (`docs/contracts/time-messages.md`)."""
        out, sampled = self.trusted.copy(), np.flatnonzero(self.rows["sent"])
        trusted, run, sent = out[sampled], self.rows["run"][sampled], self.rows["sent_pc_ns"][sampled]
        ends = np.flatnonzero(trusted[:-1] & (~trusted[1:] | (run[1:] != run[:-1]))) + 1
        for end in ends:
            out[sampled[np.searchsorted(sent, sent[end] - DOUBTED_NS) : end]] = False
        return out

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
    def _patch_rows(self) -> np.ndarray:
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

    def video_files(self, eye: Eye) -> list[VideoFile]:
        """That eye's files, in order."""
        self._stored  # noqa: B018
        side, out = Eye(eye).name.lower(), []
        for path in (self.storage / "video").glob(f"{side}-*.ximg"):
            about = path.with_suffix(".json")
            out.append(VideoFile(path, Eye(eye), int(path.stem.split("-")[1]),
                                 json.loads(about.read_text(encoding="utf-8")) if about.is_file() else None))
        return sorted(out, key=lambda file: file.number)

    def video(self, eye: Eye) -> Iterator[Record]:
        """Every whole image that was kept of that eye, in the order they came."""
        for file in self.video_files(eye):
            try:
                yield from rawvideo.read(file.path)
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
        path, kept, rows = self.storage / "patches.bin", self._patch_rows, self.rows
        closed, wrong = self._stored["closed"], []
        if not path.is_file():
            return ["patches.bin: not there"]
        if over := path.stat().st_size % self._stored["patches"]["bytes"]:
            wrong.append(f"patches.bin: cut {over} bytes into record {len(kept)}")
        if closed:
            wrong += _sum_differs(path, closed["patches.bin"])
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
        side, wrong, there = eye.name.lower(), [], []
        for file in self.video_files(eye):
            name, about, size = file.path.name, file.about, file.path.stat().st_size
            images = file.images
            whole = len(images) * images.dtype.itemsize
            there.append(np.stack([images["pulse"].astype(np.int64), images["camera_ns"]], 1))
            if about is None:
                cut = f", cut {size - whole} bytes into the next" if size != whole else ""
                wrong.append(f"{name}: not finished: {len(images)} whole images{cut}")
                continue
            wrong += _sum_differs(file.path, about)
            first, last = about["first"], about["last"]
            if (len(images) != about["images"] or
                    (images["pulse"][0], images["pulse"][-1]) != (first["pulse"], last["pulse"])):
                wrong.append(f"{name}: holds other images than its description says")
        for about in (self.storage / "video").glob(f"{side}-*.json"):
            if not about.with_suffix(".ximg").is_file():
                if json.loads(about.read_text(encoding="utf-8"))["kept"] != "for now":
                    wrong.append(f"{about.stem}.ximg: not there")
        have = np.concatenate(there) if there else np.empty((0, 2), np.int64)
        if len(np.unique(have, axis=0)) != len(have):
            wrong.append(f"video of the {side} eye: {len(have) - len(np.unique(have, axis=0))} images are there twice")
        return wrong + self._missing_images(side, have)

    def _missing_images(self, side: str, have: np.ndarray) -> list[str]:
        """Images that came, belong in the video as it was to be kept, and are not in it."""
        rows = self.rows
        wanted = rows[f"{side}_came"] == 1
        wanted[self._video_stops(side):] = False
        if any(e.get("event") == "condensed" for e in self.events) or self.about["video"]["kept"] == "condensed":
            wanted &= self.condensed_keeps()
        # An image is known by its pulse and its camera's time: pulses repeat once their count starts over.
        images = np.stack([rows["pulse"].astype(np.int64), rows[f"{side}_camera_ns"]], 1)
        pair = [("pulse", "i8"), ("camera_ns", "i8")]
        in_video = np.isin(images.copy().view(pair).ravel(), have.copy().view(pair).ravel())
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
        """Which rows' images condensed video holds: the first and last part, and around every row where either
        eye has no good signal. `live.json` says how long each is."""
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
        return near | (place < start) | (place >= length - end)


def _sum_differs(path: Path, said: dict) -> list[str]:
    """Whether the file is the one that was written."""
    if not path.is_file():
        return [f"{path.name}: not there"]
    crc, size = 0, 0
    with path.open("rb") as file:
        while block := file.read(1 << 22):
            crc, size = zlib.crc32(block, crc), size + len(block)
    if size != said["bytes"]:
        return [f"{path.name}: {size} bytes, not the {said['bytes']} that were written"]
    return [] if f"0x{crc:08x}" == said["crc32"] else [f"{path.name}: damaged: its bytes are not those that were written"]
