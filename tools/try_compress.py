#!/usr/bin/env python3
"""Which compressor, and what to take off the images before it: sizes and speeds on simulated video, and the record of it.

    python tools/try_compress.py --machine dev-mac

Every way is lossless, and each result is unpacked and compared. zlib, bz2, LZMA and zstd come with Python (zstd from 3.14 on, before that
with `backports.zstd`). JPEG-LS, JPEG XL, PNG and LZ4 are tried if `imagecodecs` can be imported: `pip install imagecodecs` in an environment
for this alone, for the project does not need it. Speeds are one thread's, through Python's bindings.
"""

from __future__ import annotations

import argparse
import bz2
import datetime
import lzma
import os
import time
import zlib
from collections.abc import Callable
from dataclasses import replace

import cable
import numpy as np

from wl_xeyes import cameras, simeyes, simmotion

try:
    from compression import zstd
except ModuleNotFoundError:
    from backports import zstd
try:
    import imagecodecs
except ModuleNotFoundError:
    imagecodecs = None

BLOCK = 32
Taken = tuple[np.ndarray, Callable[[np.ndarray], np.ndarray]]


def pictures(seed: int = 5) -> dict[str, np.ndarray]:
    """Four blocks of whole-size pictures, 1000 a second, of an eye that looks, makes a saccade, or blinks; and one at twice the camera's gain."""
    camera = cameras.load(cable.ROOT / "cameras" / "example.toml")
    rng = np.random.default_rng(seed)
    trace = simmotion.trace(60, camera.rate_hz, rng)
    lid = np.array([s.lid_upper_mm for s in trace])
    gaze = np.array([s.az_deg for s in trace])
    blink = int(np.flatnonzero(lid < simmotion.LID_UPPER_MM - 1)[0])
    saccade = int(np.argmax(np.abs(np.diff(gaze))))
    n = 2 * BLOCK

    def drawn(start: int, camera=camera) -> np.ndarray:
        return np.stack([simeyes.render(camera, simeyes.Eye(), state, rng)[0] for state in trace[start : start + n]])

    return {"looking": drawn(2000), "saccade": drawn(saccade - n // 2), "blink": drawn(blink - n // 4),
            "looking, twice the gain": drawn(2000, replace(camera, dn_per_e=2 * camera.dn_per_e))}


def as_they_are(images: np.ndarray) -> Taken:
    return images, lambda less: less


def less_the_left(images: np.ndarray) -> Taken:
    return np.diff(images, axis=2, prepend=np.uint8(0)), lambda less: np.cumsum(less, axis=2, dtype=np.uint8)


def less_the_one_before(images: np.ndarray) -> Taken:
    return np.diff(images, axis=0, prepend=np.uint8(0)), lambda less: np.cumsum(less, axis=0, dtype=np.uint8)


def less_their_mean(images: np.ndarray) -> Taken:
    """What `xeyes-copy` does: the mean goes along, and each image is what it differs from it by."""
    mean = np.rint(images.mean(axis=0)).astype(np.uint8)
    return np.concatenate([mean[None], images - mean]), lambda less: less[1:] + less[0]


TAKEN = {"as they are": as_they_are, "less the pixel to the left": less_the_left, "less the image before": less_the_one_before,
         "less the mean of 32": less_their_mean}


def packers() -> dict[str, tuple[Callable, Callable, tuple[str, ...]]]:
    """Name: pack, unpack (bytes or an image), and what it is tried on."""
    every = tuple(TAKEN)
    few = ("as they are", "less the mean of 32")
    out = {
        "zstd 1": (lambda b: zstd.compress(b, 1), zstd.decompress, every),
        "zstd 3": (lambda b: zstd.compress(b, 3), zstd.decompress, few),
        "zstd 9": (lambda b: zstd.compress(b, 9), zstd.decompress, few),
        "zlib 1": (lambda b: zlib.compress(b, 1), zlib.decompress, few),
        "zlib 6": (lambda b: zlib.compress(b, 6), zlib.decompress, few),
        "bz2 9": (bz2.compress, bz2.decompress, few),
        "LZMA 1": (lambda b: lzma.compress(b, preset=1), lzma.decompress, few),
    }
    if imagecodecs:
        out["LZ4"] = (imagecodecs.lz4_encode, imagecodecs.lz4_decode, few)
    return out


def image_packers() -> dict[str, tuple[Callable, Callable]]:
    """Those that take an image as an image, one at a time."""
    if not imagecodecs:
        return {}
    return {"PNG": (imagecodecs.png_encode, imagecodecs.png_decode), "JPEG-LS": (imagecodecs.jpegls_encode, imagecodecs.jpegls_decode),
            "JPEG XL, effort 1": (lambda i: imagecodecs.jpegxl_encode(i, effort=1, lossless=True, numthreads=1), imagecodecs.jpegxl_decode),
            "JPEG XL, effort 3": (lambda i: imagecodecs.jpegxl_encode(i, effort=3, lossless=True, numthreads=1), imagecodecs.jpegxl_decode)}


def tried(images: np.ndarray, take: Callable[[np.ndarray], Taken], pack: Callable, unpack: Callable, each: bool) -> tuple[float, float, float]:
    """How many times smaller, and the packing's and the unpacking's bytes a second."""
    size = packing = unpacking = 0.0
    for k in range(0, len(images), BLOCK):
        block = images[k : k + BLOCK]
        start = time.perf_counter()
        less, back = take(block)
        packed = [pack(one) for one in less] if each else [pack(less.tobytes())]
        middle = time.perf_counter()
        again = np.stack([unpack(one) for one in packed]) if each else np.frombuffer(unpack(packed[0]), np.uint8).reshape(less.shape)
        again = back(again)
        unpacking += time.perf_counter() - middle
        packing += middle - start
        size += sum(map(len, packed))
        if not np.array_equal(again, block):
            raise SystemExit("not what went in")
    return images.nbytes / size, images.nbytes / packing, images.nbytes / unpacking


def least(images: np.ndarray) -> float:
    """What no packer that looks at one pixel at a time can beat, the mean taken off: its entropy."""
    bits = 0.0
    for k in range(0, len(images), BLOCK):
        less, _ = less_their_mean(images[k : k + BLOCK])
        share = np.bincount(less[1:].ravel(), minlength=256) / less[1:].size
        share = share[share > 0]
        bits += -(share * np.log2(share)).sum() * less[1:].size
    return images.nbytes * 8 / bits


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--machine", required=True, help="the kind of machine, never its name: dev-mac")
    parser.add_argument("--date", default=datetime.date.today().isoformat())
    args = parser.parse_args(argv)
    before = os.getloadavg()[0]
    sets = pictures()
    ways = [(name, taken, TAKEN[taken], pack, unpack, False) for name, (pack, unpack, on) in packers().items() for taken in on]
    ways += [(name, "as they are", as_they_are, pack, unpack, True) for name, (pack, unpack) in image_packers().items()]
    table = [f"| | The images | {' | '.join(sets)} | Packs | Unpacks |", "|---|---|" + "---|" * (len(sets) + 2)]
    for name, taken, take, pack, unpack, each in ways:
        got = [tried(images, take, pack, unpack, each) for images in sets.values()]
        chosen = "**" if (name, taken) == ("zstd 1", "less the mean of 32") else ""
        table.append(f"| {chosen}{name}{chosen} | {chosen}{taken}{chosen} | " + " | ".join(f"{chosen}{one[0]:.2f}{chosen}" for one in got) +
                     f" | {got[0][1] / 1e6:,.0f} MB/s | {got[0][2] / 1e6:,.0f} MB/s |")
        print(table[-1], flush=True)
    table.append("| *no packer that looks at one pixel at a time can do more* | *less the mean of 32* | " +
                 " | ".join(f"*{least(images):.2f}*" for images in sets.values()) + " | | |")
    wide, high = sets["looking"].shape[2], sets["looking"].shape[1]
    folder = cable.RECORDS / args.machine
    folder.mkdir(parents=True, exist_ok=True)
    (folder / f"{args.date}-compress.md").write_text(f"""# Which compressor ({args.date}, {args.machine})

**The pictures are simulated, with the design's noise; no camera has seen an eye. Real images may pack better or worse**, by their noise
above all. The speeds are one thread's on a development machine through Python's bindings, and are never quoted for the recording PC.

How many times smaller, without loss, each result unpacked and compared:

{chr(10).join(table)}

- **What:** {2 * BLOCK} pictures in a row of {wide} x {high} pixels at 1000 a second for each column, packed {BLOCK} at a time.
- **What it shows:** noise is what is left to pack, and no packer makes noise smaller. The better part is won before the packer: the mean
  of many images carries little noise of its own into the difference, while the image before carries as much again as the image has.
  zstd's quickest level then stands close to the last line while the eye looks, and its slower levels do no better.
- **What speaks against it:** where much moves within a block, the mean is nobody's picture. In a saccade, and a little in a blink, JPEG-LS
  packs smaller. An eye looks most of the time, and JPEG-LS packs and above all unpacks far more slowly, and every copy is unpacked to check it.
- **Versions:** zstd {zstd.zstd_version}{f", imagecodecs {imagecodecs.__version__}" if imagecodecs else "; imagecodecs was not there, so the image formats are not tried"}.
{cable.conditions(before, "tools/try_compress.py")}
""", encoding="utf-8")
    print(folder / f"{args.date}-compress.md")


if __name__ == "__main__":
    main()
