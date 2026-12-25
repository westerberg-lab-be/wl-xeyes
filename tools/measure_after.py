#!/usr/bin/env python3
"""How long the work after a session takes, step by step and all of it together, and the record of it.

    python tools/measure_after.py --machine KIND --here FOLDER --there FOLDER [--minutes 2] [--width 1200 --height 478 --rate 1000 --bits 8]
        [--presets 8 10 12] [--qualities 20 35] [--threads 0] [--at-once 2] [--tracker-pc]

`--here` is a new folder on the drive that holds a session's video, `--there` one on the lab's storage, or on whatever stands in for it. Both
are removed at the end. **Two minutes at the size above need about 120 GB here and half of that there**, and an hour or more of one core for each minute to draw them.
Build first, optimized (README), and have SVT-AV1 and dav1d (`docs/dependencies.md`).

It draws two simulated eyes, with noise, blinks and gaze that moves: every 4th image, in files of a minute as a session leaves them, and as many
originals as are kept when 21 and 35 % of the time are lost to blinks. Then it does what version 2 of the files has to be done after a session
(`docs/superpowers/specs/2026-12-23-files-v2-design.md`, §15, §16, §23): **each step alone, then all together**, for each preset, quality and
number of threads. It writes `docs/measurements/<machine>/<date>-after-a-session.md`, and every number beside it as `.json`.

**What it says is about that machine only,** and about simulated images. `--tracker-pc` says that it is the PC a session is recorded on, with nothing
else running; without it the record calls itself a trial of the tool.
"""

from __future__ import annotations

import argparse
import datetime
import hashlib
import itertools
import json
import os
import platform
import queue
import shutil
import struct
import subprocess
import tempfile
import time
import zlib
from collections.abc import Callable, Iterable, Iterator
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from dataclasses import asdict, dataclass, replace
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
LOOKS_PER_S = 10  #: images compared for the record's differences. The check itself looks at one a second
FPS = 60  #: said to the encoder, which takes no more than 240. It has no say in anything: a frame is known by its place in the file
STEPS = ("sums", "encode small", "encode very small", "decode small", "decode very small", "find", "write", "pack")
#: The design's §16: 0.1 degrees of a macaque's eye.
LIMITS = {"pupil, %": 1.0, "fine sideways, µm": 12.2, "fine up and down, µm": 9.8, "coarse sideways, µm": 7.6, "coarse up and down, µm": 6.1}


# The sum for a day -----------------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Steps:
    """What was measured. `alone`: each step by itself, in images a second, counting the images that step has to do with. `together`: for a
    part of the time lost, the seconds that all of the work took for each second recorded."""

    rate_hz: float
    alone: dict[str, float]
    together: dict[float, float]


@dataclass(frozen=True)
class Hours:
    """A day's work. `apart`: the steps one after another; `apart_with_fourth`: the same while the 4th images are packed and sent too, as they
    are until the one-time test has passed. `together`: as measured, or None for a share that was not."""

    fourth: int  #: images, both eyes
    originals: int
    kept: int  #: either, none counted twice
    steps: dict[str, float]
    apart: float
    apart_with_fourth: float
    together: float | None
    slowest: str


def share_of_originals(lost: float) -> float:
    """Of all images: those near a blink or a loss, and the regular checks in the rest."""
    return lost + (1 - lost) * CHECKS


def day(record: Steps, hours: float, lost: float) -> Hours:
    """The hours of work that `hours` of recording leave, at the speeds of `record`, with that part of the time lost."""
    images = 2 * hours * 3600 * record.rate_hz
    originals, fourth, whole = images * share_of_originals(lost), images / NTH, 2 * hours * 3600
    kept = originals + (images - originals) / NTH
    count = {"sums": fourth, "encode small": fourth, "encode very small": fourth / TINY_NTH, "decode small": fourth, "decode very small": fourth / TINY_NTH,
             "find": 2 * whole, "write": fourth, "pack": originals + whole}
    steps = {name: count[name] / record.alone[name] / 3600 for name in STEPS}
    apart, together = sum(steps.values()), record.together.get(lost)
    return Hours(round(fourth), round(originals), round(kept), steps, apart, apart + (kept - originals) / record.alone["pack"] / 3600,
                 None if together is None else together * hours, max(steps, key=steps.__getitem__))


# What is drawn ---------------------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Drawn:
    """Two eyes' images on the drive: `fourth`, a file of each eye for each piece of the time, and `originals`, those of recording 1, with the
    first of `LOST`, and of recording 2, with the second, as `xgaze-copy` takes them."""

    camera: cameras.Camera
    seconds: float
    folder: Path
    fourth: list[Path]
    originals: list[Path]


def camera_of(args: argparse.Namespace) -> cameras.Camera:
    """The example camera at another size, rate and depth: a deeper one splits the same light into finer steps."""
    example = cameras.load(cable.ROOT / "cameras" / "example.toml")
    return replace(example, width_px=args.width, height_px=args.height, rate_hz=float(args.rate), bits=args.bits,
                   dn_per_e=example.dn_per_e * 2 ** (args.bits - 8))


def record_bytes(camera: cameras.Camera) -> int:
    return rawvideo.HEADER_BYTES[rawvideo.FORMAT_VERSION] + camera.width_px * camera.height_px * (1 if camera.bits == 8 else 2)


def _some(path: Path, camera: cameras.Camera, eye: Eye, first: int, pulses: list[int], states: list[simeyes.State]) -> None:
    """Images of one file, from its image `first` on: one process's part."""
    rng, period = np.random.default_rng([int(eye), pulses[0]]), round(1e9 / camera.rate_hz)
    layout = PixelFormat.MONO8 if camera.bits == 8 else PixelFormat.MONO16
    with open(path, "r+b") as file:
        file.seek(first * record_bytes(camera))
        for pulse, state in zip(pulses, states, strict=True):
            image = simeyes.render(camera, simeyes.Eye.macaque(), state, rng)[0]
            file.write(rawvideo.pack(rawvideo.Record(
                eye, Barcode.LOW, pulse, pulse, pulse * period, round(camera.exposure_ms * 1e6), camera.width_px, camera.height_px,
                pulse * period, rawvideo.lay_out(image, layout), camera.bits, layout)))


def draw(camera: cameras.Camera, seconds: float, file_s: float, folder: Path, workers: int = 2) -> Drawn:
    """Both eyes, `seconds` long, with the 4th images in files of `file_s`."""
    n, piece = round(seconds * camera.rate_hz), round(file_s * camera.rate_hz)
    fourth, jobs, originals = [], [], []
    (folder / "fourth").mkdir(parents=True)
    for number in (1, 2):
        (folder / "storage" / str(number) / "video").mkdir(parents=True)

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
        # The images nearest to a blink, as in a session, and not those that are 4th images already.
        shut = np.flatnonzero([s.lid_upper_mm < simmotion.LID_UPPER_MM for s in trace])
        others = pulses[pulses % NTH != 0]
        after = np.searchsorted(shut, others)
        away = np.minimum(*(np.abs(others - shut[np.clip(after + step, 0, len(shut) - 1)]) for step in (-1, 0))) if len(shut) else np.zeros(len(others))
        nearest = others[np.argsort(away, kind="stable")]
        less, more = (round(n * share_of_originals(lost)) for lost in LOST)
        video = [folder / "storage" / str(number) / "video" for number in (1, 2)]
        originals.append(file(video[0] / f"{name}-0001.ximg", eye, trace, np.sort(nearest[:less])))
        originals.append(video[1] / f"{name}-0001.ximg")
        os.link(originals[-2], originals[-1])
        originals.append(file(video[1] / f"{name}-0002.ximg", eye, trace, np.sort(nearest[less:more])))

    with ProcessPoolExecutor(workers) as pool:
        for done in [pool.submit(_some, *job) for job in jobs]:
            done.result()
    for path in [*fourth, *originals]:
        number = path.parent.parent.name
        _put(path.with_suffix(".json"), {"format": "xeyes-video", "version": 1, "recording": f"drawn-{number}", "file": path.name,
                                         "eye": path.name.split("-")[0], "bytes": path.stat().st_size, "crc32": f"0x{_crc(path):08x}"})
    for number in (1, 2):
        storage = folder / "storage" / str(number)
        (storage / "patches.bin").write_bytes(b"")
        _put(storage / "storage.json", {"format": "xeyes-storage", "version": 1, "recording": f"drawn-{number}",
                                        "closed": {"patches.bin": {"bytes": 0, "crc32": "0x00000000"}}})
    return Drawn(camera, seconds, folder, fourth, originals)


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
    threads: int  #: SVT-AV1's `--lp`: a level from 1 to 6 and no count of threads; 0 leaves it to the encoder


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
                                "--lp", str(choice.threads), "--progress", "0"], stdin=subprocess.PIPE, stdout=said, stderr=said)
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


def pack(drawn: Drawn, number: int, there: Path) -> tuple[float, int]:
    """That recording's originals with `xgaze-copy`, which packs them, writes them there, reads them back and compares: seconds, and bytes there."""
    copy = cable._program("xgaze-copy")
    there.mkdir(parents=True)
    subprocess.run([copy, "--mark", there], check=True, capture_output=True)
    began = time.perf_counter()
    done = subprocess.run([copy, "--from", drawn.folder / "storage" / str(number), "--to", there / "one", "--keep"], capture_output=True, text=True)
    took = time.perf_counter() - began
    if done.returncode != 0:
        raise SystemExit(done.stdout + done.stderr)
    return took, sum(p.stat().st_size for p in there.rglob("*.ximz"))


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
    threads: int
    steps: Steps
    kb_small: float
    kb_tiny: float
    packed: float  #: an original's size once packed, of what it was
    looked: int
    both: int
    other: int
    within: int
    differs: dict[str, tuple[float, float]]


def try_all(drawn: Drawn, choices: Iterable[Choice], at_once: int, there: Path, say: Callable[[str], None] = print) -> list[Trial]:
    """Each step alone, and then all of them together, for each choice."""
    camera, files, new = drawn.camera, drawn.fourth, itertools.count()
    a_second = round(camera.rate_hz / NTH)
    small, tiny = (sum(frames_of(camera, path, one) for path in files) for one in (False, True))
    first = [p for p in drawn.originals if p.parent.parent.name == "1"]
    took, stored = pack(drawn, 1, there / f"alone-{next(new)}")
    fixed = {"pack": sum(frames_of(camera, p) for p in first) / took, "sums": small / together(shared(sums, files, at_once))}
    packed = stored / sum(p.stat().st_size for p in first)
    say(f"packing and sums: {fixed}")

    def out(path: Path, folder: Path, kind: str) -> Path:
        return folder / f"{path.stem.replace('fourth', kind)}.ivf"

    def looked_at(path: Path, folder: Path, a_second_looks: int) -> tuple[dict[str, np.ndarray], dict[str, np.ndarray]]:
        which = range(0, frames_of(camera, path), a_second // a_second_looks)
        copies = decode(camera, out(path, folder, "small"), frames_of(camera, path), keep=which)
        return find(camera, images(camera, path, which)), find(camera, copies)

    trials = []
    for choice in choices:
        folder = drawn.folder / f"made-{next(new)}"
        folder.mkdir()

        def alone(work: Callable[[Path], object]) -> float:
            return together(shared(work, files, at_once))

        def every(path: Path, folder: Path, there: Path, choice: Choice) -> None:
            """One 4th file from its sum to its copies on the lab's storage."""
            sums(path)
            encode(camera, path, out(path, folder, "small"), choice, tiny=False)
            encode(camera, path, out(path, folder, "tiny"), choice, tiny=True)
            looked_at(path, folder, 1)
            decode(camera, out(path, folder, "tiny"), frames_of(camera, path, True), True, ())
            write([out(path, folder, kind) for kind in ("small", "tiny")], there)

        speed = dict(fixed)
        speed["encode small"] = small / alone(lambda p, f=folder, c=choice: encode(camera, p, out(p, f, "small"), c, tiny=False))
        speed["encode very small"] = tiny / alone(lambda p, f=folder, c=choice: encode(camera, p, out(p, f, "tiny"), c, tiny=True))
        speed["decode small"] = small / alone(lambda p, f=folder: decode(camera, out(p, f, "small"), frames_of(camera, p), keep=()))
        speed["decode very small"] = tiny / alone(lambda p, f=folder: decode(camera, out(p, f, "tiny"), frames_of(camera, p, True), True, ()))
        speed["write"] = small / alone(lambda p, f=folder, t=there / f"alone-{next(new)}": write([out(p, f, "small"), out(p, f, "tiny")], t))
        kb = [sum(out(p, folder, kind).stat().st_size for p in files) / count / 1e3 for kind, count in (("small", small), ("tiny", tiny))]

        shown = {p: list(range(0, frames_of(camera, p), a_second // LOOKS_PER_S)) for p in files}
        pairs = [(list(images(camera, p, which)), decode(camera, out(p, folder, "small"), frames_of(camera, p), keep=which)) for p, which in shown.items()]
        began = time.perf_counter()
        found = [(find(camera, was), find(camera, now)) for was, now in pairs]
        speed["find"] = 2 * sum(map(len, shown.values())) / (time.perf_counter() - began)
        joined = [{name: np.concatenate([one[side][name] for one in found]) for name in found[0][side]} for side in (0, 1)]
        looks = compare(*joined, camera.um_per_px)

        ran = {}
        for number, lost in enumerate(LOST, 1):
            again, sent = drawn.folder / f"made-{next(new)}", there / f"together-{next(new)}"
            again.mkdir()
            lanes = shared(lambda p, f=again, t=sent / "copies", c=choice: every(p, f, t, c), files, at_once)
            ran[lost] = together([lambda n=number, t=sent / "lab": pack(drawn, n, t), *lanes]) / drawn.seconds
            shutil.rmtree(again)
            shutil.rmtree(sent)
        trials.append(Trial(choice.preset, choice.quality, choice.threads, Steps(camera.rate_hz, speed, ran), *kb, packed, **vars(looks)))
        shutil.rmtree(folder)
        say(f"{choice}: {trials[-1]}")
    return trials


# The record --------------------------------------------------------------------------------------------------------------------


def table(trials: list[Trial]) -> str:
    """A day's hours for each trial."""
    def hours(value: float | None) -> str:
        return "not measured" if value is None else f"{value:.1f} h"

    lines = [f"| Preset, quality, threads | Time lost | All together | One after another | The same, 4th images packed too | Slowest step |\n|{'---|' * 6}"]
    for t in trials:
        for lost in LOST:
            one = day(t.steps, DAY_H, lost)
            lines.append(f"| {t.preset}, {t.quality}, {t.threads} | {lost:.0%} lost | {hours(one.together)} | {hours(one.apart)} | {hours(one.apart_with_fourth)} | "
                         f"**{one.slowest}**, {hours(one.steps[one.slowest])} |")
    return "\n".join(lines)


def report(trials: list[Trial], args: argparse.Namespace, before: float, encoder: str, decoder: str) -> str:
    speeds = "\n".join(f"| {t.preset}, {t.quality}, {t.threads} | " + " | ".join(f"{t.steps.alone[s]:,.0f}" for s in STEPS) + " |" for t in trials)
    copies = "\n".join(f"| {t.preset}, {t.quality}, {t.threads} | {t.kb_small:.2f} | {t.kb_tiny:.2f} | " +
                       " | ".join(f"{most:.2f} / {middle:.2f}" for most, middle in t.differs.values()) + f" | {t.within} of {t.looked} | {t.other} |" for t in trials)
    trial = "" if args.tracker_pc else """**A trial of the tool, not the tracker PC: a development machine's time is not the tracker PC's, and nothing here says which PC to buy.** It shows
that the tool and the steps work.

"""
    seconds = args.minutes * 60
    return f"""# How long the work after a session takes ({args.date}, {args.machine})

{trial}**The images are simulated: sizes and packing on real eyes will differ,** and with them the speeds, and so may the quality number at which a copy is good
enough.

## An {DAY_H}-hour day

The TARGET is all of it within {TARGET_H} hours, on the tracker PC: about 290 4th images a second. {2 * DAY_H * 3600 * args.rate / NTH / 1e6:.1f} million 4th images, both eyes.

{table(trials)}

- **All together** was timed as one, with that share of originals, and is multiplied up from {seconds:g} s of recording. "One after another" is a sum, from each step's speed alone.
- **"4th images packed too"** is the time until the one-time test has passed, when they are all sent. It is a sum too: no run had them.

## Each step alone, images a second

Each step's own images: a very small video has every {TINY_NTH}th 4th image, and the finder looks at one image a second, twice.

| Preset, quality, threads | {" | ".join(STEPS)} |
|{"---|" * (len(STEPS) + 1)}
{speeds}

## The copies

Differences are the largest / the median. "Good" is as the design's §16 has it: the same found, and every difference inside its limit.

| Preset, quality, threads | kB an image, small | very small | {" | ".join(f"{name} (limit {limit:g})" for name, limit in LIMITS.items())} | Good | Found in one only |
|{"---|" * (len(LIMITS) + 5)}
{copies}

- **What:** two simulated eyes, {seconds:g} s of each, {args.width} x {args.height} pixels, {args.bits} bits, {args.rate} a second, with noise, blinks and gaze that moves; 4th images in files of
  {min(args.file_seconds, seconds):g} s, {args.at_once} worked on at once. An original packs to {trials[0].packed:.0%} of its size. {LOOKS_PER_S} images a second were compared; the check that is timed has one.
- **With:** {encoder}; dav1d {decoder}; `xgaze-copy` and `xgaze-find` of this build. Python stands between them, as it will not in `xgaze-copy`: what it costs is in the figures.
  "Threads" is the encoder's own level (`--lp`), 0 its own choice. BLAKE2b stands in for BLAKE3.
- **Every image's size and time stamp came back from the encoder as it was given.** It is told {FPS} images a second, since it takes no more than 240.
- **Not in it:** a network, and the drive's own speed where what was drawn still lay in memory.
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
    parser.add_argument("--threads", type=int, nargs="+", default=[0], help="SVT-AV1's `--lp`, a level from 1 to 6, 0 its own choice (default: 0)")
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
    return args


def main(argv: list[str] | None = None) -> None:
    args = arguments(argv)
    for name, package in PACKAGE.items():
        if shutil.which(name) is None:
            raise SystemExit(f"{name} is not on this machine's PATH: install {package}. docs/dependencies.md says which version, and how")
    cable._build()
    for folder in (args.here, args.there):
        if folder.exists():
            raise SystemExit(f"{folder} is there already: give a new folder, for it is removed at the end")
    encoder, decoder = map(version_of, (ENCODER, DECODER))
    before = os.getloadavg()[0]
    choices = [Choice(*one) for one in itertools.product(args.presets, args.qualities, args.threads)]
    try:
        drawn = draw(camera_of(args), args.minutes * 60, args.file_seconds, args.here, args.workers)
        trials = try_all(drawn, choices, args.at_once, args.there, lambda line: print(line, flush=True))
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
