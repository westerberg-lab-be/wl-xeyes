"""Raw video: images with what is known about each, on disk or pushed to the tracker.

`docs/contracts/raw-video.md` is the format, byte by byte; `include/xeyes/camera.hpp` is the same in C++."""

from __future__ import annotations

import struct
from collections.abc import Iterable, Iterator
from dataclasses import dataclass
from enum import IntEnum
from pathlib import Path

from wl_xeyes.live import Barcode

FORMAT_VERSION = 1


class FormatError(ValueError):
    """Not a record of this format, or one that says something the format forbids."""


class CutShort(FormatError):
    """The file ends inside a record. Every image before it was whole."""


class Eye(IntEnum):
    LEFT = 0
    RIGHT = 1


@dataclass(frozen=True, slots=True)
class Record:
    eye: Eye
    barcode: Barcode
    frame: int
    pulse: int
    camera_ns: int
    exposure_ns: int
    width: int
    height: int
    arrived_ns: int
    pixels: bytes  #: width x height, row by row from the top: a uint8 image's `tobytes()`


_HEADER = struct.Struct("<4sH2BQQqIHHq")
_MAGIC = b"XIMG"


def pack(record: Record) -> bytes:
    """The record's bytes. Raises `FormatError` if the format forbids it."""
    r = record
    try:
        header = _HEADER.pack(_MAGIC, FORMAT_VERSION, r.eye, r.barcode, r.frame, r.pulse, r.camera_ns, r.exposure_ns,
                              r.width, r.height, r.arrived_ns)
    except struct.error as e:
        raise FormatError(f"a value does not fit its field: {e}") from e
    data = header + r.pixels
    unpack(data)  # one set of rules, applied to what is really written
    return data


def unpack(data: bytes) -> Record:
    """The record in `data`. Raises `FormatError`, and nothing else, if it is not exactly one."""
    fields = _header(data)
    pixels = data[_HEADER.size :]
    *_, width, height, _ = fields
    if len(pixels) != width * height:
        raise FormatError(f"{len(pixels)} bytes of pixels, not {width} x {height}")
    return Record(*fields, pixels)


def _header(data: bytes) -> tuple:
    """The fields before the pixels, in the record's order."""
    if len(data) < _HEADER.size:
        raise FormatError(f"{len(data)} bytes: shorter than a header")
    magic, version, eye, barcode, *rest = _HEADER.unpack_from(data)
    if magic != _MAGIC:
        raise FormatError(f"starts with {magic!r}, not {_MAGIC!r}")
    if version != FORMAT_VERSION:
        raise FormatError(f"format version {version}, not {FORMAT_VERSION}")
    if eye not in (0, 1) or barcode not in (0, 1, 2):
        raise FormatError(f"eye {eye}, barcode {barcode}")
    *_, width, height, _ = rest
    if not width or not height:
        raise FormatError(f"an image of {width} x {height}")
    return Eye(eye), Barcode(barcode), *rest


def write(path: str | Path, records: Iterable[Record]) -> int:
    """Write a file of `records`, in their order, over any file there. Returns how many."""
    count = 0
    with open(path, "wb") as file:
        for record in records:
            file.write(pack(record))
            count += 1
    return count


def read(path: str | Path) -> Iterator[Record]:
    """Each image of a file, in order. A cut file gives its whole images and then raises `CutShort`."""
    with open(path, "rb") as file:
        yield from records(file, path)


def records(file, path: str | Path) -> Iterator[Record]:
    """The same of anything that gives its bytes by `read`. `path` is what an error calls it."""
    while header := file.read(_HEADER.size):
        if len(header) < _HEADER.size:
            raise CutShort(f"{path}: cut short, {len(header)} bytes into a record")
        fields = _header(header)
        *_, width, height, _ = fields
        size = width * height
        pixels = file.read(size)
        if len(pixels) < size:
            raise CutShort(f"{path}: cut short, {_HEADER.size + len(pixels)} bytes into a record")
        yield Record(*fields, pixels)
