"""Raw video: images with what is known about each, on disk or pushed to the tracker.

`docs/contracts/raw-video.md` is the format, byte by byte; `include/xgaze/camera.hpp` is the same in C++."""

from __future__ import annotations

import struct
from collections.abc import Iterable, Iterator
from dataclasses import dataclass
from enum import IntEnum
from pathlib import Path

import numpy as np

from wl_xgaze.live import Barcode

FORMAT_VERSION = 2  #: what is written; version 1, of 48 bytes and 8 bits a pixel, is still read
TRIGGERS_UNKNOWN = 2**64 - 1  #: `triggers` of a camera that does not count them
GAIN_UNKNOWN = -(2**31)  #: `gain_mdb` of a camera that does not say
NO_CAMERA_TIME_FROM = 2**61  #: a `camera_ns` this large either way is no time
CAMERA_TIME_UNKNOWN = -(2**63)  #: `camera_ns` of a camera that gives none, as it is written; 0 is a time


def knows_time(camera_ns):
    """Whether that is a time of the camera's, or which of an array are. Ask before counting with it."""
    return (camera_ns > -NO_CAMERA_TIME_FROM) & (camera_ns < NO_CAMERA_TIME_FROM)


class FormatError(ValueError):
    """Not a record of this format, or one that says something the format forbids."""


class CutShort(FormatError):
    """The file ends inside a record. Every image before it was whole."""


class Eye(IntEnum):
    LEFT = 0
    RIGHT = 1


class PixelFormat(IntEnum):
    """How a record's pixels are laid out (`docs/contracts/raw-video.md`, "Pixels")."""

    MONO8 = 0  #: one byte each
    MONO10P = 1  #: 10 bits each, packed: pixel k's bit j is bit 10 k + j of the pixels, least significant first
    MONO12P = 2  #: likewise of 12
    MONO16 = 3  #: two bytes each, little-endian, of `bits` 10, 12 or 16, the highest bits 0


#: Which `bits` each format holds.
FITS = {PixelFormat.MONO8: (8,), PixelFormat.MONO10P: (10,), PixelFormat.MONO12P: (12,), PixelFormat.MONO16: (10, 12, 16)}
_PACKED = {PixelFormat.MONO10P: 10, PixelFormat.MONO12P: 12}


def pixel_bytes(width: int, height: int, pixel_format: PixelFormat) -> int:
    """How many bytes the pixels of an image take."""
    count = width * height
    if pixel_format in _PACKED:
        return (count * _PACKED[pixel_format] + 7) // 8
    return 2 * count if pixel_format == PixelFormat.MONO16 else count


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
    pixels: bytes  #: as `pixel_format` lays them out, row by row from the top; of 8 bits, a uint8 image's `tobytes()`
    bits: int = 8  #: of each pixel
    pixel_format: PixelFormat = PixelFormat.MONO8
    lines: int = 0  #: each input line's state as the image was exposed, line k in bit k
    lines_read: int = 0  #: which lines the camera read: a 0 in `lines` means low only where this has a 1
    triggers: int = TRIGGERS_UNKNOWN  #: the camera's own count of triggers, this one's included
    gain_mdb: int = GAIN_UNKNOWN  #: the gain as the camera applied it, in thousandths of a dB

    def values(self) -> np.ndarray:
        """Each pixel's value, height x width: uint8 for 8 bits, uint16 for more."""
        return pixel_values(self.pixels, self.pixel_format, self.width * self.height).reshape(self.height, self.width)


def pixel_values(pixels: bytes, pixel_format: PixelFormat, count: int) -> np.ndarray:
    """The values of `count` pixels laid out so."""
    if pixel_format == PixelFormat.MONO8:
        return np.frombuffer(pixels, np.uint8, count)
    if pixel_format == PixelFormat.MONO16:
        return np.frombuffer(pixels, "<u2", count).astype(np.uint16)
    bits = _PACKED[pixel_format]
    string = np.unpackbits(np.frombuffer(pixels, np.uint8), bitorder="little")[: count * bits].reshape(count, bits)
    return (string.astype(np.uint16) << np.arange(bits, dtype=np.uint16)).sum(1, dtype=np.uint16)


def lay_out(values, pixel_format: PixelFormat) -> bytes:
    """Pixels' values as `pixel_format` lays them out: the opposite of `pixel_values`."""
    values = np.asarray(values).ravel()
    if pixel_format == PixelFormat.MONO8:
        return values.astype(np.uint8).tobytes()
    if pixel_format == PixelFormat.MONO16:
        return values.astype("<u2").tobytes()
    bits = _PACKED[pixel_format]
    string = (values.astype(np.uint16)[:, None] >> np.arange(bits, dtype=np.uint16)) & 1
    return np.packbits(string.astype(np.uint8).ravel(), bitorder="little").tobytes()


_HEADER_V1 = struct.Struct("<4sH2BQQqIHHq")
_HEADER = struct.Struct("<4sH2BQQqIHHqBBHHHQiI")
HEADER_BYTES = {1: _HEADER_V1.size, 2: _HEADER.size}
_MAGIC = b"XIMG"


def pack(record: Record, version: int = FORMAT_VERSION) -> bytes:
    """The record's bytes, of version 2 unless asked for 1, which holds only 8 bits with nothing more known. Raises
    `FormatError` if the format forbids it."""
    r = record
    try:
        if version == 1:
            if (r.bits, r.pixel_format, r.lines, r.lines_read, r.triggers, r.gain_mdb) != (8, PixelFormat.MONO8, 0, 0, TRIGGERS_UNKNOWN, GAIN_UNKNOWN):
                raise FormatError("version 1 holds 8 bits a pixel and nothing of lines, triggers or gain")
            header = _HEADER_V1.pack(_MAGIC, 1, r.eye, r.barcode, r.frame, r.pulse, r.camera_ns, r.exposure_ns, r.width, r.height,
                                     r.arrived_ns)
        elif version == 2:
            header = _HEADER.pack(_MAGIC, 2, r.eye, r.barcode, r.frame, r.pulse, r.camera_ns, r.exposure_ns, r.width, r.height,
                                  r.arrived_ns, r.bits, r.pixel_format, r.lines, r.lines_read, 0, r.triggers, r.gain_mdb, 0)
        else:
            raise FormatError(f"no format version {version}")
    except struct.error as e:
        raise FormatError(f"a value does not fit its field: {e}") from e
    data = header + r.pixels
    unpack(data)  # one set of rules, applied to what is really written
    return data


def unpack(data: bytes) -> Record:
    """The record in `data`. Raises `FormatError`, and nothing else, if it is not exactly one."""
    fields, size = _header(data)
    pixels = data[size:]
    wanted = pixel_bytes(fields["width"], fields["height"], fields["pixel_format"])
    if len(pixels) != wanted:
        raise FormatError(f"{len(pixels)} bytes of pixels, not the {wanted} of {fields['width']} x {fields['height']} in "
                          f"{fields['pixel_format'].name.lower()}")
    return Record(**fields, pixels=pixels)


def header_bytes(start: bytes) -> int:
    """How long the header is that `start` begins, by its version: at least 6 bytes of it are needed."""
    if len(start) < 6:
        raise FormatError(f"{len(start)} bytes: shorter than a header")
    magic, version = struct.unpack_from("<4sH", start)
    if magic != _MAGIC:
        raise FormatError(f"starts with {magic!r}, not {_MAGIC!r}")
    if version not in HEADER_BYTES:
        raise FormatError(f"format version {version}, not 1 or 2")
    return HEADER_BYTES[version]


def _header(data: bytes) -> tuple[dict, int]:
    """The fields before the pixels, by name, and how many bytes they took."""
    size = header_bytes(data[:6])
    if len(data) < size:
        raise FormatError(f"{len(data)} bytes: shorter than a header")
    if size == _HEADER.size:
        _, _, eye, barcode, frame, pulse, camera_ns, exposure_ns, width, height, arrived_ns, bits, pixel_format, lines, lines_read, _, \
            triggers, gain_mdb, _ = _HEADER.unpack_from(data)
    else:
        _, _, eye, barcode, frame, pulse, camera_ns, exposure_ns, width, height, arrived_ns = _HEADER_V1.unpack_from(data)
        bits, pixel_format, lines, lines_read, triggers, gain_mdb = 8, 0, 0, 0, TRIGGERS_UNKNOWN, GAIN_UNKNOWN
    if eye not in (0, 1) or barcode not in (0, 1, 2):
        raise FormatError(f"eye {eye}, barcode {barcode}")
    if not width or not height:
        raise FormatError(f"an image of {width} x {height}")
    if pixel_format not in iter(PixelFormat) or bits not in FITS[PixelFormat(pixel_format)]:
        raise FormatError(f"{bits} bits a pixel in pixel format {pixel_format}")
    return dict(eye=Eye(eye), barcode=Barcode(barcode), frame=frame, pulse=pulse, camera_ns=camera_ns, exposure_ns=exposure_ns,
                width=width, height=height, arrived_ns=arrived_ns, bits=bits, pixel_format=PixelFormat(pixel_format), lines=lines,
                lines_read=lines_read, triggers=triggers, gain_mdb=gain_mdb), size


def write(path: str | Path, records: Iterable[Record], version: int = FORMAT_VERSION) -> int:
    """Write a file of `records`, in their order, over any file there, of that format version. Returns how many."""
    count = 0
    with open(path, "wb") as file:
        for record in records:
            file.write(pack(record, version))
            count += 1
    return count


def read(path: str | Path) -> Iterator[Record]:
    """Each image of a file, in order. A cut file gives its whole images and then raises `CutShort`."""
    with open(path, "rb") as file:
        yield from records(file, path)


def records(file, path: str | Path) -> Iterator[Record]:
    """The same of anything that gives its bytes by `read`. `path` is what an error calls it."""
    while start := file.read(6):
        if len(start) < 6:
            raise CutShort(f"{path}: cut short, {len(start)} bytes into a record")
        size = header_bytes(start)
        header = start + file.read(size - 6)
        if len(header) < size:
            raise CutShort(f"{path}: cut short, {len(header)} bytes into a record")
        fields, _ = _header(header)
        wanted = pixel_bytes(fields["width"], fields["height"], fields["pixel_format"])
        pixels = file.read(wanted)
        if len(pixels) < wanted:
            raise CutShort(f"{path}: cut short, {size + len(pixels)} bytes into a record")
        yield Record(**fields, pixels=pixels)
