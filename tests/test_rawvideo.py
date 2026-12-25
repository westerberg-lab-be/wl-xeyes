"""The raw video format: the document, the golden file, Python and C++ all say the same.

The offsets come from the table in `docs/contracts/raw-video.md`, read here. The C++ side runs as
`xgaze_raw_echo`, which gives back as records the images its cameras gave it: build it first (README)."""

from __future__ import annotations

import io
import json
import os
import re
import socket
import struct
import subprocess
import time
from dataclasses import replace
from pathlib import Path

import pytest

import numpy as np

from wl_xgaze import rawvideo
from wl_xgaze.live import Barcode
from wl_xgaze.rawvideo import CutShort, Eye, FormatError, PixelFormat, Record

ROOT = Path(__file__).resolve().parent.parent
CONTRACT = ROOT / "docs" / "contracts" / "raw-video.md"
GOLDEN = ROOT / "tests" / "golden" / "raw-v1" / "three_images.bin"  #: version 1, which is still read
DEEP = ROOT / "tests" / "golden" / "raw-v2"
FORMATS = {"mono8": 8, "mono10p": 10, "mono16": 12}  #: each golden of version 2, and its bits
CODES = {"u8": "B", "u16": "H", "u32": "I", "u64": "Q", "i64": "q", "i32": "i"}
ONE = 48 + 64 * 48


def golden_records() -> list[Record]:
    """The three images, from the JSON beside them: its numbers, and its rule for the pixels."""
    described = json.loads(GOLDEN.with_suffix(".json").read_text())
    assert (described["format"], described["pixel"]) == (1, "(5 x + 3 y + 50 n) mod 256, n the image's place from 0")
    return [
        Record(pixels=bytes((5 * x + 3 * y + 50 * n) % 256 for y in range(r["height"]) for x in range(r["width"])), **r)
        for n, r in enumerate(described["images"])
    ]


def deep_records(name: str) -> list[Record]:
    """A golden of version 2, from the JSON beside it: its numbers, and its rule for the pixels, laid out by hand."""
    described = json.loads((DEEP / f"{name}.json").read_text())
    assert (described["format"], described["pixel"]) == (2, "(37 x + 11 y + 50 n) mod 2^bits, n the image's place from 0")
    out = []
    for n, r in enumerate(described["images"]):
        values = [(37 * x + 11 * y + 50 * n) % 2 ** r["bits"] for y in range(r["height"]) for x in range(r["width"])]
        out.append(Record(**{**r, "pixel_format": PixelFormat[r["pixel_format"].upper()]}, pixels=by_hand(values, r["pixel_format"], r["bits"])))
    return out


def by_hand(values: list[int], name: str, bits: int) -> bytes:
    """The contract's "Pixels", a bit at a time: nothing of `rawvideo`'s."""
    if name == "mono8":
        return bytes(values)
    if name == "mono16":
        return b"".join(v.to_bytes(2, "little") for v in values)
    string = [(v >> j) & 1 for v in values for j in range(bits)]
    string += [0] * (-len(string) % 8)
    return bytes(sum(string[i + k] << k for k in range(8)) for i in range(0, len(string), 8))


def table() -> list[tuple[int, str, str]]:
    """The contract's rows as (offset, type, field); no field for the magic, the version and what is reserved."""
    record = CONTRACT.read_text().split("## The record")[1].split("###")[0]
    rows = re.findall(r"^\| (\d+) \| ([^|]+) \| `?(\w*)`? ?\| ", record, re.M)
    return [(int(at), kind, name) for at, kind, name in rows]


def echo(how: str, path: Path, size=(64, 48), pixels: tuple[str, int] | None = None) -> subprocess.Popen:
    program = Path(os.environ.get("XGAZE_BUILD", ROOT / "build")) / "xgaze_raw_echo"
    assert program.is_file(), f"{program.name} is not built: cmake -S . -B build -G Ninja && cmake --build build"
    return subprocess.Popen([program, how, *map(str, size), path, *map(str, pixels or ())], stdout=subprocess.PIPE, stderr=subprocess.PIPE)


def played_by_cpp(path: Path, size=(64, 48), pixels: tuple[str, int] | None = None) -> tuple[list[Record], str]:
    """What C++'s file camera gave, as records again, and what it said at the end. C++ writes version 2 only."""
    out, error = echo("file", path, size, pixels).communicate(timeout=30)
    assert all(out[at + 4 : at + 6] == b"\2\0" for at in starts(out)), "of version 2"
    return list(rawvideo.records(io.BytesIO(out), "out")), error.decode().strip()


def starts(data: bytes) -> list[int]:
    """Where each record of version 2 begins."""
    out, at = [], 0
    while at < len(data):
        out.append(at)
        width, height, pixel_format = struct.unpack_from("<HH", data, at + 36) + (data[at + 49],)
        at += 72 + rawvideo.pixel_bytes(width, height, PixelFormat(pixel_format))
    return out


def record(**changes) -> Record:
    return replace(golden_records()[0], **changes)


def test_a_version_1_video_still_reads_in_both_languages(tmp_path):
    data, records = GOLDEN.read_bytes(), golden_records()
    assert len(data) == 3 * ONE
    assert list(rawvideo.read(GOLDEN)) == records
    assert all((r.bits, r.pixel_format, r.triggers, r.gain_mdb) == (8, PixelFormat.MONO8, 2**64 - 1, -(2**31)) for r in records)
    assert rawvideo.write(tmp_path / "video", records, version=1) == 3
    assert (tmp_path / "video").read_bytes() == data
    assert played_by_cpp(GOLDEN) == (records, "end of file")


@pytest.mark.parametrize("name", FORMATS)
def test_each_golden_of_version_2_reads_in_both_languages(tmp_path, name):
    path, records = DEEP / f"{name}.bin", deep_records(name)
    assert list(rawvideo.read(path)) == records
    assert rawvideo.write(tmp_path / "video", records) == 3
    assert (tmp_path / "video").read_bytes() == path.read_bytes()
    assert played_by_cpp(path, (21, 5), (name, FORMATS[name])) == (records, "end of file")
    for n, r in enumerate(records):
        assert r.bits == FORMATS[name]
        assert r.values().tolist() == [[(37 * x + 11 * y + 50 * n) % 2**r.bits for x in range(21)] for y in range(5)]


def test_the_table_alone_reads_the_golden_files():
    """What another package would do with the document and nothing of ours."""
    rows = table()
    assert [at for at, _, _ in rows] == [0, 4, 6, 7, 8, 16, 24, 32, 36, 38, 40, 48, 49, 50, 52, 54, 56, 64, 68]
    ends = [at + (4 if kind == "4 bytes" else struct.calcsize("<" + CODES[kind])) for at, kind, _ in rows]
    assert ends == [at for at, _, _ in rows[1:]] + [72], "every byte once"
    for name in FORMATS:
        data, at = (DEEP / f"{name}.bin").read_bytes(), 0
        for wanted in deep_records(name):
            assert (data[at : at + 4], data[at + 4 : at + 6]) == (b"XIMG", b"\2\0")
            read = {field: struct.unpack_from("<" + CODES[kind], data, at + offset)[0] for offset, kind, field in rows if field}
            size = len(wanted.pixels)
            assert Record(**{**read, "pixel_format": PixelFormat(read["pixel_format"])}, pixels=data[at + 72 : at + 72 + size]) == wanted
            at += 72 + size
        assert at == len(data)
    # Version 1: the first 48 bytes of the same table.
    data = GOLDEN.read_bytes()
    assert (data[:4], data[4:6]) == (b"XIMG", b"\1\0")
    for n, wanted in enumerate(golden_records()):
        read = {name: struct.unpack_from("<" + CODES[kind], data, n * ONE + at)[0] for at, kind, name in rows if name and at < 48}
        assert Record(**read, pixels=data[n * ONE + 48 : (n + 1) * ONE]) == wanted


def test_ten_bits_are_packed_as_the_contract_lays_them_out():
    """Pixel k's bit j is bit 10 k + j of one string, least significant first: written out by hand."""
    values = [0x3FF, 0x001, 0x200, 0x155, 0x0AA]
    laid = bytes([0xFF, 0x07, 0x00, 0x60, 0x55, 0xAA, 0x00])
    assert rawvideo.lay_out(values, PixelFormat.MONO10P) == laid
    assert rawvideo.pixel_values(laid, PixelFormat.MONO10P, 5).tolist() == values
    assert by_hand(values, "mono10p", 10) == laid


@pytest.mark.parametrize("pixel_format, bits", [(PixelFormat.MONO10P, 10), (PixelFormat.MONO12P, 12), (PixelFormat.MONO16, 10),
                                                (PixelFormat.MONO16, 12), (PixelFormat.MONO16, 16)])
def test_deeper_pixels_come_back_bit_for_bit(pixel_format, bits):
    values = (np.arange(103 * 41, dtype=np.uint64) * 2654435761 >> 7) % 2**bits
    r = record(width=103, height=41, bits=bits, pixel_format=pixel_format, pixels=rawvideo.lay_out(values, pixel_format))
    assert len(r.pixels) == rawvideo.pixel_bytes(103, 41, pixel_format)
    assert (rawvideo.unpack(rawvideo.pack(r)).values().ravel() == values).all()


def test_the_golden_numbers_could_not_be_mistaken_for_one_another():
    """A field read from another's place must show: no two of one image's are alike, but for the eye and barcode."""
    for r in golden_records():
        assert len({r.frame, r.pulse, r.camera_ns, r.exposure_ns, r.width, r.height, r.arrived_ns}) == 7
    assert {r.barcode for r in golden_records()} == set(Barcode)


@pytest.mark.parametrize("changes", [
    dict(eye=2), dict(eye=255), dict(barcode=3), dict(width=0), dict(height=0), dict(width=0, pixels=b""),
    dict(width=63), dict(height=49), dict(pixels=bytes(64 * 48 - 1)), dict(pixels=bytes(64 * 48 + 1)),
    dict(frame=-1), dict(pulse=2**64), dict(camera_ns=2**63), dict(exposure_ns=2**32), dict(width=2**16),
    dict(bits=10), dict(bits=9, pixel_format=PixelFormat.MONO16), dict(bits=8, pixel_format=PixelFormat.MONO16),
    dict(bits=10, pixel_format=PixelFormat.MONO10P), dict(bits=12, pixel_format=PixelFormat.MONO12P, pixels=bytes(64 * 48 * 12 // 8 - 1)),
    dict(pixel_format=4), dict(triggers=2**64), dict(gain_mdb=2**31), dict(lines=2**16),
])
def test_what_the_format_forbids_is_refused(changes):
    with pytest.raises(FormatError):
        rawvideo.pack(record(**changes))


def test_version_1_holds_only_8_bits_with_nothing_more_known():
    assert rawvideo.unpack(rawvideo.pack(record(), version=1)) == record()
    for changes in (dict(bits=16, pixel_format=PixelFormat.MONO16, pixels=bytes(2 * 64 * 48)), dict(lines=1), dict(triggers=5), dict(gain_mdb=0)):
        with pytest.raises(FormatError):
            rawvideo.pack(record(**changes), version=1)
    with pytest.raises(FormatError):
        rawvideo.pack(record(), version=3)


@pytest.mark.parametrize("at, value", [(0, 0x59), (4, 3), (4, 0), (5, 1), (6, 2), (7, 3), (36, 0), (38, 0)])
def test_both_languages_refuse_the_same_damage(tmp_path, at, value):
    data = bytearray(GOLDEN.read_bytes())
    data[ONE + at] = value
    (tmp_path / "video").write_bytes(data)
    came = []
    with pytest.raises(FormatError) as refused:
        for r in rawvideo.read(tmp_path / "video"):
            came.append(r)
    assert not isinstance(refused.value, CutShort)
    assert came == golden_records()[:1]
    assert played_by_cpp(tmp_path / "video") == (golden_records()[:1], "not an image record")


@pytest.mark.parametrize("at, value", [(48, 8), (48, 16), (48, 11), (49, 0), (49, 2), (49, 4)])
def test_both_languages_refuse_a_deeper_record_that_contradicts_itself(tmp_path, at, value):
    data = bytearray((DEEP / "mono10p.bin").read_bytes())
    one = 72 + rawvideo.pixel_bytes(21, 5, PixelFormat.MONO10P)
    data[one + at] = value
    (tmp_path / "video").write_bytes(data)
    came = []
    with pytest.raises(FormatError):
        for r in rawvideo.read(tmp_path / "video"):
            came.append(r)
    assert came == deep_records("mono10p")[:1]
    assert played_by_cpp(tmp_path / "video", (21, 5), ("mono10p", 10))[0] == deep_records("mono10p")[:1]


@pytest.mark.parametrize("kept", [1, 47, 48, 49, ONE - 1])
def test_a_cut_file_gives_its_whole_images_then_says_so(tmp_path, kept):
    data = GOLDEN.read_bytes()[: 2 * ONE + kept]
    (tmp_path / "video").write_bytes(data)
    came = []
    with pytest.raises(CutShort, match=f"cut short, {kept} bytes into a record"):
        for r in rawvideo.read(tmp_path / "video"):
            came.append(r)
    assert came == golden_records()[:2]
    assert played_by_cpp(tmp_path / "video") == (golden_records()[:2], "cut short")


@pytest.mark.parametrize("kept", [1, 47, 48, 71, 72, 73, 72 + 131])
def test_a_cut_deeper_file_gives_its_whole_images_then_says_so(tmp_path, kept):
    one = 72 + rawvideo.pixel_bytes(21, 5, PixelFormat.MONO10P)
    (tmp_path / "video").write_bytes((DEEP / "mono10p.bin").read_bytes()[: one + kept])
    came = []
    with pytest.raises(CutShort, match=f"cut short, {kept} bytes into a record"):
        for r in rawvideo.read(tmp_path / "video"):
            came.append(r)
    assert came == deep_records("mono10p")[:1]
    assert played_by_cpp(tmp_path / "video", (21, 5), ("mono10p", 10)) == (came, "cut short")


def test_an_empty_file_is_a_video_of_no_images(tmp_path):
    assert rawvideo.write(tmp_path / "video", []) == 0
    assert list(rawvideo.read(tmp_path / "video")) == []
    assert played_by_cpp(tmp_path / "video") == ([], "end of file")


def test_a_camera_time_that_is_not_known_has_one_name_in_both_languages(tmp_path):
    """`camera_ns` from 2^61 on, either way, is no time; the lowest there is is what is written. Both languages hand it on as it is."""
    header = (ROOT / "xcore" / "include" / "xcore" / "camera.hpp").read_text(encoding="utf-8")
    assert "kNoCameraTimeFrom = std::int64_t{1} << 61;" in header and rawvideo.NO_CAMERA_TIME_FROM == 2**61
    assert "kCameraTimeUnknown = std::numeric_limits<std::int64_t>::min();" in header and rawvideo.CAMERA_TIME_UNKNOWN == -(2**63)
    row = next(line for line in CONTRACT.read_text(encoding="utf-8").splitlines() if "| `camera_ns` |" in line)
    assert "−2^63" in row and "2^61" in row
    times = [0, -1, 2**61 - 1, 1 - 2**61, 2**61, -(2**61), 2**63 - 1, rawvideo.CAMERA_TIME_UNKNOWN]
    assert [rawvideo.knows_time(t) for t in times] == rawvideo.knows_time(np.array(times)).tolist() == [True] * 4 + [False] * 4
    records = [record(frame=k, camera_ns=t) for k, t in enumerate(times)]
    assert rawvideo.write(tmp_path / "video", records) == len(times)
    assert list(rawvideo.read(tmp_path / "video")) == records
    assert played_by_cpp(tmp_path / "video") == (records, "end of file")


def test_unpack_takes_exactly_one_record():
    data = rawvideo.pack(record())
    assert rawvideo.unpack(data) == record()
    before_zero = record(camera_ns=-1, arrived_ns=-2)
    assert rawvideo.unpack(rawvideo.pack(before_zero)) == before_zero
    for wrong in (b"", data[:47], data[:71], data[:-1], data + b"\0"):
        with pytest.raises(FormatError):
            rawvideo.unpack(wrong)


def test_python_pushes_images_and_is_answered(tmp_path_factory):
    """The contract's socket, spoken from Python: one record, then 8 bytes with its frame number."""
    path = tmp_path_factory.mktemp("s") / "eye"
    records = golden_records()
    running = echo("push", path)
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sender:
        sender.settimeout(20)
        for _ in range(200):
            try:
                sender.connect(str(path))
                break
            except OSError:
                assert running.poll() is None, running.stderr.read()
                time.sleep(0.05)
        for r in records:
            sender.sendall(rawvideo.pack(r))
            assert sender.recv(8, socket.MSG_WAITALL) == struct.pack("<Q", r.frame)
    out, error = running.communicate(timeout=30)
    assert error.decode().strip() == "the sender closed"
    assert records[2].arrived_ns == 0, "the one nobody stated, which C++ fills in"
    came = list(rawvideo.records(io.BytesIO(out), "out"))
    assert came[:2] == records[:2]
    assert came[2].arrived_ns > 0 and replace(came[2], arrived_ns=0) == records[2]


@pytest.mark.parametrize("version", [1, 2])
def test_python_pushes_deeper_images_of_either_version(tmp_path_factory, version):
    """A camera of 8 bits takes records of version 1 as well; one of 10 only of 2."""
    path = tmp_path_factory.mktemp("s") / "eye"
    records = golden_records()[:2] if version == 1 else deep_records("mono10p")[:2]
    running = echo("push", path, (64, 48) if version == 1 else (21, 5), None if version == 1 else ("mono10p", 10))
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sender:
        sender.settimeout(20)
        for _ in range(200):
            try:
                sender.connect(str(path))
                break
            except OSError:
                assert running.poll() is None, running.stderr.read()
                time.sleep(0.05)
        for r in records:
            sender.sendall(rawvideo.pack(r, version))
            assert sender.recv(8, socket.MSG_WAITALL) == struct.pack("<Q", r.frame)
    out, error = running.communicate(timeout=30)
    assert error.decode().strip() == "the sender closed"
    assert list(rawvideo.records(io.BytesIO(out), "out")) == records
