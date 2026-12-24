"""Packed video: raw video made smaller without loss by `xgaze-copy`, read back as it was recorded.

`docs/contracts/xeyes-files.md` ("Packed video") is the format; `src/packed.hpp` is the same in C++. Each block is one zstd
frame: some images, each less the picture they have in common, or bytes as they were."""

from __future__ import annotations

import struct
from collections.abc import Iterator
from pathlib import Path

import numpy as np

from wl_xgaze.rawvideo import FormatError

try:  # Python 3.14 has it
    from compression import zstd
except ModuleNotFoundError:
    from backports import zstd

FORMAT_VERSION = 0  #: of a block of raw video's records of version 1, and of bytes as they were
FORMAT_VERSION_DEEP = 1  #: of a block of records of version 2
_MAGIC = b"XIMZ"
_HEAD = struct.Struct("<4s4HI")
_IMAGE_HEADER_BYTES = {FORMAT_VERSION: 48, FORMAT_VERSION_DEEP: 72}


class Damaged(FormatError):
    """A packed file that does not unpack: cut, or with other bytes than were written."""


def blocks(path: str | Path) -> Iterator[bytes]:
    """The raw video's bytes, some images at a time, in order. Raises `Damaged` where they cannot be had."""
    try:
        with zstd.open(path, "rb") as file:
            while head := file.read(_HEAD.size):
                yield _block(file, head, path)
    except (zstd.ZstdError, EOFError) as e:
        raise Damaged(f"{path}: damaged or cut short: {e}") from e


def _block(file, head: bytes, path: str | Path) -> bytes:
    if len(head) < _HEAD.size:
        raise Damaged(f"{path}: cut short")
    magic, version, images, width, height, size = _HEAD.unpack(head)
    if magic != _MAGIC or version not in _IMAGE_HEADER_BYTES:
        raise Damaged(f"{path}: no packed video of version {FORMAT_VERSION} or {FORMAT_VERSION_DEEP}")
    if not images and version == FORMAT_VERSION:
        return _exactly(file, size, path)
    header = _IMAGE_HEADER_BYTES[version]
    # Version 0: a byte a pixel. Version 1: what is left of each record after its header, all alike, bytes and not pixels.
    pixels = width * height if version == FORMAT_VERSION else size // max(images, 1) - header
    if not images or pixels <= 0 or size != images * (header + pixels):
        raise Damaged(f"{path}: a block that does not add up")
    out = np.empty(images, dtype=[("header", f"V{header}"), ("pixels", "u1", (pixels,))])
    out["header"] = np.frombuffer(_exactly(file, images * header, path), f"V{header}")
    common = np.frombuffer(_exactly(file, pixels, path), "u1")
    out["pixels"] = np.frombuffer(_exactly(file, images * pixels, path), "u1").reshape(images, pixels) + common  # modulo 256
    return out.tobytes()


def _exactly(file, size: int, path: str | Path) -> bytes:
    data = file.read(size)
    if len(data) < size:
        raise Damaged(f"{path}: cut short")
    return data


class Unpacked:
    """A packed file as the raw video it holds, read from front to back."""

    def __init__(self, path: str | Path):
        self._blocks, self._held, self._at = blocks(path), b"", 0

    def read(self, size: int) -> bytes:
        """Fewer bytes than asked for only at the end."""
        parts, wanted = [], size
        while wanted:
            if self._at == len(self._held):
                self._held, self._at = next(self._blocks, b""), 0
                if not self._held:
                    break
            part = self._held[self._at : self._at + wanted]
            parts.append(part)
            self._at += len(part)
            wanted -= len(part)
        return b"".join(parts)
