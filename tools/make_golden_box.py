#!/usr/bin/env python3
"""Write the eye box's golden files, `tests/golden/box-v1/`, or check them.

    python tools/make_golden_box.py           write cases.json, bad.json and records.json
    python tools/make_golden_box.py --check   change nothing; exit 1 and name every file that differs

The box's Rust, the tracker's C++ and Python are all held against these (`docs/contracts/eye-box.md`, part 9). Every number here is an
example or a field's largest: none is a measurement, and no confirmation here was ever given by anybody."""

from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path

from wl_xgaze import eyebox
from wl_xgaze.eyebox import BATCH_HEAD, KINDS, RECORD, REPORT, REQUESTS, STATUS

GOLDEN = Path(__file__).resolve().parent.parent / "tests" / "golden" / "box-v1"
LARGEST = {"B": 0xFF, "H": 0xFFFF, "I": 0xFFFFFFFF, "Q": 0xFFFFFFFFFFFFFFFF, "i": 0x7FFFFFFF}
CONFIRM = 0x8F3A_91C2_5E07_D46B
SESSION = 0xC1D2_E3F4_0516_2738
OPEN = {"session": SESSION, "head": 2, "confirm": CONFIRM, "lamp_mv": 143, "lamps": 1, "flash_delay_us": 70, "flash_us": 1050}
FREE = OPEN | {"head": 1, "lamp_mv": 0}
#: Requests as a tracker sends them.
USUAL: list[tuple[str, str, dict]] = [
    ("report", "report", {}),
    ("train", "train", {"rate_hz": 1000, "body_every": 2}),
    ("train-stop", "train", {"rate_hz": 0, "body_every": 1}),
    ("eye-hold", "eye", {"eye": 0, "what": 1, "at": 123456}),
    ("eye-release", "eye", {"eye": 1, "what": 2, "at": 123506}),
    ("records", "records", {"run": 3, "first": 123440, "n": 10}),
    ("head_fixed", "head_fixed", {"confirm": CONFIRM}),
    ("dark", "dark", {}),
    ("lamp", "lamp", {"mv": 143}),
    ("lamp-zero", "lamp", {"mv": 0}),
    ("session_open-fixed", "session_open", OPEN),
    ("session_open-free", "session_open", FREE),
    ("session_resume", "session_resume", OPEN),
    ("session_confirm-fixed", "session_confirm", {"session": SESSION, "head": 2, "confirm": CONFIRM}),
    ("session_confirm-free", "session_confirm", {"session": SESSION, "head": 1, "confirm": CONFIRM}),
    ("session_close", "session_close", {"session": SESSION}),
    ("session_close-whichever", "session_close", {"session": 0}),
    ("lamp_alive", "lamp_alive", {"confirm": CONFIRM}),
    ("no_animal", "no_animal", {"confirm": CONFIRM}),
    ("behavior_lamps", "behavior_lamps", {"lamps": 2, "flash_delay_us": 70, "flash_us": 1050}),
    ("relay", "relay", {"on": 1}),
    ("move-back", "move", {"slide": 2, "steps": -200}),
]
#: What each request can be refused with, as the contract's table says.
REFUSED = {
    "train": (1, 2), "eye": (2, 3), "records": (2, 3), "head_fixed": (1, 6), "lamp": (1, 2, 6), "session_open": (1, 2, 6),
    "session_resume": (2, 6, 7), "session_confirm": (2, 6, 7), "session_close": (7,), "lamp_alive": (6,), "no_animal": (1, 6),
    "behavior_lamps": (1, 2, 6), "relay": (1, 2), "move": (1, 2, 3),
}  # fmt: skip
IN_A_SESSION = {
    "fw_major": 0, "fw_minor": 1, "fw_patch": 2, "boot_count": 17, "reset_cause": 1, "uptime_ms": 3_600_250,
    "train_hz": 1000, "body_every": 2, "run": 3, "pulse": 123_455,
    "left_what": 2, "left_sent": 123_000, "left_exposures": 122_999, "left_wrong": 1,
    "right_what": 1, "right_sent": 122_990, "right_exposures": 122_990, "right_wrong": 0,
    "setup": 5, "plate": 1, "head": 2, "dark_why": 0, "lamps_why": 8, "released": 0, "setup_left_s": 0,
    "session": SESSION, "lamp_mv": 143, "lamps": 0, "relay": 0, "barcode_age_ms": 412, "faults": 0, "bad_frames": 0,
}  # fmt: skip
STARTED = dict.fromkeys(IN_A_SESSION, 0) | {
    "fw_minor": 1, "fw_patch": 2, "boot_count": 18, "reset_cause": 2, "uptime_ms": 40, "pulse": 0xFFFFFFFF, "dark_why": 1, "lamps_why": 1,
    "barcode_age_ms": 0xFFFF,
}  # fmt: skip
#: One pulse, both eyes triggered, one exposure each. The others are written as what differs.
ONE = dict(zip(RECORD, (0, 0, 0, 1, 1, 12, 1, 1, 14), strict=True))
RECORDS = {
    "both-exposed": ONE,
    "barcode-high": ONE | {"barcode": 1},
    "face": ONE | {"face": 1},
    "face-and-body": ONE | {"face": 1, "body": 1},
    "left-missed": ONE | {"left_exposures": 0, "left_delay": 2047},
    "right-missed": ONE | {"right_exposures": 0, "right_delay": 2047},
    "left-held": ONE | {"left_sent": 0, "left_exposures": 0, "left_delay": 2047},
    "left-held-but-exposed": ONE | {"left_sent": 0},
    "right-twice": ONE | {"right_exposures": 2},
    "right-three-or-more": ONE | {"right_exposures": 3},
    "at-once": ONE | {"left_delay": 0, "right_delay": 0},
    "latest-that-is-counted": ONE | {"left_delay": 2045, "right_delay": 2045},
    "later-than-that": ONE | {"left_delay": 2046, "right_delay": 2046},
    "both-off": dict.fromkeys(ONE, 0) | {"left_delay": 2047, "right_delay": 2047},
    "largest": {name: (1 << bits) - 1 for name, (_, bits) in RECORD.items()} | {"left_delay": 2046, "right_delay": 2046},
}


def largest(fields: tuple[tuple[str, str], ...]) -> dict:
    return {name: LARGEST[code] for name, code in fields}


def batch(n: int, word: int | None = None) -> dict:
    """`n` records, with a face trigger at every 10th pulse and a body trigger at every 20th."""
    first = 123_440
    usual = [eyebox.pack_record(**ONE | {"face": int(p % 10 == 0), "body": int(p % 20 == 0)}) for p in range(first, first + n)]
    return {
        "boot_count": 17, "run": 3, "first": first, "n": n, "left_exposures": 122_999, "left_wrong": 1, "right_exposures": 122_990,
        "right_wrong": 0, "records": usual if word is None else [word] * n,
    }  # fmt: skip


def cases() -> list[dict]:
    wires: list[tuple[str, bytes]] = []

    def add(name: str, wire: bytes) -> None:
        wires.append((name, wire))

    def seq() -> int:
        return (len(wires) * 37 + 1) % 256

    for name, kind, fields in USUAL:
        add(f"{name}.request", eyebox.encode_request(seq(), kind, **fields))
    for kind, (_, fields) in REQUESTS.items():
        if fields:
            add(f"{kind}.request.largest", eyebox.encode_request(255, kind, **largest(fields)))
    add("move.request.smallest", eyebox.encode_request(0, "move", slide=0, steps=-(2**31)))
    add("unknown.request", eyebox.frame(0x7F, seq(), b"\x01\x00\x02"))
    add("unknown.request.of-300", eyebox.frame(0x7F, seq(), b"\x55" * 295))
    for kind in REQUESTS:
        for status, number in STATUS.items():
            if number in REFUSED.get(kind, ()) or (number == 0 and kind not in ("report", "records")):
                add(f"{kind}.answer.{status}", eyebox.encode_reply(seq(), kind, status))
    add("unknown.answer.unknown_kind", eyebox.frame(0xFF, seq(), bytes([STATUS["unknown_kind"]])))
    add("load_begin.answer.bad_image", eyebox.frame(0x30 | eyebox.ANSWER, seq(), bytes([STATUS["bad_image"]])))
    add("report.answer.in-a-session", eyebox.encode_reply(seq(), "report", **IN_A_SESSION))
    add("report.answer.just-started", eyebox.encode_reply(seq(), "report", **STARTED))
    add("report.answer.largest", eyebox.encode_reply(255, "report", **largest(REPORT)))
    add("records.answer", eyebox.encode_reply(seq(), "records", **batch(10)))
    add("batch.of-10", eyebox.encode_batch(seq(), **batch(10)))
    add("batch.of-1", eyebox.encode_batch(seq(), **batch(1)))
    top = eyebox.pack_record(**RECORDS["largest"])
    full = largest(BATCH_HEAD) | {"n": 64, "records": [top] * 64}
    add("batch.largest", eyebox.encode_batch(255, **full))
    add("records.answer.largest", eyebox.encode_reply(255, "records", **full))
    return [{"name": name, **eyebox.decode(wire), "wire": wire.hex()} for name, wire in wires]


def _signed(body: bytes) -> bytes:
    """A body with its CRC, on the wire, whatever its length."""
    return eyebox.cobs_encode(body + struct.pack("<H", eyebox.crc16(body))) + b"\0"


def bad() -> list[dict]:
    lamp = eyebox.encode_request(7, "lamp", mv=143)
    flipped = bytearray(eyebox.cobs_decode(lamp[:-1]))
    flipped[3] ^= 0x10
    report, answer, ask = KINDS["report"], eyebox.ANSWER, bytes([1, KINDS["lamp"], 7])
    ten = eyebox.cobs_decode(eyebox.encode_batch(9, **batch(10))[:-1])[3:-2]
    made = [
        ("a-level-changed-on-the-way", eyebox.cobs_encode(bytes(flipped)) + b"\0", "crc"),
        ("a-crc-high-byte-first", eyebox.cobs_encode(ask + b"\x8f\x00" + struct.pack(">H", eyebox.crc16(ask + b"\x8f\x00"))) + b"\0", "crc"),
        ("a-group-past-the-end", lamp[:-3] + b"\0", "cobs"),
        ("a-lone-code", b"\x05\0", "cobs"),
        ("a-body-of-4", _signed(b"\x01\x01"), "short"),
        ("a-body-of-1", b"\x02\x01\0", "short"),
        ("a-body-of-301", _signed(bytes([1, 0x7F, 7]) + b"\x55" * 148 + b"\0" + b"\x55" * 147), "long"),
        ("a-run-of-303", b"\x01" * 303 + b"\0", "long"),
        ("version-0", eyebox.frame(report, 7, b"", version=0), "version"),
        ("version-2", eyebox.frame(report, 7, b"", version=2), "version"),
        ("kind-0x40", eyebox.frame(0x40, 7, b""), "kind"),
        ("a-report-with-a-payload", eyebox.frame(report, 7, b"\x01"), "length"),
        ("a-lamp-of-1-byte", eyebox.frame(KINDS["lamp"], 7, b"\x8f"), "length"),
        ("a-lamp-of-3-bytes", eyebox.frame(KINDS["lamp"], 7, b"\x8f\0\0"), "length"),
        ("an-open-without-its-last-byte", eyebox.frame(KINDS["session_open"], 7, b"\x02" * 23), "length"),
        ("an-answer-without-a-status", eyebox.frame(KINDS["dark"] | answer, 7, b""), "length"),
        ("a-report-of-71-bytes", eyebox.frame(report | answer, 7, b"\0" * 71), "length"),
        ("a-report-that-is-a-status", eyebox.frame(report | answer, 7, b"\0"), "length"),
        ("records-that-say-only-ok", eyebox.frame(KINDS["records"] | answer, 7, b"\0"), "length"),
        ("a-batch-with-a-record-too-few", eyebox.frame(KINDS["batch"], 7, ten[:-4]), "length"),
        ("a-batch-of-none", eyebox.frame(KINDS["batch"], 7, ten[:9] + b"\0" + ten[10:26]), "length"),
        ("a-batch-of-65", eyebox.frame(KINDS["batch"], 7, ten[:9] + b"\x41" + ten[10:26] + ten[26:30] * 65), "length"),
        ("status-8", eyebox.frame(KINDS["dark"] | answer, 7, b"\x08"), "status"),
    ]
    return [{"name": name, "wire": wire.hex(), "error": error} for name, wire, error in made]


def records() -> list[dict]:
    return [{"name": name, "word": eyebox.pack_record(**fields), "fields": fields} for name, fields in RECORDS.items()]


def files() -> dict[str, bytes]:
    """One case a line, so that a change shows which."""
    made = {"cases.json": cases(), "bad.json": bad(), "records.json": records()}
    return {name: ("[\n" + ",\n".join(json.dumps(case) for case in listed) + "\n]\n").encode() for name, listed in made.items()}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Write or check the eye box's golden files.")
    parser.add_argument("--check", action="store_true", help="change nothing; exit 1 if a file differs")
    parser.add_argument("--dir", type=Path, default=GOLDEN, help="where (default: tests/golden/box-v1)")
    args = parser.parse_args(argv)
    made = files()
    if not args.check:
        args.dir.mkdir(parents=True, exist_ok=True)
        for name, data in made.items():
            (args.dir / name).write_bytes(data)
        print(f"wrote {len(made)} files")
        return 0
    there = {path.name: path.read_bytes() for path in args.dir.iterdir()} if args.dir.is_dir() else {}
    wrong = [f"missing: {name}" for name in made.keys() - there.keys()]
    wrong += [f"not one of ours: {name}" for name in there.keys() - made.keys()]
    wrong += [f"differs: {name}" for name in made.keys() & there.keys() if made[name] != there[name]]
    print("\n".join(sorted(wrong)) or f"{len(made)} files as the code writes them")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
