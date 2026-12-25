#!/usr/bin/env python3
"""How long the work after a session takes, step by step and all of it together, and the record of it.

    python tools/measure_after.py --machine KIND --here FOLDER --there FOLDER [--minutes 2] [--width 1200 --height 478 --rate 1000 --bits 8]
        [--presets 8 10 12] [--qualities 20 35] [--levels 0] [--at-once 2] [--repeat 2] [--tracker-pc]

`--here` is a new folder on the drive that holds a session's video, `--there` one on the lab's storage, or on whatever stands in for it. Both
are removed at the end. **Two minutes at the size above need about 120 GB here and half of that there**, and an hour or more of one core for each minute to draw them.
Build first, optimized (README), and have SVT-AV1 and dav1d (`docs/dependencies.md`).

It draws two simulated eyes, with noise, blinks, gaze that moves and a head that moves a little: every 4th image, in files of a minute as a session
leaves them, and as many originals as are kept when 21 and 35 % of the time are lost to blinks. Then it does what version 2 of the files has to be done
after a session (`docs/superpowers/specs/2026-12-23-files-v2-design.md`, §14 to §16, §23): **each step alone, then all together, once as it is after the
one-time test and once with every 4th image packed and sent too**, for each preset, quality and level of the encoder, at least twice. It writes `docs/measurements/<machine>/<date>-after-a-session.md`, and every number beside it as `.json`.

**What it says is about that machine only,** and about simulated images. `--tracker-pc` says that it is the PC a session is recorded on, with nothing
else running; without it the record calls itself a trial of the tool.
"""

from __future__ import annotations

import argparse
import datetime
import hashlib
import itertools
import json
import math
import os
import platform
import queue
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from collections.abc import Callable, Iterable, Iterator
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from dataclasses import asdict, dataclass, field, replace
from functools import partial
from pathlib import Path

import cable
import numpy as np

from wl_xgaze import cameras, rawvideo, simeyes, simmotion
from wl_xgaze.live import Barcode
from wl_xgaze.rawvideo import Eye, PixelFormat

ENCODER, DECODER = "SvtAv1EncApp", "dav1d"
PACKAGE = {ENCODER: "SVT-AV1", DECODER: "dav1d"}
DAY_H, TARGET_H = 8, 14
LOST = (0.21, 0.35)  #: the part of the time that blinks and losses take: the design's §23
CHECKS = 2 / 60  #: of the rest, seconds kept in each minute as a regular check
NTH, TINY_NTH = 4, 10  #: every 4th image is kept; every 10th of those is in the very small video
DESIGN_KB = 5  #: an image of a small copy, the least that the design's §14 reckons with (5 to 10, ASSUMED)
SWAY_UM = 30  #: how far the whole picture moves to either side: ASSUMED, so that skin and iris do not stand still to the pixel
QUIET = 1.0  #: more load than this before it begins, and something else runs
LOOKS_PER_S = 10  #: images compared for the record's differences. The check itself looks at one a second
FPS = 60  #: said to the encoder, which takes no more than 240. It has no say in anything: a frame is known by its place in the file
STEPS = ("sums", "encode small", "encode very small", "decode small", "decode very small", "find", "write", "read again", "pack")
#: The design's §16: 0.1 degrees of a macaque's eye.
LIMITS = {"pupil, %": 1.0, "fine sideways, µm": 12.2, "fine up and down, µm": 9.8, "coarse sideways, µm": 7.6, "coarse up and down, µm": 6.1}


# The sum for a day -----------------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Steps:
    """What was measured. `alone`: each step by itself, in images a second, counting the images that step has to do with. `together`: for a
    part of the time lost, the seconds that all of the work took for each second recorded, as it is after the one-time test;
    `with_fourth`: the same with every 4th image packed and sent too, as it is until then, and always for a session at `original`."""

    rate_hz: float
    alone: dict[str, float]
    together: dict[float, float]
    with_fourth: dict[float, float] = field(default_factory=dict)


@dataclass(frozen=True)
class Hours:
    """A day's work. `apart`: the steps one after another, after the one-time test. `together` and `with_fourth`: as measured, or None for a
    share that was not."""

    fourth: int  #: images, both eyes
    originals: int  #: gapless: what the recorder left as originals, and `stretches`
    stretches: int  #: 4th images in kept stretches, copied out of the 4th files before those are replaced (§14, kind `kept`)
    kept: int  #: originals or 4th images, none counted twice
    steps: dict[str, float]
    apart: float
    together: float | None
    with_fourth: float | None
    slowest: str


def share_of_originals(lost: float) -> float:
    """Of all images, those in kept stretches: near a blink or a loss, and the regular checks in the rest. **Every 4th of them lies in a 4th file.**
    The recorder's originals are the other three quarters; the quarter is copied out before the 4th file is replaced, and packed and sent as they are."""
    return lost + (1 - lost) * CHECKS


def day(record: Steps, hours: float, lost: float) -> Hours:
    """The hours of work that `hours` of recording leave, at the speeds of `record`, with that part of the time lost."""
    images = 2 * hours * 3600 * record.rate_hz
    originals, fourth, whole = images * share_of_originals(lost), images / NTH, 2 * hours * 3600
    count = {"sums": fourth, "encode small": fourth, "encode very small": fourth / TINY_NTH, "decode small": fourth, "decode very small": fourth / TINY_NTH,
             "find": 2 * whole, "write": fourth, "read again": fourth, "pack": originals + whole}
    steps = {name: count[name] / record.alone[name] / 3600 for name in STEPS}

    def measured(ran: dict[float, float]) -> float | None:
        return ran[lost] * hours if lost in ran else None

    return Hours(round(fourth), round(originals), round(originals / NTH), round(originals + (images - originals) / NTH), steps, sum(steps.values()),
                 measured(record.together), measured(record.with_fourth), max(steps, key=steps.__getitem__))


# What is drawn ---------------------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Drawn:
    """Two eyes' images on the drive: `fourth`, a file of each eye for each piece of the time, and `packs`, folders as `xgaze-copy` takes them:
    for each of `LOST` what is packed after the one-time test, the originals and the 4th images of their stretches, and (True) what is packed
    before it, the originals and every 4th file. A file in more than one of them is on the drive once."""

    camera: cameras.Camera
    seconds: float
    folder: Path
    fourth: list[Path]
    packs: dict[tuple[float, bool], Path]

    def packed(self, lost: float, with_fourth: bool) -> list[Path]:
        return sorted((self.packs[lost, with_fourth] / "video").glob("*.ximg"))


def camera_of(args: argparse.Namespace) -> cameras.Camera:
    """The example camera at another size, rate and depth: a deeper one splits the same light into finer steps."""
    example = cameras.load(cable.ROOT / "cameras" / "example.toml")
    return replace(example, width_px=args.width, height_px=args.height, rate_hz=float(args.rate), bits=args.bits,
                   dn_per_e=example.dn_per_e * 2 ** (args.bits - 8))


def record_bytes(camera: cameras.Camera) -> int:
    return rawvideo.HEADER_BYTES[rawvideo.FORMAT_VERSION] + camera.width_px * camera.height_px * (1 if camera.bits == 8 else 2)


def swayed(light: np.ndarray, across: float, down: float) -> np.ndarray:
    """The picture that many pixels further on, between pixels too; what leaves at one edge comes in at the other."""
    for axis, by in ((1, across), (0, down)):
        whole = math.floor(by)
        light = (1 - (by - whole)) * np.roll(light, whole, axis) + (by - whole) * np.roll(light, whole + 1, axis)
    return light


def _some(path: Path, camera: cameras.Camera, eye: Eye, first: int, pulses: list[int], states: list[simeyes.State]) -> None:
    """Images of one file, from its image `first` on: one process's part."""
    rng, period = np.random.default_rng([int(eye), pulses[0]]), round(1e9 / camera.rate_hz)
    layout = PixelFormat.MONO8 if camera.bits == 8 else PixelFormat.MONO16
    with open(path, "r+b") as file:
        file.seek(first * record_bytes(camera))
        for pulse, state in zip(pulses, states, strict=True):
            s, far = pulse / camera.rate_hz, SWAY_UM / camera.um_per_px
            light = simeyes.light(camera, simeyes.Eye.macaque(), state)
            image = simeyes.expose(camera, swayed(light, far * math.sin(2 * math.pi * 0.7 * s), far * math.sin(2 * math.pi * 1.1 * s + 1)), rng)
            file.write(rawvideo.pack(rawvideo.Record(
                eye, Barcode.LOW, pulse, pulse, pulse * period, round(camera.exposure_ms * 1e6), camera.width_px, camera.height_px,
                pulse * period, rawvideo.lay_out(image, layout), camera.bits, layout)))


def draw(camera: cameras.Camera, seconds: float, file_s: float, folder: Path, workers: int = 2) -> Drawn:
    """Both eyes, `seconds` long, with the 4th images in files of `file_s`."""
    n, piece = round(seconds * camera.rate_hz), round(file_s * camera.rate_hz)
    fourth, jobs, stretches = [], [], []
    originals: dict[float, list[Path]] = {lost: [] for lost in LOST}  # what the recorder leaves: no 4th image among them
    kept: dict[float, list[Path]] = {lost: [] for lost in LOST}  # the 4th images between them
    for name in ("fourth", "originals"):
        (folder / name).mkdir(parents=True)

    def file(path: Path, eye: Eye, trace: list[simeyes.State], pulses: np.ndarray) -> Path:
        with open(path, "wb") as empty:
            empty.truncate(len(pulses) * record_bytes(camera))
        for at in range(0, len(pulses), 200):
            some = pulses[at:at + 200].tolist()
            jobs.append((path, camera, eye, at, some, [trace[p] for p in some]))
        return path

    for eye, name in ((Eye.LEFT, "left"), (Eye.RIGHT, "right")):
        trace = simmotion.trace(seconds, camera.rate_hz, np.random.default_rng(int(eye)))
        pulses = np.arange(n)
        for k, start in enumerate(range(0, n, piece), 1):
            some = pulses[start:start + piece]
            fourth.append(file(folder / "fourth" / f"{name}-fourth-{k:04}.ximg", eye, trace, some[some % NTH == 0]))
        # The images nearest to a blink, as in a session.
        shut = np.flatnonzero([s.lid_upper_mm < simmotion.LID_UPPER_MM for s in trace])
        after = np.searchsorted(shut, pulses)
        away = np.minimum(*(np.abs(pulses - shut[np.clip(after + step, 0, len(shut) - 1)]) for step in (-1, 0))) if len(shut) else np.zeros(n)
        nearest, taken = pulses[np.argsort(away, kind="stable")], 0
        for k, lost in enumerate(LOST, 1):  # the second share is the first and some more
            upto = round(n * share_of_originals(lost))
            new, taken = np.sort(nearest[taken:upto]), upto
            one = file(folder / "originals" / f"{name}-{k:04}.ximg", eye, trace, new[new % NTH != 0])
            two = folder / "originals" / f"{name}-kept-{k:04}.ximg"
            stretches.append((two, name, new[new % NTH == 0].tolist()))
            for more in LOST[k - 1:]:
                originals[more].append(one)
                kept[more].append(two)

    with ProcessPoolExecutor(workers) as pool:
        for done in [pool.submit(_some, *job) for job in jobs]:
            done.result()
    size = record_bytes(camera)
    for path, name, pulses in stretches:  # copied out of the 4th files unchanged, as `xgaze-copy` will (§14)
        with open(path, "wb") as to:
            for pulse in pulses:
                with open(folder / "fourth" / f"{name}-fourth-{pulse // piece + 1:04}.ximg", "rb") as whole:
                    whole.seek(pulse % piece // NTH * size)  # also where a file begins between two of them
                    to.write(whole.read(size))
    packs, said = {}, {}
    for path in [*fourth, *originals[LOST[-1]], *kept[LOST[-1]]]:
        said[path] = {"format": "xeyes-video", "version": 1, "file": path.name, "eye": path.name.split("-")[0], "bytes": path.stat().st_size,
                      "crc32": f"0x{_crc(path):08x}"}
        _put(path.with_suffix(".json"), said[path])
    for number, (lost, with_fourth) in enumerate(itertools.product(LOST, (False, True)), 1):
        storage = packs[lost, with_fourth] = folder / "storage" / str(number)
        (storage / "video").mkdir(parents=True)
        for path in [*originals[lost], *(fourth if with_fourth else kept[lost])]:
            os.link(path, storage / "video" / path.name)
            _put(storage / "video" / f"{path.stem}.json", said[path] | {"recording": f"drawn-{number}"})
        (storage / "patches.bin").write_bytes(b"")
        _put(storage / "storage.json", {"format": "xeyes-storage", "version": 1, "recording": f"drawn-{number}",
                                        "closed": {"patches.bin": {"bytes": 0, "crc32": "0x00000000"}}})
    return Drawn(camera, seconds, folder, fourth, packs)


def _put(path: Path, said: dict) -> None:
    path.write_text(json.dumps(said), encoding="utf-8")


def _pieces(path: Path) -> Iterator[bytes]:
    with open(path, "rb") as file:
        while some := file.read(8 << 20):
            yield some


def _crc(path: Path) -> int:
    crc = 0
    for some in _pieces(path):
        crc = zlib.crc32(some, crc)
    return crc


def images(camera: cameras.Camera, path: Path, which: Iterable[int] | None = None) -> Iterator[np.ndarray]:
    """A file's images as the finder sees them, the 8 highest bits of each pixel: all, or those of these numbers."""
    size, shape = record_bytes(camera), (camera.height_px, camera.width_px)
    header = rawvideo.HEADER_BYTES[rawvideo.FORMAT_VERSION]
    with open(path, "rb") as file:
        for k in range(path.stat().st_size // size) if which is None else which:
            file.seek(k * size + header)
            pixels = file.read(size - header)
            yield (np.frombuffer(pixels, np.uint8) if camera.bits == 8 else (np.frombuffer(pixels, "<u2") >> (camera.bits - 8)).astype(np.uint8)).reshape(shape)


# The steps ----------------------------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Choice:
    preset: int
    quality: int
    level: int  #: SVT-AV1's `--lp`: how much it does side by side, from 1 to 6, and no count of threads; 0 leaves it to the encoder


def frames_of(camera: cameras.Camera, path: Path, tiny: bool = False) -> int:
    count = path.stat().st_size // record_bytes(camera)
    return -(-count // TINY_NTH) if tiny else count


def _size(camera: cameras.Camera, tiny: bool) -> tuple[int, int]:
    return (camera.width_px // 2, camera.height_px // 2) if tiny else (camera.width_px, camera.height_px)


def shrunken(image: np.ndarray) -> np.ndarray:
    """Half in each direction, the mean of 2 x 2 pixels."""
    high, wide = (size // 2 * 2 for size in image.shape)
    wider = image[:high, :wide].astype(np.uint16)
    rows = wider[::2] + wider[1::2]
    return ((rows[:, ::2] + rows[:, 1::2] + 2) >> 2).astype(np.uint8)


def y4m(camera: cameras.Camera, path: Path, tiny: bool) -> Iterator[bytes | memoryview]:
    """A 4th file as the encoder's program reads it: gray in the only color form it takes, both color planes at 128."""
    wide, high = _size(camera, tiny)
    yield f"YUV4MPEG2 W{wide} H{high} F{FPS}:1 Ip A1:1 C420jpeg\n".encode()
    color = b"\x80" * (2 * ((wide + 1) // 2) * ((high + 1) // 2))
    for image in images(camera, path, range(0, frames_of(camera, path), TINY_NTH) if tiny else None):
        yield b"FRAME\n"
        yield memoryview(np.ascontiguousarray(shrunken(image) if tiny else image)).cast("B")
        yield color


def encode(camera: cameras.Camera, path: Path, video: Path, choice: Choice, tiny: bool) -> None:
    """One 4th file's small copy, or its very small video, with a key frame at the start and once a second."""
    a_second = round(camera.rate_hz / NTH / (TINY_NTH if tiny else 1))
    with tempfile.TemporaryFile() as said:
        run = subprocess.Popen([ENCODER, "-i", "stdin", "-b", video, "--preset", str(choice.preset), "--crf", str(choice.quality), "--keyint", str(a_second),
                                "--lp", str(choice.level), "--progress", "0"], stdin=subprocess.PIPE, stdout=said, stderr=said)
        try:
            with run.stdin as to:
                for some in y4m(camera, path, tiny):
                    to.write(some)
        except BrokenPipeError:
            pass  # it ended early, and says why
        if run.wait() != 0:
            said.seek(0)
            raise SystemExit(f"{ENCODER} ended with {run.returncode}: {said.read().decode(errors='replace')[-600:]}")
    as_given(video, _size(camera, tiny), frames_of(camera, path, tiny))


def as_given(video: Path, size: tuple[int, int], frames: int) -> None:
    """The design leaves both open: whether an image's size and its time stamp go through the encoder as they are."""
    data = video.read_bytes()
    _, _, start, _, wide, high = struct.unpack_from("<4sHH4sHH", data)
    stamps = []
    while start < len(data):
        length, stamp = struct.unpack_from("<IQ", data, start)
        stamps.append(stamp)
        start += 12 + length
    if (wide, high) != size or stamps != list(range(frames)):
        raise SystemExit(f"{ENCODER} changed what it was given: {frames} images of {size} went in, {len(stamps)} of {(wide, high)} came out, "
                         f"with the time stamps {stamps[:4]}... to {stamps[-1:]}")


def decode(camera: cameras.Camera, video: Path, frames: int, tiny: bool = False, keep: Iterable[int] | None = None) -> np.ndarray:
    """Every frame decoded and counted, and those of the numbers in `keep` handed back; all, if it is left out."""
    wide, high = _size(camera, tiny)
    size, keep = wide * high + 2 * ((wide + 1) // 2) * ((high + 1) // 2), set(range(frames) if keep is None else keep)
    kept, count, frame = [], 0, bytearray(size)
    with subprocess.Popen([DECODER, "-q", "-i", video, "--muxer", "yuv", "-o", "-"], stdout=subprocess.PIPE) as run:
        while got := run.stdout.readinto(frame):
            if got < size:
                raise SystemExit(f"{video.name}: the last frame has {got} bytes, not {size}")
            if count in keep:
                kept.append(np.frombuffer(bytes(frame[:wide * high]), np.uint8).reshape(high, wide))
            count += 1
    if run.returncode != 0 or count != frames:
        raise SystemExit(f"{video.name}: {DECODER} ended with {run.returncode} after {count} frames, not {frames}")
    return np.array(kept, np.uint8).reshape(-1, high, wide)


def find(camera: cameras.Camera, shown: Iterable[np.ndarray]) -> dict[str, np.ndarray]:
    """What our finder sees in each image, without the one before it."""
    done = subprocess.run([cable._program("xgaze-find"), "--width", str(camera.width_px), "--height", str(camera.height_px), "--um-per-px", str(camera.um_per_px),
                           "--alone"], input=b"".join(i.tobytes() for i in shown), capture_output=True)
    if done.returncode != 0:
        raise SystemExit(done.stderr.decode(errors="replace"))
    names, *rows = done.stdout.decode().splitlines()
    return dict(zip(names.split(","), np.array([row.split(",") for row in rows], float).reshape(-1, len(names.split(","))).T, strict=True))


def sums(path: Path) -> None:
    """The file against the sum taken as it was recorded, and its name for the copy's description. **BLAKE2b stands in for BLAKE3**, which Python
    has only in our own slow reading."""
    crc, name = 0, hashlib.blake2b()
    for some in _pieces(path):
        crc = zlib.crc32(some, crc)
        name.update(some)
    if json.loads(path.with_suffix(".json").read_text(encoding="utf-8"))["crc32"] != f"0x{crc:08x}":
        raise SystemExit(f"{path.name}: not the bytes that were drawn")


def write(files: Iterable[Path], there: Path) -> None:
    """Each to the second folder, synced, and read back."""
    there.mkdir(parents=True, exist_ok=True)
    for path in files:
        data = path.read_bytes()
        with open(there / path.name, "wb") as to:
            to.write(data)
            to.flush()
            os.fsync(to.fileno())
        if (there / path.name).read_bytes() != data:
            raise SystemExit(f"{path.name}: not the same there")


def read_again(path: Path) -> None:
    """A 4th file once more, whole, against its sum: the last thing before it is deleted."""
    if json.loads(path.with_suffix(".json").read_text(encoding="utf-8"))["crc32"] != f"0x{_crc(path):08x}":
        raise SystemExit(f"{path.name}: not the bytes that were drawn")


def pack(drawn: Drawn, lost: float, with_fourth: bool, there: Path, threads: int) -> tuple[float, int]:
    """One of `packs` with `xgaze-copy`, which packs it, writes it there, reads it back and compares: seconds, and bytes there."""
    copy = cable._program("xgaze-copy")
    there.mkdir(parents=True)
    subprocess.run([copy, "--mark", there], check=True, capture_output=True)
    began = time.perf_counter()
    done = subprocess.run([copy, "--from", drawn.packs[lost, with_fourth], "--to", there / "one", "--keep", "--threads", str(threads)], capture_output=True, text=True)
    took = time.perf_counter() - began
    if done.returncode != 0:
        raise SystemExit(done.stdout + done.stderr)
    return took, sum(p.stat().st_size for p in there.rglob("*.ximz"))


def let_go(*folders: Path) -> bool:
    """Everything in these folders onto the drive and out of memory, so that the next to read it reads the drive; False where a system has no such
    thing. File by file, which needs no rights and leaves the rest of the PC's memory alone."""
    if not hasattr(os, "posix_fadvise"):
        return False
    os.sync()
    for path in [p for folder in folders for p in folder.rglob("*") if p.is_file()]:
        file = os.open(path, os.O_RDONLY)
        try:
            os.posix_fadvise(file, 0, 0, os.POSIX_FADV_DONTNEED)
        finally:
            os.close(file)
    return True


def together(lanes: list[Callable[[], object]]) -> float:
    """All of them at once: the seconds from the first's beginning to the last's end."""
    with ThreadPoolExecutor(len(lanes)) as pool:
        began = time.perf_counter()
        for one in [pool.submit(lane) for lane in lanes]:
            one.result()
        return time.perf_counter() - began


def shared(work: Callable[[Path], object], files: Iterable[Path], at_once: int) -> list[Callable[[], None]]:
    """So many lanes that take the files one by one."""
    waiting: queue.SimpleQueue[Path] = queue.SimpleQueue()
    for path in files:
        waiting.put(path)

    def lane() -> None:
        while True:
            try:
                path = waiting.get_nowait()
            except queue.Empty:
                return
            work(path)

    return [lane] * at_once


# Whether a copy is good enough ------------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Looks:
    looked: int
    both: int  #: pupil, P1 and P4 found in the original and in the copy
    other: int  #: one of the three found in only one of the two
    within: int  #: as §16 has it: the same found, and each difference inside its limit
    differs: dict[str, tuple[float, float]]  #: for each of `LIMITS`, the largest and the median


def compare(original: dict[str, np.ndarray], copy: dict[str, np.ndarray], um_per_px: float) -> Looks:
    def of(found: dict[str, np.ndarray]) -> tuple[np.ndarray, list[np.ndarray]]:
        seen = np.array([np.isfinite(found[f"{what}_x"]) for what in ("pupil", "p1", "p4")])
        places = [um_per_px * (found[f"{a}_{axis}"] - found[f"{b}_{axis}"]) for a, b in (("p1", "p4"), ("pupil", "p1")) for axis in "xy"]
        return seen, [found["long_px"], *places]

    (seen, was), (seen_copy, now) = of(original), of(copy)
    off = np.abs([100 * (now[0] / was[0] - 1), *(b - a for a, b in zip(was[1:], now[1:], strict=True))])
    same = (seen == seen_copy).all(0)
    inside = ~(off > np.array(list(LIMITS.values()))[:, None]).any(0)  # what neither has found differs in nothing
    ends = [(float(one.max()), float(np.median(one))) if len(one := row[np.isfinite(row)]) else (float("nan"),) * 2 for row in off]
    return Looks(seen.shape[1], int((seen & seen_copy).all(0).sum()), int((~same).sum()), int((same & inside).sum()), dict(zip(LIMITS, ends, strict=True)))


# All of it -------------------------------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Trial:
    preset: int
    quality: int
    level: int
    runs: list[Steps]  #: the same choice, timed again
    kb_small: float
    kb_tiny: float
    packed: float  #: an original's size once packed, of what it was
    looked: int
    both: int
    other: int
    within: int
    differs: dict[str, tuple[float, float]]


def try_all(drawn: Drawn, choices: Iterable[Choice], at_once: int, there: Path, repeat: int = 2, pack_threads: int = 1,
            say: Callable[[str], None] = print) -> list[Trial]:
    """Each step alone, and then all of them together, for each choice; then all of it again, so that what else the PC does meanwhile does not
    fall on one choice alone."""
    camera, files, new = drawn.camera, drawn.fourth, itertools.count()
    a_second = round(camera.rate_hz / NTH)
    small, tiny = (sum(frames_of(camera, path, one) for path in files) for one in (False, True))
    first = drawn.packed(LOST[0], False)

    def out(path: Path, folder: Path, kind: str) -> Path:
        return folder / f"{path.stem.replace('fourth', kind)}.ivf"

    def alone(work: Callable[[Path], object]) -> float:
        let_go(drawn.folder)
        return together(shared(work, files, at_once))

    def looked_at(path: Path, folder: Path) -> None:
        """The check as it will be: one image a second."""
        which = range(0, frames_of(camera, path), a_second)
        copies = decode(camera, out(path, folder, "small"), frames_of(camera, path), keep=which)
        find(camera, images(camera, path, which))
        find(camera, copies)

    def every(path: Path, folder: Path, there: Path, choice: Choice, with_fourth: bool) -> None:
        """One 4th file from its sum to its copies on the lab's storage, and to the read before it goes. Packed, it is `xgaze-copy` that reads it."""
        sums(path)
        encode(camera, path, out(path, folder, "small"), choice, tiny=False)
        encode(camera, path, out(path, folder, "tiny"), choice, tiny=True)
        looked_at(path, folder)
        decode(camera, out(path, folder, "tiny"), frames_of(camera, path, True), True, ())
        write([out(path, folder, kind) for kind in ("small", "tiny")], there)
        if not with_fourth:
            read_again(path)

    def compared(folder: Path) -> tuple[float, Looks]:
        """The finder's speed, and what it makes of the copies: ten images a second."""
        pairs = []
        for path in files:
            which = range(0, frames_of(camera, path), a_second // LOOKS_PER_S)
            pairs.append((list(images(camera, path, which)), decode(camera, out(path, folder, "small"), frames_of(camera, path), keep=which)))
        began = time.perf_counter()
        found = [(find(camera, was), find(camera, now)) for was, now in pairs]
        speed = 2 * sum(len(was) for was, _ in pairs) / (time.perf_counter() - began)
        joined = [{name: np.concatenate([one[side][name] for one in found]) for name in found[0][side]} for side in (0, 1)]
        return speed, compare(*joined, camera.um_per_px)

    def timed(choice: Choice, fixed: dict[str, float]) -> tuple[Steps, list[float], Looks]:
        folder, speed = drawn.folder / f"made-{next(new)}", dict(fixed)
        folder.mkdir()
        speed["encode small"] = small / alone(lambda p: encode(camera, p, out(p, folder, "small"), choice, tiny=False))
        speed["encode very small"] = tiny / alone(lambda p: encode(camera, p, out(p, folder, "tiny"), choice, tiny=True))
        speed["decode small"] = small / alone(lambda p: decode(camera, out(p, folder, "small"), frames_of(camera, p), keep=()))
        speed["decode very small"] = tiny / alone(lambda p: decode(camera, out(p, folder, "tiny"), frames_of(camera, p, True), True, ()))
        copies = there / f"alone-{next(new)}"
        speed["write"] = small / alone(lambda p: write([out(p, folder, "small"), out(p, folder, "tiny")], copies))
        speed["find"], looks = compared(folder)
        kb = [sum(out(p, folder, kind).stat().st_size for p in files) / count / 1e3 for kind, count in (("small", small), ("tiny", tiny))]
        ran: dict[bool, dict[float, float]] = {False: {}, True: {}}
        for lost, with_fourth in drawn.packs:
            again, sent = drawn.folder / f"made-{next(new)}", there / f"together-{next(new)}"
            again.mkdir()
            work = partial(every, folder=again, there=sent / "copies", choice=choice, with_fourth=with_fourth)
            let_go(drawn.folder)
            ran[with_fourth][lost] = together([partial(pack, drawn, lost, with_fourth, sent / "lab", pack_threads), *shared(work, files, at_once)]) / drawn.seconds
            shutil.rmtree(again)
            shutil.rmtree(sent)
        shutil.rmtree(folder)
        shutil.rmtree(copies)
        return Steps(camera.rate_hz, speed, ran[False], ran[True]), kb, looks

    choices, got, packed = list(choices), {}, 0.0
    for turn in range(repeat):
        let_go(drawn.folder)
        lab = there / f"alone-{next(new)}"
        took, stored = pack(drawn, LOST[0], False, lab, pack_threads)
        shutil.rmtree(lab)
        packed = stored / sum(p.stat().st_size for p in first)
        fixed = {"pack": sum(frames_of(camera, p) for p in first) / took, "sums": small / alone(sums), "read again": small / alone(read_again)}
        say(f"turn {turn + 1}: {fixed}")
        for choice in choices:
            got.setdefault(choice, []).append(timed(choice, fixed))
            say(f"{choice}: {got[choice][-1]}")
    return [Trial(choice.preset, choice.quality, choice.level, [steps for steps, _, _ in some], *some[0][1], packed, **vars(some[0][2]))
            for choice, some in got.items()]


# The record --------------------------------------------------------------------------------------------------------------------


def between(values: Iterable[float | None], unit: str = " h", digits: int = 1) -> str:
    """The least and the most of what was measured more than once."""
    some = [f"{v:,.{digits}f}" for v in sorted(v for v in values if v is not None)]
    if not some:
        return "not measured"
    return (some[0] if some[0] == some[-1] else f"{some[0]} to {some[-1]}") + unit


def table(trials: list[Trial]) -> str:
    """A day's hours for each trial, the figure that decides first."""
    lines = [f"| Preset, quality, encoder level | kB an image | Time lost | **Together, every 4th image packed too** | Together, after the one-time test | "
             f"One after another, after the test | Slowest step |\n|{'---|' * 7}"]
    for t in trials:
        for lost in LOST:
            days = [day(run, DAY_H, lost) for run in t.runs]
            slowest = max(STEPS, key=lambda step: sum(one.steps[step] for one in days))
            lines.append(f"| {t.preset}, {t.quality}, {t.level} | {t.kb_small:.1f}{'' if t.kb_small >= DESIGN_KB else ' (too few)'} | {lost:.0%} lost | "
                         f"**{between(one.with_fourth for one in days)}** | {between(one.together for one in days)} | {between(one.apart for one in days)} | "
                         f"{slowest}, {between(one.steps[slowest] for one in days)} |")
    return "\n".join(lines)


def what_is_packed(rate_hz: float) -> str:
    """The sum behind the columns, for a day."""
    lines = [f"| Time lost | The recorder's originals | 4th images copied out of their stretches | **Packed after the test** | The other 4th images | **Packed with every 4th image** |\n|{'---|' * 6}"]
    images = 2 * DAY_H * 3600 * rate_hz
    for lost in LOST:
        one = day(Steps(rate_hz, dict.fromkeys(STEPS, 1.0), {}), DAY_H, lost)
        parts = (one.originals - one.stretches, one.stretches, one.originals, one.fourth - one.stretches, one.kept)
        cells = [f"{part / images:.1%} ({part / 1e6:.1f} million)" for part in parts]
        lines.append(f"| {lost:.0%} | " + " | ".join(cells) + " |")
    return "\n".join(lines)


def report(trials: list[Trial], args: argparse.Namespace, before: float, encoder: str, decoder: str) -> str:
    speeds = "\n".join(f"| {t.preset}, {t.quality}, {t.level} | " + " | ".join(between((run.alone[s] for run in t.runs), "", 0) for s in STEPS) + " |" for t in trials)
    copies = "\n".join(f"| {t.preset}, {t.quality}, {t.level} | {t.kb_small:.2f} | {t.kb_tiny:.2f} | " +
                       " | ".join(f"{most:.2f} / {middle:.2f}" for most, middle in t.differs.values()) + f" | {t.within} of {t.looked} | {t.other} |" for t in trials)
    trial = "" if args.tracker_pc else """**A trial of the tool, not the tracker PC: a development machine's time is not the tracker PC's, and nothing here says which PC to buy.** It shows
that the tool and the steps work.

"""
    if args.tracker_pc and before > QUIET:
        trial = f"**Something else ran on this PC: its load was {before:.1f} before this began. Time it again with nothing else running.**\n\n"
    seconds, fourth = args.minutes * 60, 2 * DAY_H * 3600 * args.rate / NTH
    cold = ("Before each step that is timed, what had been written or read was put on the drive and let go of from memory, file by file (`posix_fadvise`)."
            if hasattr(os, "posix_fadvise") else "**What was read lay in memory: this system has no way to let go of it, so no figure here has the drive in it.**")
    return f"""# How long the work after a session takes ({args.date}, {args.machine})

{trial}**The images are simulated: sizes and packing on real eyes will differ,** and with them the speeds, and so may the quality number at which a copy is good
enough.

## An {DAY_H}-hour day

The TARGET is all of it within {TARGET_H} hours, on the tracker PC: {fourth / 1e6:.1f} million 4th images, both eyes, about {fourth / TARGET_H / 3600:.0f} a second.
**Held against the {TARGET_H} hours is the column "Together, every 4th image packed too"**: so it is for every session until the one-time test has passed, and always for one at `original`.

{table(trials)}

- **Judge by a row with at least {DESIGN_KB} kB an image,** the least that the design reckons with. "Too few" marks the others: real skin and iris change from image to image in ways that the
  simulated ones do not (here the whole picture sways by {SWAY_UM} µm and the iris turns with the eye), so a high quality number leaves out nearly everything, and its size and hours are likely too good.
- **Together** was timed as one and is multiplied up from {seconds:g} s of recording. "One after another" is a sum, from each step's speed alone.
- Each choice was timed {len(trials[0].runs)} times: the least and the most.

What is packed and sent in a day, of all images. 4th images in a kept stretch are copied out of the 4th file before it is replaced, and are originals from then on:

{what_is_packed(args.rate)}

## Each step alone, images a second

Each step's own images: a very small video has every {TINY_NTH}th 4th image, and the finder looks at one image a second, twice. "Read again" is a 4th file's last read before it is deleted, in the runs after the test only.

| Preset, quality, encoder level | {" | ".join(STEPS)} |
|{"---|" * (len(STEPS) + 1)}
{speeds}

## The copies

Differences are the largest / the median. "Good" is as the design's §16 has it: the same found, and every difference inside its limit.

| Preset, quality, encoder level | kB an image, small | very small | {" | ".join(f"{name} (limit {limit:g})" for name, limit in LIMITS.items())} | Good | Found in one only |
|{"---|" * (len(LIMITS) + 5)}
{copies}

- **What:** two simulated eyes, {seconds:g} s of each, {args.width} x {args.height} pixels, {args.bits} bits, {args.rate} a second, with noise, blinks, gaze that moves and that sway; 4th images in files of
  {min(args.file_seconds, seconds):g} s, {args.at_once} worked on at once. An original packs to {trials[0].packed:.0%} of its size. {LOOKS_PER_S} images a second were compared; the check that is timed has one.
- **With:** {encoder}; dav1d {decoder}; `xgaze-copy`, packing with {args.pack_threads} thread{'s' if args.pack_threads > 1 else ''}, and `xgaze-find` of this build. Python stands between them, as it will not in `xgaze-copy`: what it costs is in the figures.
  "Encoder level" is SVT-AV1's `--lp`, how much it does side by side and no count of threads; 0 is its own choice. BLAKE2b stands in for BLAKE3.
- **Every image's size and time stamp came back from the encoder as it was given.** It is told {FPS} images a second, since it takes no more than 240.
- {cold}
- **Not in it:** a network, unless the second folder is on one; copying the 4th images of kept stretches out, reading them back and comparing them; keeping one whole image a second; the tables of rows and
  their comparison with `live.bin`; the very small video's gray levels against the original; `DONE`'s and `VIDEO_DONE`'s sums; the start's 2 minutes and the end's 30 s, which are kept whole; patches; deleting.
{cable.conditions(before, "tools/measure_after.py")} The numbers: `{args.date}-after-a-session.json`.
- It could use {_cores()} cores. {args.note}
"""


def version_of(name: str) -> str:
    """What the program says of itself, on whichever of the two it says it."""
    said = subprocess.run([name, "--version"], capture_output=True, text=True)
    return (said.stdout + said.stderr).strip().split("\n")[0] or "of no known version"


def _cores() -> int:
    return len(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else os.cpu_count()


def arguments(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--machine", required=True, help="the kind of machine, never its name: dev-mac, tracker-pc")
    parser.add_argument("--here", type=Path, required=True)
    parser.add_argument("--there", type=Path, required=True)
    parser.add_argument("--minutes", type=float, default=2)
    parser.add_argument("--file-seconds", type=float, default=60, help="how much a 4th file holds (default: %(default)s, as a session's)")
    for name, default in (("width", 1200), ("height", 478), ("rate", 1000)):
        parser.add_argument(f"--{name}", type=int, default=default, help="(default: %(default)s)")
    parser.add_argument("--bits", type=int, default=8, choices=(8, 10, 12))
    parser.add_argument("--presets", type=int, nargs="+", default=[8, 10, 12], help="SVT-AV1's: a higher one is quicker (default: 8 10 12)")
    parser.add_argument("--qualities", type=int, nargs="+", default=[20, 35], help="SVT-AV1's `--crf`: a lower one is better (default: 20 35)")
    parser.add_argument("--levels", type=int, nargs="+", default=[0], help="SVT-AV1's `--lp`, a level from 1 to 6 and no count of threads, 0 its own choice (default: 0)")
    parser.add_argument("--pack-threads", type=int, default=min(max(_cores() // 2, 1), 8), help="xgaze-copy's (default: half of the cores, 8 at most, as its own)")
    parser.add_argument("--repeat", type=int, default=2, help="how often each choice is timed, 2 at least (default: %(default)s)")
    parser.add_argument("--at-once", type=int, default=2, help="how many 4th files are worked on at the same time (default: %(default)s)")
    parser.add_argument("--workers", type=int, default=max(1, _cores() - 1), help="processes that draw (default: all cores but one)")
    parser.add_argument("--tracker-pc", action="store_true", help="this is the PC that a session is recorded on, and nothing else runs on it")
    parser.add_argument("--note", default="", help="a sentence for the record: never a name or an address")
    parser.add_argument("--date", default=datetime.date.today().isoformat())
    args = parser.parse_args(argv)
    if args.machine.lower() in {platform.node().lower(), platform.node().split(".")[0].lower()}:
        parser.error("--machine is the kind of machine, never its name: records are public")
    if args.rate % (NTH * LOOKS_PER_S) or args.rate < 400:
        parser.error(f"--rate is a multiple of {NTH * LOOKS_PER_S}, from 400 up")
    if args.repeat < 2:
        parser.error("--repeat is 2 at least: one time alone does not say how far it can be trusted")
    if args.tracker_pc and args.minutes < 2:
        parser.error("--tracker-pc is 2 minutes at least: in less, starting the programs counts for too much")
    return args


def main(argv: list[str] | None = None) -> None:
    args = arguments(argv)
    for name, package in PACKAGE.items():
        if shutil.which(name) is None:
            raise SystemExit(f"{name} is not on this machine's PATH: install {package}. docs/dependencies.md says which version, and how")
    build = cable._build()
    if args.tracker_pc and build != "Release":
        raise SystemExit(f"this build is {build or 'of no type'}, not Release: it says nothing of the tracker PC. Build it as the README says")
    for folder in (args.here, args.there):
        if folder.exists():
            raise SystemExit(f"{folder} is there already: give a new folder, for it is removed at the end")
    encoder, decoder = map(version_of, (ENCODER, DECODER))
    before = os.getloadavg()[0]
    if args.tracker_pc and before > QUIET:
        print(f"WARNING: something else runs on this PC: its load is {before:.1f}. The record will say so", file=sys.stderr, flush=True)
    choices = [Choice(*one) for one in itertools.product(args.presets, args.qualities, args.levels)]
    try:
        drawn = draw(camera_of(args), args.minutes * 60, args.file_seconds, args.here, args.workers)
        trials = try_all(drawn, choices, args.at_once, args.there, args.repeat, args.pack_threads, lambda line: print(line, flush=True))
    finally:
        shutil.rmtree(args.here, ignore_errors=True)
        shutil.rmtree(args.there, ignore_errors=True)
    folder = cable.RECORDS / args.machine
    folder.mkdir(parents=True, exist_ok=True)
    (folder / f"{args.date}-after-a-session.json").write_text(json.dumps([asdict(t) for t in trials], indent=1) + "\n", encoding="utf-8")
    (folder / f"{args.date}-after-a-session.md").write_text(report(trials, args, before, encoder, decoder), encoding="utf-8")
    print(folder / f"{args.date}-after-a-session.md")


if __name__ == "__main__":
    main()
