"""The raw video format: the document, the golden file, Python and C++ all say the same.

The offsets come from the table in `docs/contracts/raw-video.md`, read here. The C++ side runs as
`xeyes_raw_echo`, which gives back as records the images its cameras gave it: build it first (README)."""

from __future__ import annotations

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

from wl_xeyes import rawvideo
from wl_xeyes.live import Barcode
from wl_xeyes.rawvideo import CutShort, Eye, FormatError, Record

ROOT = Path(__file__).resolve().parent.parent
CONTRACT = ROOT / "docs" / "contracts" / "raw-video.md"
GOLDEN = ROOT / "tests" / "golden" / "raw-v1" / "three_images.bin"
CODES = {"u8": "B", "u16": "H", "u32": "I", "u64": "Q", "i64": "q"}
ONE = 48 + 64 * 48


def golden_records() -> list[Record]:
    """The three images, from the JSON beside them: its numbers, and its rule for the pixels."""
    described = json.loads(GOLDEN.with_suffix(".json").read_text())
    assert (described["format"], described["pixel"]) == (1, "(5 x + 3 y + 50 n) mod 256, n the image's place from 0")
    return [
        Record(pixels=bytes((5 * x + 3 * y + 50 * n) % 256 for y in range(r["height"]) for x in range(r["width"])), **r)
        for n, r in enumerate(described["images"])
    ]


def table() -> list[tuple[int, str, str]]:
    """The contract's rows as (offset, type, field); no field for the magic and the version."""
    rows = re.findall(r"^\| (\d+) \| ([^|]+) \| `?(\w*)`? ?\| ", CONTRACT.read_text(), re.M)
    return [(int(at), kind, name) for at, kind, name in rows]


def echo(how: str, path: Path, size=(64, 48)) -> subprocess.Popen:
    program = Path(os.environ.get("XEYES_BUILD", ROOT / "build")) / "xeyes_raw_echo"
    assert program.is_file(), f"{program.name} is not built: cmake -S . -B build -G Ninja && cmake --build build"
    return subprocess.Popen([program, how, *map(str, size), path], stdout=subprocess.PIPE, stderr=subprocess.PIPE)


def played_by_cpp(path: Path) -> tuple[bytes, str]:
    """What C++'s file camera gave, as records again, and what it said at the end."""
    out, error = echo("file", path).communicate(timeout=30)
    return out, error.decode().strip()


def record(**changes) -> Record:
    return replace(golden_records()[0], **changes)


def test_the_golden_video_reads_in_both_languages(tmp_path):
    data, records = GOLDEN.read_bytes(), golden_records()
    assert len(data) == 3 * ONE
    assert list(rawvideo.read(GOLDEN)) == records
    assert rawvideo.write(tmp_path / "video", records) == 3
    assert (tmp_path / "video").read_bytes() == data
    assert played_by_cpp(GOLDEN) == (data, "end of file")


def test_the_table_alone_reads_the_golden_file():
    """What another package would do with the document and nothing of ours."""
    rows = table()
    assert [at for at, _, _ in rows] == [0, 4, 6, 7, 8, 16, 24, 32, 36, 38, 40]
    ends = [at + (4 if kind == "4 bytes" else struct.calcsize("<" + CODES[kind])) for at, kind, _ in rows]
    assert ends == [at for at, _, _ in rows[1:]] + [48], "every byte once"
    data = GOLDEN.read_bytes()
    assert (data[:4], data[4:6]) == (b"XIMG", b"\1\0")
    for n, wanted in enumerate(golden_records()):
        read = {name: struct.unpack_from("<" + CODES[kind], data, n * ONE + at)[0] for at, kind, name in rows if name}
        assert Record(**read, pixels=data[n * ONE + 48 : (n + 1) * ONE]) == wanted


def test_the_golden_numbers_could_not_be_mistaken_for_one_another():
    """A field read from another's place must show: no two of one image's are alike, but for the eye and barcode."""
    for r in golden_records():
        assert len({r.frame, r.pulse, r.camera_ns, r.exposure_ns, r.width, r.height, r.arrived_ns}) == 7
    assert {r.barcode for r in golden_records()} == set(Barcode)


@pytest.mark.parametrize("changes", [
    dict(eye=2), dict(eye=255), dict(barcode=3), dict(width=0), dict(height=0), dict(width=0, pixels=b""),
    dict(width=63), dict(height=49), dict(pixels=bytes(64 * 48 - 1)), dict(pixels=bytes(64 * 48 + 1)),
    dict(frame=-1), dict(pulse=2**64), dict(camera_ns=2**63), dict(exposure_ns=2**32), dict(width=2**16),
])
def test_what_the_format_forbids_is_refused(changes):
    with pytest.raises(FormatError):
        rawvideo.pack(record(**changes))


@pytest.mark.parametrize("at, value", [(0, 0x59), (4, 2), (5, 1), (6, 2), (7, 3), (36, 0), (38, 0)])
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
    assert played_by_cpp(tmp_path / "video") == (bytes(data[:ONE]), "not an image record")


@pytest.mark.parametrize("kept", [1, 47, 48, 49, ONE - 1])
def test_a_cut_file_gives_its_whole_images_then_says_so(tmp_path, kept):
    data = GOLDEN.read_bytes()[: 2 * ONE + kept]
    (tmp_path / "video").write_bytes(data)
    came = []
    with pytest.raises(CutShort, match=f"cut short, {kept} bytes into a record"):
        for r in rawvideo.read(tmp_path / "video"):
            came.append(r)
    assert came == golden_records()[:2]
    assert played_by_cpp(tmp_path / "video") == (data[: 2 * ONE], "cut short")


def test_an_empty_file_is_a_video_of_no_images(tmp_path):
    assert rawvideo.write(tmp_path / "video", []) == 0
    assert list(rawvideo.read(tmp_path / "video")) == []
    assert played_by_cpp(tmp_path / "video") == (b"", "end of file")


def test_unpack_takes_exactly_one_record():
    data = rawvideo.pack(record())
    assert rawvideo.unpack(data) == record()
    before_zero = record(camera_ns=-1, arrived_ns=-2)
    assert rawvideo.unpack(rawvideo.pack(before_zero)) == before_zero
    for wrong in (b"", data[:47], data[:-1], data + b"\0"):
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
    assert out[: 2 * ONE] == GOLDEN.read_bytes()[: 2 * ONE]
    last = rawvideo.unpack(out[2 * ONE :])
    assert last.arrived_ns > 0 and replace(last, arrived_ns=0) == records[2]
