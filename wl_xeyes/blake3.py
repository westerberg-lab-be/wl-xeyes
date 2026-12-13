"""BLAKE3's 32-byte hash, in Python alone: to check the sums in a session's `DONE` without the C library that wrote them.

Written here from memory of BLAKE3's specification (the BLAKE3 paper, "BLAKE3: one function, fast everywhere", 2020-01-09),
which was not read for it, for its default mode only: no key, no derived keys, 32 bytes out. Checked against
the official test vectors (`tests/test_blake3.py`). **Slow**: some MB a second, for tests and for checking a DONE now and
then; `b3sum` is the tool for anything large."""

from __future__ import annotations

import struct
from collections.abc import Iterable
from pathlib import Path

_IV = (0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A, 0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19)
_PERMUTATION = (2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8)
_CHUNK_START, _CHUNK_END, _PARENT, _ROOT = 1, 2, 4, 8
_BLOCK, _CHUNK = 64, 1024
_MASK = 0xFFFFFFFF


def _g(v: list[int], a: int, b: int, c: int, d: int, x: int, y: int) -> None:
    v[a] = (v[a] + v[b] + x) & _MASK
    w = v[d] ^ v[a]
    v[d] = ((w >> 16) | (w << 16)) & _MASK
    v[c] = (v[c] + v[d]) & _MASK
    w = v[b] ^ v[c]
    v[b] = ((w >> 12) | (w << 20)) & _MASK
    v[a] = (v[a] + v[b] + y) & _MASK
    w = v[d] ^ v[a]
    v[d] = ((w >> 8) | (w << 24)) & _MASK
    v[c] = (v[c] + v[d]) & _MASK
    w = v[b] ^ v[c]
    v[b] = ((w >> 7) | (w << 25)) & _MASK


def _compress(cv: tuple[int, ...], block: bytes, counter: int, length: int, flags: int) -> list[int]:
    """The 16 words of the state after seven rounds, as the specification's compression function gives them."""
    m = list(struct.unpack("<16I", block.ljust(_BLOCK, b"\0")))
    v = [*cv, *_IV[:4], counter & _MASK, counter >> 32 & _MASK, length, flags]
    for round_ in range(7):
        _g(v, 0, 4, 8, 12, m[0], m[1])
        _g(v, 1, 5, 9, 13, m[2], m[3])
        _g(v, 2, 6, 10, 14, m[4], m[5])
        _g(v, 3, 7, 11, 15, m[6], m[7])
        _g(v, 0, 5, 10, 15, m[8], m[9])
        _g(v, 1, 6, 11, 12, m[10], m[11])
        _g(v, 2, 7, 8, 13, m[12], m[13])
        _g(v, 3, 4, 9, 14, m[14], m[15])
        if round_ < 6:
            m = [m[k] for k in _PERMUTATION]
    return [v[k] ^ v[k + 8] for k in range(8)] + [v[k + 8] ^ cv[k] for k in range(8)]


class _Output:
    """What a node gives before it is known whether it is the root."""

    def __init__(self, cv: tuple[int, ...], block: bytes, counter: int, length: int, flags: int):
        self.cv, self.block, self.counter, self.length, self.flags = cv, block, counter, length, flags

    def chaining_value(self) -> tuple[int, ...]:
        return tuple(_compress(self.cv, self.block, self.counter, self.length, self.flags)[:8])

    def root(self) -> bytes:
        return struct.pack("<8I", *_compress(self.cv, self.block, 0, self.length, self.flags | _ROOT)[:8])


def _chunk(data: bytes, counter: int) -> _Output:
    """Up to 1024 bytes, block by block; the last block's output is not compressed yet."""
    cv, blocks = _IV, [data[k : k + _BLOCK] for k in range(0, len(data), _BLOCK)] or [b""]
    for n, block in enumerate(blocks[:-1]):
        cv = tuple(_compress(cv, block, counter, _BLOCK, _CHUNK_START if n == 0 else 0)[:8])
    return _Output(cv, blocks[-1], counter, len(blocks[-1]), (_CHUNK_START if len(blocks) == 1 else 0) | _CHUNK_END)


def _parent(left: tuple[int, ...], right: tuple[int, ...]) -> _Output:
    return _Output(_IV, struct.pack("<16I", *left, *right), 0, _BLOCK, _PARENT)


class Hasher:
    """Bytes in, a piece at a time, and a 32-byte hash out."""

    def __init__(self):
        self._stack: list[tuple[int, ...]] = []  # chaining values of whole subtrees, as the specification's merge keeps them
        self._held, self._chunks = b"", 0

    def update(self, data: bytes) -> Hasher:
        self._held += data
        # A chunk is finished only once more comes after it: the last one may be the root.
        while len(self._held) > _CHUNK:
            self._push(_chunk(self._held[:_CHUNK], self._chunks).chaining_value())
            self._held = self._held[_CHUNK:]
        return self

    def _push(self, cv: tuple[int, ...]) -> None:
        self._chunks += 1
        total = self._chunks
        while total & 1 == 0:
            cv = _parent(self._stack.pop(), cv).chaining_value()
            total >>= 1
        self._stack.append(cv)

    def digest(self) -> bytes:
        out = _chunk(self._held, self._chunks)
        for left in reversed(self._stack):
            out = _parent(left, out.chaining_value())
        return out.root()

    def hexdigest(self) -> str:
        return self.digest().hex()


def hexdigest(data: bytes | Iterable[bytes]) -> str:
    """The hash of these bytes, or of these pieces one after another."""
    hasher = Hasher()
    for piece in [data] if isinstance(data, (bytes, bytearray, memoryview)) else data:
        hasher.update(bytes(piece))
    return hasher.hexdigest()


def of_file(path: str | Path) -> str:
    """The hash of a file's bytes as they lie."""
    hasher = Hasher()
    with open(path, "rb") as file:
        while piece := file.read(1 << 16):
            hasher.update(piece)
    return hasher.hexdigest()
