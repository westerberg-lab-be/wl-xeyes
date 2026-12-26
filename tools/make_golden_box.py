#!/usr/bin/env python3
"""Write the eye box's golden files, `tests/golden/box-v1/`, or check them.

    python tools/make_golden_box.py           write cases, bad, records, stream, traces and restarts.json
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
from wl_xgaze.eyebox import BATCH_HEAD, KINDS, RECORD, REPORT, REQUESTS, STATUS, HeadState, Memory, Release

GOLDEN = Path(__file__).resolve().parent.parent / "tests" / "golden" / "box-v1"
LARGEST = {"B": 0xFF, "H": 0xFFFF, "I": 0xFFFFFFFF, "Q": 0xFFFFFFFFFFFFFFFF, "i": 0x7FFFFFFF}
CONFIRM = 0x0000_0011_5E07_D46B  #: made in the start whose `boot_count` is 17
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
    ("dark", "dark", {"silence": 0}),
    ("dark-for-silence", "dark", {"silence": 1}),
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
    ("behavior_return", "behavior_return", {"session": SESSION, "number": CONFIRM}),
    ("behavior_lamps", "behavior_lamps", {"lamps": 2, "flash_delay_us": 70, "flash_us": 1050}),
    ("relay", "relay", {"on": 1}),
    ("move-back", "move", {"slide": 2, "steps": -200}),
]
#: What each request can be refused with, as the contract's table says.
REFUSED = {
    "train": (1, 2), "eye": (2, 3), "records": (2, 3), "head_fixed": (1, 6, 8), "dark": (8,), "lamp": (1, 2, 6, 8),
    "session_open": (1, 2, 6, 8), "session_resume": (2, 6, 7, 8), "session_confirm": (2, 6, 7, 8), "session_close": (7, 8), "lamp_alive": (6,),
    "no_animal": (1, 6, 8), "behavior_lamps": (1, 2, 6, 8), "behavior_return": (6, 7, 8), "relay": (1, 2), "move": (1, 2, 3),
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


ONE_WORD = eyebox.pack_record(**ONE)


def largest(fields: tuple[tuple[str, str], ...]) -> dict:
    return {name: LARGEST[code] for name, code in fields}


def each_its_own(fields: tuple[tuple[str, str], ...]) -> dict:
    """No two fields of one type alike, so that two that were swapped are seen. No box says such a report."""
    return {name: (at + 1) * {"B": 1, "H": 0x0101, "I": 0x01010101, "Q": 0x0101010101010101, "i": -3}[code] for at, (name, code) in enumerate(fields)}


def batch(n: int, word: int | None = None) -> dict:
    """`n` records, with a face trigger at every 10th pulse and a body trigger at every 20th."""
    first = 123_440
    usual = [eyebox.pack_record(**ONE | {"face": int(p % 10 == 0), "body": int(p % 20 == 0)}) for p in range(first, first + n)]
    return {
        "boot_count": 17, "run": 3, "first": first, "n": n, "left_exposures": 122_999, "left_wrong": 1, "right_exposures": 122_990,
        "right_wrong": 0, "records": usual if word is None else [word] * n,
    }  # fmt: skip


def full_group() -> bytes:
    """A body of 254 bytes without a zero: one full COBS group and nothing after it."""
    return next(wire for seq in range(1, 256) if len(wire := eyebox.frame(0x7F, seq, b"\x55" * 249)) == 256)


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
    add("report.answer.each-its-own", eyebox.encode_reply(seq(), "report", **each_its_own(REPORT)))
    for kind in ("train", "eye", "records", "session_open", "session_resume", "session_confirm", "behavior_lamps", "behavior_return", "move"):
        add(f"{kind}.request.each-its-own", eyebox.encode_request(seq(), kind, **each_its_own(REQUESTS[kind][1])))
    add("batch.each-its-own", eyebox.encode_batch(seq(), **each_its_own(BATCH_HEAD) | {"n": 3, "records": [ONE_WORD, 1, 2]}))
    add("unknown.request.a-full-group-ends-it", full_group())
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
        ("a-report-of-73-bytes", eyebox.frame(report | answer, 7, b"\0" * 73), "length"),
        ("a-report-that-is-a-status", eyebox.frame(report | answer, 7, b"\0"), "length"),
        ("records-that-say-only-ok", eyebox.frame(KINDS["records"] | answer, 7, b"\0"), "length"),
        ("a-batch-with-a-record-too-few", eyebox.frame(KINDS["batch"], 7, ten[:-4]), "length"),
        ("a-batch-of-none", eyebox.frame(KINDS["batch"], 7, ten[:9] + b"\0" + ten[10:26]), "length"),
        ("a-batch-of-65", eyebox.frame(KINDS["batch"], 7, ten[:9] + b"\x41" + ten[10:26] + ten[26:30] * 65), "length"),
        ("a-batch-shorter-than-its-head", eyebox.frame(KINDS["batch"], 7, ten[:25]), "length"),
        ("an-answer-of-an-unknown-kind-with-2-bytes", eyebox.frame(0x7F | answer, 7, b"\0\0"), "length"),
        ("status-9", eyebox.frame(KINDS["dark"] | answer, 7, b"\x09"), "status"),
        ("a-crc-and-a-version-that-are-wrong", eyebox.cobs_encode(b"\x02\x01\x07\x11\x22") + b"\0", "crc"),
        ("a-version-and-a-kind-that-are-wrong", eyebox.frame(0x40, 7, b"", version=2), "version"),
        ("a-version-and-a-length-that-are-wrong", eyebox.frame(report, 7, b"\x01", version=2), "version"),
        ("a-length-and-a-status-that-are-wrong", eyebox.frame(KINDS["dark"] | answer, 7, b"\x09\x09"), "length"),
        ("a-run-of-303-with-a-group-past-the-end", b"\xff" * 303 + b"\0", "long"),
    ]
    return [{"name": name, "wire": wire.hex(), "error": error} for name, wire, error in made]


def records() -> list[dict]:
    return [{"name": name, "word": eyebox.pack_record(**fields), "fields": fields} for name, fields in RECORDS.items()]


def streams() -> list[dict]:
    lamp, dark = eyebox.encode_request(7, "lamp", mv=143), eyebox.encode_request(8, "dark", silence=0)
    done, unasked = eyebox.encode_reply(8, "dark", "ok"), eyebox.encode_batch(200, **batch(1))
    broken = lamp[:4] + bytes([lamp[4] ^ 1 or 2]) + lamp[5:]
    made = [
        ("two-frames", "box", lamp + dark),
        ("empty-runs-are-nothing", "box", b"\0\0" + lamp + b"\0\0\0" + dark + b"\0"),
        ("half-a-frame-ended-by-a-new-programs-zero", "box", lamp[:5] + b"\0" + dark),
        ("half-a-frame-that-runs-into-the-next", "box", lamp[:5] + dark + lamp),
        ("a-frame-without-its-end-is-not-judged", "box", dark + lamp[:-1]),
        ("a-broken-frame-costs-only-itself", "box", lamp + broken + dark),
        ("a-run-of-1000-is-one-fault", "box", b"\x55" * 1000 + b"\0" + dark),
        ("a-run-of-1000-without-an-end", "box", dark + b"\x55" * 1000),
        ("an-empty-group-after-a-full-one", "box", full_group()[:-1] + b"\x01\0"),
        ("an-answer-at-the-box", "box", done + dark),
        ("a-batch-at-the-box", "box", unasked + dark),
        ("a-request-at-the-tracker", "tracker", lamp + done),
        ("a-batch-between-a-request-and-its-answer", "tracker", unasked + done),
        ("kind-0x40-at-the-tracker", "tracker", eyebox.frame(0x40, 7, b"") + done),
    ]
    return [{"name": name, "reader": who, "wire": wire.hex(), "found": eyebox.read_stream(wire, who)} for name, who, wire in made]


# Traces: requests, times and restarts ------------------------------------------------------------------------------------------------

FLASH = {"lamps": 1, "flash_delay_us": 70, "flash_us": 1050}
STEADY = {"lamps": 2, "flash_delay_us": 70, "flash_us": 1050}
NO_LAMPS = {"lamps": 0, "flash_delay_us": 0, "flash_us": 0}
START = 17  #: the first `boot_count` of a trace's box: its flash has counted one less
AFTER = 1 << 32  #: what a number made one start later has more


def of(number: int, start: int = START) -> int:
    """A confirmation made for that start of the box."""
    return start * AFTER + number


FIRST, LAST, NEW, NEWER, FOREIGN = of(1000), of(1001), of(2002), of(3003), of(4004, START - 1)
OURS, OTHER = 77, 88
AS_FIXED = {"session": OURS, "head": 2, "lamp_mv": 1500} | FLASH
AS_FREE = {"session": OURS, "head": 1, "lamp_mv": 0} | FLASH
THEN = ("head", "session", "lamp_mv", "lamps", "dark_why", "lamps_why", "setup_left_s", "faults", "boot_count", "reset_cause")
OUT = ("level_mv", "eye_lamp_supply", "flash_delay_us", "flash_us", "steady", "behavior_supply")


def ask(kind: str, at: int = 0, **fields) -> dict:
    return {"at": at, "do": "ask", "kind": kind, **fields}


def restart(at: int = 0, note: str = "as it was", cause: int = eyebox.WATCHDOG, **more: str) -> dict:
    return {"at": at, "do": "restart", "cause": cause, "note": note, **more}


def wait(at: int) -> dict:
    return {"at": at, "do": "wait"}


def flash(how: str, at: int = 0) -> dict:
    return {"at": at, "do": "flash", "is": how}


def says(head: int, confirm: int, at: int = 0) -> dict:
    return ask("session_confirm", at, session=OURS, head=head, confirm=confirm)


OPENED = ask("session_open", confirm=LAST, **AS_FIXED)
OPENED_FREE = ask("session_open", confirm=LAST, **AS_FREE)
HUSH = ask("dark", silence=1)  #: the tracker's own, after 60 s without an answer
DARK, AGAIN = ask("dark", silence=0), ask("session_resume", confirm=LAST, **AS_FIXED)
COME = ask("behavior_return", session=OURS, number=LAST + AFTER)
#: How a new box comes into each of the contract's states at 0 ms, lit as far as the state allows. `LAST` is the last confirmation.
INTO = {
    "NONE": [OPENED, ask("session_close", session=OURS)],
    "SETUP": [ask("head_fixed", confirm=LAST), ask("lamp", mv=900)],
    "EMPTY": [ask("no_animal", confirm=LAST), ask("lamp", mv=900), ask("behavior_lamps", **FLASH)],
    "FIXED": [OPENED],
    "FREED": [ask("session_open", confirm=FIRST, **AS_FIXED), DARK, says(1, LAST)],
    "FREE": [OPENED_FREE],
    "LOST": [OPENED, DARK],
    "LOST-FREE": [OPENED_FREE, DARK],
}
INTO |= {f"KEPT-{state}": [*INTO[state], restart()] for state in ("FIXED", "FREED", "FREE")}
INTO |= {"CUT": [OPENED, restart(cause=eyebox.POWER_ON)], "CUT-FREE": [OPENED_FREE, restart(cause=eyebox.POWER_ON)]}
INTO |= {"BACK": [*INTO["CUT"], COME], "BACK-FREE": [*INTO["CUT-FREE"], COME]}


def of_free(state: str) -> bool:
    """Whether `LAST` was a "free" there."""
    return "FREE" in state


def new(state: str) -> int:
    """A number never seen, made for the start in which the box is there."""
    return NEW + AFTER * state.startswith(("KEPT", "CUT", "BACK"))


def last(state: str) -> int:
    """The number given last: the confirmation, or in BACK the one that keeps the behavior lamps lit."""
    return LAST + AFTER * state.startswith("BACK")


def the_same_open(state: str) -> dict:
    return {"confirm": FIRST if "FREED" in state else LAST} | (AS_FREE if of_free(state) and "FREED" not in state else AS_FIXED)


def the_same_resume(state: str) -> dict:
    return {"confirm": last(state)} | (AS_FREE if of_free(state) else AS_FIXED)


def confirming(confirm: int, head: int, session: int = OURS) -> dict:
    return {"session": session, "head": head, "confirm": confirm}


#: The contract's events, by the words of its table.
EVENTS = {
    "head_fixed, new": lambda s: ("head_fixed", {"confirm": new(s)}),
    "head_fixed, of another start": lambda s: ("head_fixed", {"confirm": FOREIGN}),
    "head_fixed, the last": lambda s: ("head_fixed", {"confirm": last(s)}),
    "head_fixed, 0": lambda s: ("head_fixed", {"confirm": 0}),
    "no_animal, new": lambda s: ("no_animal", {"confirm": new(s)}),
    "no_animal, of another start": lambda s: ("no_animal", {"confirm": FOREIGN}),
    "no_animal, the last": lambda s: ("no_animal", {"confirm": last(s)}),
    "no_animal, 0": lambda s: ("no_animal", {"confirm": 0}),
    "lamp, another level above 0": lambda s: ("lamp", {"mv": 5000}),
    "lamp, 0": lambda s: ("lamp", {"mv": 0}),
    "lamp, above 5000": lambda s: ("lamp", {"mv": 5001}),
    "behavior_lamps, another mode or flash": lambda s: ("behavior_lamps", STEADY),
    "behavior_lamps, dark": lambda s: ("behavior_lamps", NO_LAMPS),
    "behavior_lamps, out of range": lambda s: ("behavior_lamps", FLASH | {"flash_us": 1051}),
    "session_open, fixed, new": lambda s: ("session_open", {"confirm": new(s)} | AS_FIXED | {"session": OTHER}),
    "session_open, free, new": lambda s: ("session_open", {"confirm": new(s)} | AS_FREE | {"session": OTHER}),
    "session_open, fixed, of another start": lambda s: ("session_open", {"confirm": FOREIGN} | AS_FIXED | {"session": OTHER}),
    "session_open, another session with the last": lambda s: ("session_open", {"confirm": last(s)} | AS_FIXED | {"session": OTHER}),
    "session_open, confirmation 0": lambda s: ("session_open", {"confirm": 0} | AS_FIXED | {"session": OTHER}),
    "session_open, out of range": lambda s: ("session_open", {"confirm": new(s)} | AS_FIXED | {"session": OTHER, "lamp_mv": 5001}),
    "session_open, the one that opened its session, again": lambda s: ("session_open", the_same_open(s)),
    "session_resume, its session, the last": lambda s: ("session_resume", the_same_resume(s)),
    "session_resume, its session, the last, another level, mode, flash or head": lambda s: (
        "session_resume", the_same_resume(s) | {"flash_us": 1049}),
    "session_resume, its session as free, new": lambda s: ("session_resume", {"confirm": new(s)} | AS_FREE),
    "session_resume, its session as fixed, new": lambda s: ("session_resume", {"confirm": new(s)} | AS_FIXED),
    "session_resume, its session, confirmation 0": lambda s: ("session_resume", the_same_resume(s) | {"confirm": 0}),
    "session_resume, another session, new": lambda s: ("session_resume", {"confirm": new(s)} | AS_FIXED | {"session": OTHER}),
    "session_resume, out of range": lambda s: ("session_resume", {"confirm": new(s)} | AS_FREE | {"lamp_mv": 1}),
    "session_confirm, its session, fixed, new": lambda s: ("session_confirm", confirming(new(s), 2)),
    "session_confirm, its session, free, new": lambda s: ("session_confirm", confirming(new(s), 1)),
    "session_confirm, its session, free, of another start": lambda s: ("session_confirm", confirming(FOREIGN, 1)),
    "session_confirm, its session, the last": lambda s: ("session_confirm", confirming(last(s), 1 if of_free(s) else 2)),
    "session_confirm, its session, the last with the other head": lambda s: ("session_confirm", confirming(last(s), 2 if of_free(s) else 1)),
    "session_confirm, its session, confirmation 0": lambda s: ("session_confirm", confirming(0, 1)),
    "session_confirm, another session, new": lambda s: ("session_confirm", confirming(new(s), 1, OTHER)),
    "session_confirm, head not 1 or 2": lambda s: ("session_confirm", confirming(new(s), 3)),
    "session_close, its session": lambda s: ("session_close", {"session": OURS}),
    "session_close, 0": lambda s: ("session_close", {"session": 0}),
    "session_close, another session": lambda s: ("session_close", {"session": OTHER}),
    "dark": lambda s: ("dark", {"silence": 0}),
    "dark, for silence": lambda s: ("dark", {"silence": 1}),
    "lamp_alive, the last": lambda s: ("lamp_alive", {"confirm": last(s)}),
    "lamp_alive, another or 0": lambda s: ("lamp_alive", {"confirm": new(s)}),
    "behavior_return, its session, new": lambda s: ("behavior_return", {"session": OURS, "number": new(s)}),
    "behavior_return, its session, of another start": lambda s: ("behavior_return", {"session": OURS, "number": FOREIGN}),
    "behavior_return, its session, the last": lambda s: ("behavior_return", {"session": OURS, "number": last(s)}),
    "behavior_return, its session, 0": lambda s: ("behavior_return", {"session": OURS, "number": 0}),
    "behavior_return, another session, new": lambda s: ("behavior_return", {"session": OTHER, "number": new(s)}),
    "load_begin": lambda s: ("load_begin", {}),
}  # fmt: skip
#: Those that no request makes.
SILENT = "60 s without lamp_alive; for what waits, 60 s since the start"
OVER = "30 minutes since the confirmation"
RESTARTS = "the box restarts without a loss of power, and can tell"
POWER_LOST = "the box restarts after a loss of power, or for a cause that is not bridged"
IN_DOUBT = "the box restarts, its note in doubt or missing"


def by_event(event: str, state: str) -> list[dict]:
    if event == SILENT:
        return [wait(59_999), wait(60_000)]
    if event == OVER:
        return [*(ask("lamp_alive", at, confirm=last(state)) for at in range(50_000, 1_800_000, 50_000)), wait(1_799_999), wait(1_800_000)]
    if event == RESTARTS:
        return [restart(500)]
    if event == POWER_LOST:
        return [restart(500, cause=eyebox.POWER_ON)]
    if event == IN_DOUBT:
        return [restart(500, "damaged")]
    kind, fields = EVENTS[event](state)
    return [ask(kind, 500, **fields)]


def confirmed_by(state: str, come_from: str = "NONE") -> dict:
    """What gives that state a new confirmation."""
    confirm = new(come_from)
    return {
        "SETUP": ask("head_fixed", 500, confirm=confirm), "EMPTY": ask("no_animal", 500, confirm=confirm),
        "FIXED": ask("session_open", 500, confirm=confirm, **AS_FIXED), "FREE": ask("session_open", 500, confirm=confirm, **AS_FREE),
        "FREED": says(1, confirm, 500),
    }[state]  # fmt: skip


#: Told as they would happen. Each one's `released` is both modes unless it is said.
STORIES: dict[str, list[dict]] = {
    "a box that never had a note": [wait(0), AGAIN, OPENED, ask("session_open", confirm=NEW, **AS_FIXED)],
    "back on by itself": [OPENED, ask("lamp_alive", 1000, confirm=LAST), restart(1500), ask("lamp_alive", 2000, confirm=LAST), AGAIN | {"at": 2100},
                          AGAIN | {"at": 2150}, ask("lamp_alive", 3000, confirm=LAST), wait(62_999), wait(63_000)],
    "said free, box restarts, a tracker that forgot wrongly": [OPENED, DARK, says(1, NEW), restart(100), AGAIN | {"at": 200}, says(2, LAST, 300),
                                                               says(2, NEW, 400), ask("session_resume", 500, confirm=NEW, **AS_FREE)],
    "dark, box restarts, the old copy": [OPENED, DARK, restart(100), AGAIN | {"at": 200}, says(2, NEW + AFTER, 300)],
    "closed, box restarts, the old copy": [OPENED, ask("session_close", session=OURS), restart(100), AGAIN | {"at": 200}, says(2, LAST, 300),
                                           ask("head_fixed", 400, confirm=LAST), ask("session_open", 500, confirm=LAST, **AS_FIXED)],
    "silence, box restarts, the old copy": [OPENED, wait(60_000), restart(60_100), AGAIN | {"at": 60_200}],
    "lamp 0, box restarts, the old copy": [OPENED, ask("lamp", mv=0), restart(100), AGAIN | {"at": 200}, says(2, NEW + AFTER, 300)],
    "lamp 0 just after a restart": [OPENED, restart(100), ask("lamp", 200, mv=0), AGAIN | {"at": 300}],
    "behavior_lamps 0, box restarts, the old copy": [OPENED, ask("behavior_lamps", **NO_LAMPS), restart(100), AGAIN | {"at": 200}],
    "dark just after a restart": [OPENED, restart(100), DARK | {"at": 200}, AGAIN | {"at": 300}],
    "a refused resume, box restarts, the right one": [OPENED, restart(100), AGAIN | {"at": 200, "lamp_mv": 1499}, restart(300), AGAIN | {"at": 400}],
    "a setup's confirmation after a restart": [*INTO["SETUP"], restart(100), ask("head_fixed", 200, confirm=LAST), ask("no_animal", 200, confirm=LAST),
                                               ask("head_fixed", 300, confirm=NEW + AFTER)],
    "fixed, free, fixed again, box restarts": [OPENED, DARK, says(1, NEW), DARK, says(2, NEWER), restart(100),
                                               ask("session_resume", 200, confirm=NEWER, **AS_FIXED)],
    "opened free, box restarts, fixed is refused": [OPENED_FREE, restart(100), ask("session_resume", 200, confirm=LAST, **AS_FREE), DARK | {"at": 300},
                                                    says(2, NEW + AFTER, 400)],
    "a resume as free never lights the eye lamp": [OPENED, restart(100), ask("session_resume", 200, confirm=LAST, **AS_FREE), AGAIN | {"at": 300}],
    "a resume never brings a new number": [OPENED, DARK, restart(100), ask("session_resume", 200, confirm=NEW + AFTER, **AS_FIXED),
                                           says(2, NEW + AFTER, 300), says(2, NEWER + AFTER, 400)],
    "59.999 s after the start": [OPENED, restart(5000), AGAIN | {"at": 64_999}],
    "60 s after the start": [OPENED, restart(5000), wait(64_999), AGAIN | {"at": 65_000}, restart(65_100), AGAIN | {"at": 65_200}],
    "a resume gives a fresh 60 s": [OPENED, restart(5000), AGAIN | {"at": 30_000}, AGAIN | {"at": 50_000}, wait(89_999), wait(90_000)],
    "the same open again after a restart": [OPENED, restart(100), OPENED | {"at": 200}, AGAIN | {"at": 300}],
    "two restarts": [OPENED, restart(5000), restart(50_000), AGAIN | {"at": 109_999}],
    "a restart in a session keeps what it forbids": [OPENED, restart(100), ask("load_begin", 200), ask("head_fixed", 200, confirm=NEW + AFTER),
                                                     ask("no_animal", 200, confirm=NEWER + AFTER), AGAIN | {"at": 300}],
    "a session from before is closed with 0": [OPENED, restart(100), wait(100_000), ask("session_close", 100_100, session=0),
                                               ask("head_fixed", 100_200, confirm=NEW + AFTER)],
    "a close of another session just after a restart": [OPENED, restart(100), ask("session_close", 200, session=OTHER), AGAIN | {"at": 300}],
    "a number refused with 1 has ended": [OPENED, ask("head_fixed", confirm=NEW), ask("session_close", 200, session=OURS), ask("head_fixed", 300, confirm=NEW)],
    "a number refused with 1, box restarts": [OPENED, ask("head_fixed", confirm=NEW), restart(100), ask("session_close", 200, session=OURS),
                                              ask("head_fixed", 300, confirm=NEW)],
    "lit past 2^32 ms": [OPENED | {"at": 2**32 - 30_000}, wait(2**32 + 29_999), wait(2**32 + 30_000)],
    "without eyes, a box restart": [ask("session_open", confirm=LAST, **AS_FREE), DARK, says(1, NEW), restart(100),
                                    ask("session_resume", 200, confirm=NEW, **AS_FREE)],
}  # fmt: skip
for _note in ("missing", "damaged", "half written", "another version", "another length"):
    STORIES[f"a note that is {_note}"] = [OPENED, restart(100, _note), AGAIN | {"at": 200}, says(2, NEW + AFTER, 300),
                                          ask("session_open", 400, confirm=NEWER + AFTER, **AS_FIXED), restart(500),
                                          ask("session_resume", 600, confirm=NEWER + AFTER, **AS_FIXED)]  # fmt: skip
for _how in ("full", "dead"):
    for _state, _from in (("SETUP", "NONE"), ("EMPTY", "NONE"), ("FIXED", "SETUP"), ("FREE", "NONE"), ("FREED", "LOST"), ("FREED", "KEPT-FIXED")):
        STORIES[f"a flash that is {_how}: {_from} to {_state}"] = [*INTO[_from], flash(_how), confirmed_by(_state, _from), flash("good", 600), DARK | {"at": 700}]
    for _end in (DARK, ask("session_close", session=OURS), ask("lamp", mv=0), ask("behavior_lamps", **NO_LAMPS)):
        STORIES[f"a flash that is {_how}: {_end['kind']} in FIXED"] = [
            OPENED, flash(_how), _end | {"at": 500}, _end | {"at": 600}, flash("good", 700), _end | {"at": 800}, restart(900), AGAIN | {"at": 1000}]  # fmt: skip
    STORIES[f"a flash that is {_how}: 60 s of silence"] = [OPENED, flash(_how), wait(60_000), DARK | {"at": 60_100}]
for _cut in ("before", "half", "after"):
    for _state, _from in (("FIXED", "NONE"), ("FIXED", "SETUP"), ("FREED", "LOST"), ("FREED", "KEPT-FIXED")):
        _asked = confirmed_by(_state, _from)
        STORIES[f"power cut {_cut}: {_from} to {_state}"] = [*INTO[_from], _asked | {"cut": _cut},
                                                             ask("session_resume", 600, confirm=new(_from), **(AS_FREE if _state == "FREED" else AS_FIXED)),
                                                             AGAIN | {"at": 700}]  # fmt: skip
    for _end in (DARK, ask("session_close", session=OURS), ask("lamp", mv=0)):
        for _from in ("FIXED", "KEPT-FIXED"):
            STORIES[f"power cut {_cut}: {_end['kind']} in {_from}"] = [*INTO[_from], _end | {"at": 500, "cut": _cut}, _end | {"at": 600}, AGAIN | {"at": 700}]
for _how in ("full", "dead"):
    STORIES |= {
        f"a flash that is {_how}: a resume lights nothing": [OPENED, restart(100), flash(_how, 200), AGAIN | {"at": 300}, AGAIN | {"at": 400}, DARK | {"at": 500},
                                                             flash("good", 600), says(2, NEW + AFTER, 700)],
        f"a flash that is {_how}: a request refused with 1 beside a lamp": [OPENED, flash(_how), ask("head_fixed", 100, confirm=NEW),
                                                                          ask("session_open", 100, confirm=NEWER, **AS_FREE), flash("good", 200), restart(300),
                                                                          AGAIN | {"at": 400}],
        f"a flash that is {_how} as the box starts: no count, no light": [
            OPENED, flash(_how, 100), restart(200), AGAIN | {"at": 300}, says(2, of(2002, 0), 400), says(1, NEW, 500), ask("session_close", 600, session=OURS),
            ask("session_open", 700, confirm=of(3003, 0), **AS_FIXED), ask("head_fixed", 700, confirm=of(5005, 0)), ask("lamp", 700, mv=900),
            ask("no_animal", 700, confirm=of(6006, 0)), flash("good", 800), restart(900), ask("head_fixed", 1000, confirm=NEW + AFTER)],
        f"a flash that is {_how} for one start only": [OPENED, flash(_how, 100), restart(200), flash("good", 300), restart(400), AGAIN | {"at": 500}],
    }  # fmt: skip
_CLOSED = ask("session_close", 200, session=OURS)
for _cause in (*range(8), 255):  # 6 and above: no cause has such a number
    STORIES[f"a restart for cause {_cause}"] = [
        OPENED, restart(100, cause=_cause), AGAIN | {"at": 200}, AGAIN | {"at": 300}, says(2, NEW + AFTER, 400), restart(500),
        ask("session_resume", 600, confirm=NEW + AFTER, **AS_FIXED)]  # fmt: skip
STORIES |= {
    "a power cut, then a restart that would be bridged": [OPENED, restart(100, cause=eyebox.POWER_ON), restart(200), AGAIN | {"at": 300}],
    "a restart that is bridged, then a power cut": [OPENED, restart(100), restart(200, cause=eyebox.POWER_ON), AGAIN | {"at": 300}],
    "a power cut with a free head": [OPENED_FREE, restart(100, cause=eyebox.POWER_ON), ask("session_resume", 200, confirm=LAST, **AS_FREE), says(1, NEW + AFTER, 300)],
    "a power cut, a flash that is dead, then a restart that would be bridged": [
        OPENED, flash("dead", 100), restart(200, cause=eyebox.POWER_ON), flash("good", 300), restart(400), AGAIN | {"at": 500}, says(2, NEW + AFTER, 600)],
    "a power cut, a flash that takes no note and no zeros, then a restart that would be bridged": [
        OPENED, flash("no notes", 100), restart(200, cause=eyebox.POWER_ON), AGAIN | {"at": 250}, flash("good", 300), restart(400), AGAIN | {"at": 500},
        says(2, NEW + 2 * AFTER, 600), restart(700), ask("session_resume", 800, confirm=NEW + 2 * AFTER, **AS_FIXED)],
    "a power cut, a flash that takes no note and no zeros, nothing asked, then a restart that would be bridged": [
        OPENED, flash("no notes", 100), restart(200, cause=eyebox.POWER_ON), flash("good", 300), restart(400), AGAIN | {"at": 500}],
    "a flash that takes no note and no zeros, a restart that is bridged": [OPENED, flash("no notes", 100), restart(200), AGAIN | {"at": 300}],
    "a power cut, a flash that is full": [OPENED, flash("full"), restart(100, cause=eyebox.POWER_ON), flash("good", 200), restart(300), AGAIN | {"at": 400}],
}  # fmt: skip
STORIES |= {
    "zeros are something that was there": [OPENED, flash("full"), DARK, flash("good", 100), restart(200), restart(300),
                                           ask("session_open", 400, confirm=NEW + 2 * AFTER, **AS_FIXED)],
    "a flash that is nearly full": [flash("nearly full"), OPENED, DARK | {"at": 100}, restart(200), says(2, NEW + AFTER, 300)],
    "the count of the starts is lost": [OPENED, restart(100, count="lost"), AGAIN | {"at": 200}, says(2, of(2002, 0), 300), says(2, NEW, 300), says(2, NEW + AFTER, 300),
                                        _CLOSED | {"at": 400}, ask("head_fixed", 500, confirm=of(3003, 0)), ask("lamp", 500, mv=900), restart(600),
                                        ask("head_fixed", 700, confirm=NEW + AFTER)],
    "an old number, its note gone": [OPENED, DARK, restart(100, "missing"), ask("session_open", 200, confirm=LAST, **AS_FIXED), ask("head_fixed", 300, confirm=LAST),
                                     ask("no_animal", 300, confirm=LAST)],
    "a number never seen, made before the restart": [restart(100), ask("head_fixed", 200, confirm=NEW), ask("session_open", 200, confirm=NEWER, **AS_FIXED)],
    "a number made for a start to come": [ask("head_fixed", confirm=NEW + AFTER), restart(100), ask("head_fixed", 200, confirm=NEW + AFTER)],
    "the 64 that ended last": [*(ask("head_fixed", confirm=of(n)) for n in range(1, 66)), ask("lamp", mv=900), DARK, ask("head_fixed", confirm=of(2)),
                               ask("no_animal", confirm=of(3)), ask("session_open", confirm=of(4), **AS_FIXED)],
    "two restarts, a resume, and a third": [OPENED, restart(100), restart(200), AGAIN | {"at": 300}, restart(400), AGAIN | {"at": 500}, DARK | {"at": 600},
                                            restart(700), AGAIN | {"at": 800}],
}  # fmt: skip
for _cut in ("before", "half", "after"):
    STORIES |= {
        f"power cut {_cut} the count of a start": [OPENED, restart(100, cut=_cut), AGAIN | {"at": 200}],
        f"power cut {_cut}: a resume": [OPENED, restart(100), AGAIN | {"at": 200, "cut": _cut}, AGAIN | {"at": 300}],
        f"power cut {_cut}: the same number after it": [ask("session_open", confirm=NEW, cut=_cut, **AS_FIXED), ask("session_open", 100, confirm=NEW, **AS_FIXED)],
    }
# After any restart the behavior lamps come back when they are asked for, and the eye lamp never by that (the PI, 2026-12-25)


def come(starts: int, at: int, number: int = 7007, session: int = OURS) -> dict:
    return ask("behavior_return", at, session=session, number=of(number, START + starts))


CUT = restart(100, cause=eyebox.POWER_ON)
STORIES |= {
    "behavior lamps back: fixed, and a person confirms": [OPENED, CUT, come(1, 200), come(1, 300), ask("lamp_alive", 300, confirm=of(7007, START + 1)),
                                                          says(2, NEW + AFTER, 400), DARK | {"at": 500}, come(1, 600, 7008)],
    "behavior lamps back: free, and a person confirms": [OPENED_FREE, CUT, come(1, 200), says(1, NEW + AFTER, 300)],
    "behavior lamps back: said to be free before the cut": [*INTO["FREED"], CUT, come(1, 200), says(2, NEW + AFTER, 300)],
    "behavior lamps back: the eye lamp by no old number": [OPENED, CUT, come(1, 200), AGAIN | {"at": 300}, come(1, 400, 7008)],
    "behavior lamps back: their number is no confirmation": [OPENED, CUT, come(1, 200), says(2, of(7007, START + 1), 300), says(2, of(7007, START + 1), 400)],
    "behavior lamps back: their number is no confirmation, with head 0": [OPENED, CUT, come(1, 200), says(0, of(7007, START + 1), 300)],
    "behavior lamps back: their number does not resume": [OPENED, CUT, come(1, 200), ask("session_resume", 300, confirm=of(7007, START + 1), **AS_FIXED)],
    "behavior lamps back: their number does not resume, with head 0": [
        OPENED, CUT, come(1, 200), ask("session_resume", 300, confirm=of(7007, START + 1), **AS_FREE | {"head": 0})],
    "behavior lamps back: lamp in that state": [OPENED, CUT, come(1, 200), ask("lamp", 300, mv=1500), ask("lamp", 300, mv=0), wait(400)],
    "behavior lamps back: a brown-out": [OPENED, restart(100, cause=eyebox.BROWN_OUT), come(1, 200)],
    "behavior lamps back: twice": [OPENED, CUT, come(1, 200), restart(300, cause=eyebox.POWER_ON), come(1, 400), come(2, 500)],
    "behavior lamps back: twice, the right number at once": [OPENED, CUT, come(1, 200), restart(300, cause=eyebox.POWER_ON), come(2, 400)],
    "behavior lamps back: then the box's own program restarts": [OPENED, CUT, come(1, 200), restart(300), come(2, 400), AGAIN | {"at": 500}],
    "behavior lamps back: a cut while a confirmation waits": [OPENED, restart(100), restart(200, cause=eyebox.POWER_ON), come(2, 300)],
    "behavior lamps back: in place of a resume, which is over then": [OPENED, restart(100), come(1, 200), AGAIN | {"at": 300}],
    "behavior lamps back: 10 hours after the start": [OPENED, CUT, wait(60_100), come(1, 36_000_000)],
    "behavior lamps back: what waited is over after 60 s, they are not": [OPENED, restart(100), wait(60_100), AGAIN | {"at": 60_200}, come(1, 60_300)],
    "behavior lamps back: the tenth restart": [OPENED, *(restart(100 * n, cause=n % 7) for n in range(1, 11)), AGAIN | {"at": 1100}, come(10, 1200)],
    "behavior lamps back: after a resume that is refused": [OPENED, CUT, AGAIN | {"at": 200}, come(1, 300)],
    "behavior lamps back: after a resume with another level": [OPENED, restart(100), AGAIN | {"at": 200, "lamp_mv": 1499}, AGAIN | {"at": 300}, come(1, 400)],
    "behavior lamps back: after a resume that names another session": [OPENED, restart(100), AGAIN | {"at": 200, "session": OTHER}, AGAIN | {"at": 300}, come(1, 400)],
    "behavior lamps back: after a resume out of range": [OPENED, restart(100), AGAIN | {"at": 200, "lamp_mv": 5001}, AGAIN | {"at": 300}, come(1, 400)],
    "behavior lamps back: not after a resume that is refused while all is lit": [OPENED, AGAIN | {"at": 100, "lamp_mv": 1499}, come(0, 200)],
    "behavior lamps back: a number of an earlier start, then a right one": [OPENED, CUT, come(0, 200), come(1, 300)],
    "behavior lamps back: a number of an earlier start while they are lit": [OPENED, CUT, come(1, 200), come(0, 300, 7008), come(1, 400, 7009)],
    "behavior lamps back: a number for a start to come": [OPENED, CUT, come(2, 200), come(1, 300)],
    "behavior lamps back: a dark for silence keeps them": [OPENED, CUT, HUSH | {"at": 200}, come(1, 300)],
    "behavior lamps back: a dark for silence while a resume waits": [OPENED, restart(100), HUSH | {"at": 200}, AGAIN | {"at": 300}, come(1, 400)],
    "behavior lamps back: a dark for silence while all is lit": [OPENED, HUSH | {"at": 200}, AGAIN | {"at": 300}, come(0, 400)],
    "behavior lamps back: a dark with 2 is one with 0": [OPENED, HUSH | {"at": 200, "silence": 2}, come(0, 300)],
    "behavior lamps back: a dark for silence does not undo a 0": [OPENED, DARK, HUSH | {"at": 200}, come(0, 300)],
    "behavior lamps back: a dark for silence does not undo a close": [OPENED, HUSH, ask("session_close", 100, session=OURS), HUSH | {"at": 200}, come(0, 300)],
    "behavior lamps back: after our own silence": [OPENED, wait(60_000), AGAIN | {"at": 60_100}, come(0, 60_200), says(2, NEW, 60_300)],
    "behavior lamps back: after our own silence of 10 hours, a free head": [OPENED_FREE, wait(60_000), come(0, 36_000_000)],
    "behavior lamps back: after our own silence, twice": [OPENED, wait(60_000), come(0, 60_100), wait(120_100), come(0, 120_200, 7007), come(0, 120_300, 7008)],
    "behavior lamps back: after our own silence, a new number each time": [OPENED, wait(60_000), come(0, 60_100), wait(120_100), come(0, 120_200, 7008)],
    "behavior lamps back: our own silence, then the box restarts": [OPENED, wait(60_000), restart(60_100), AGAIN | {"at": 60_200}, come(1, 60_300)],
    "behavior lamps back: our own silence, and never lit": [ask("session_open", confirm=LAST, **AS_FIXED | NO_LAMPS), wait(60_000), come(0, 60_100)],
    "behavior lamps back: our own silence, and an old copy of an earlier session": [OPENED, wait(60_000), come(0, 60_100, session=OTHER), come(0, 60_200, 7008)],
    "behavior lamps back: our own silence, then the count is lost": [OPENED, wait(60_000), restart(60_100, count="lost"), come(-START, 60_200)],
    "behavior lamps back: dark after 60 s of silence": [OPENED, CUT, come(1, 200), ask("lamp_alive", 1000, confirm=of(7007, START + 1)), wait(60_999), wait(61_000),
                                                        restart(61_100, cause=eyebox.POWER_ON), come(2, 61_200)],
    "a number the box never saw: refused while free is in force, and after a silence": [
        OPENED, DARK | {"at": 100}, says(1, NEW, 200), says(2, NEWER, 300), wait(60_300), says(2, NEWER, 60_400)],
    "a number the box never saw: free, then a silence": [OPENED, DARK | {"at": 100}, says(1, NEW, 200), wait(60_200), says(2, NEWER, 60_300)],
    "behavior lamps back: silence before the cut": [OPENED, wait(60_000), restart(60_100, cause=eyebox.POWER_ON), come(1, 60_200)],
    "behavior lamps back: another session's number": [OPENED, CUT, come(1, 200, session=OTHER), come(1, 300, 7008)],
    "behavior lamps back: session 0": [OPENED, CUT, come(1, 200, session=0), come(1, 300, 7008)],
    "behavior lamps back: a session that was closed": [OPENED, ask("session_close", session=OURS), CUT, come(1, 200)],
    "behavior lamps back: no session ever": [CUT, come(1, 200), come(1, 300, 7008, 0)],
    "behavior lamps back: opened without them": [ask("session_open", confirm=LAST, **AS_FIXED | NO_LAMPS), CUT, come(1, 200)],
    "behavior lamps back: steady as it was opened": [ask("session_open", confirm=LAST, **AS_FREE | STEADY), CUT, come(1, 200)],
    "behavior lamps back: number 0": [OPENED, CUT, come(1, 200) | {"number": 0}],
    "behavior lamps back: a number of an earlier start": [OPENED, CUT, come(0, 200)],
    "behavior lamps back: a flash that is dead for one start only": [OPENED, flash("dead", 50), CUT, come(1, 200), flash("good", 300),
                                                                     restart(400, cause=eyebox.POWER_ON), come(1, 500)],
    "behavior lamps back: a flash that is dead, and a restart before anything is asked": [
        OPENED, flash("dead", 50), CUT, flash("good", 300), restart(400), come(1, 500)],
    "behavior lamps back: a number that has ended": [*INTO["SETUP"], restart(50), ask("head_fixed", 60, confirm=NEW + AFTER),
                                                     ask("session_open", 70, confirm=NEWER + AFTER, **AS_FIXED), restart(80, cause=eyebox.POWER_ON),
                                                     ask("head_fixed", 90, confirm=of(7007, START + 2)), come(2, 200)],
}  # fmt: skip
for _cause in (*range(8), 255):
    STORIES[f"behavior lamps back: cause {_cause}"] = [OPENED, DARK, says(1, NEW), restart(100, cause=_cause), come(1, 200)]
for _end in (DARK, ask("lamp", mv=0), ask("behavior_lamps", **NO_LAMPS), ask("session_close", session=OURS)):
    STORIES[f"behavior lamps back: not after {_end['kind']} in FIXED"] = [OPENED, _end, CUT, come(1, 200)]
    STORIES[f"behavior lamps back: {_end['kind']} just after the cut"] = [OPENED, CUT, _end | {"at": 200}, come(1, 300)]
    STORIES[f"behavior lamps back: {_end['kind']}, and another cut"] = [OPENED, CUT, come(1, 200), _end | {"at": 300}, restart(400, cause=eyebox.POWER_ON), come(2, 500)]
for _note in ("missing", "damaged", "half written", "another version", "another length"):
    STORIES[f"behavior lamps back: a note that is {_note}"] = [OPENED, restart(100, _note, eyebox.POWER_ON), come(1, 200)]
for _how in ("full", "no notes", "dead"):
    STORIES[f"behavior lamps back: a flash that is {_how}"] = [OPENED, CUT, flash(_how, 150), come(1, 200), flash("good", 300), come(1, 400, 7008)]
for _off in (DARK, ask("session_close", session=OURS), ask("lamp", mv=0), ask("behavior_lamps", **NO_LAMPS)):
    STORIES[f"behavior lamps back: {_off['kind']} before our own silence"] = [OPENED, _off | {"at": 100}, wait(60_100), come(0, 60_200)]
    STORIES[f"behavior lamps back: {_off['kind']} after our own silence"] = [OPENED, wait(60_000), _off | {"at": 60_100}, come(0, 60_200)]
for _off in (ask("lamp", mv=0), ask("behavior_lamps", **NO_LAMPS), DARK):
    STORIES[f"off twice on a flash that is dead: {_off['kind']}"] = [
        OPENED, flash("dead"), _off | {"at": 100}, _off | {"at": 200}, flash("good", 300), restart(400), come(1, 500)]
    STORIES[f"off twice, and the flash works again at the second: {_off['kind']}"] = [
        OPENED, flash("dead"), _off | {"at": 100}, flash("good", 200), _off | {"at": 300}, restart(400), come(1, 500)]
STORIES["behavior lamps back: the count is lost"] = [OPENED, restart(100, cause=eyebox.POWER_ON, count="lost"), come(-START, 200), come(1, 300)]
for _cut in ("before", "half", "after"):
    STORIES[f"behavior lamps back: power cut {_cut} their note"] = [OPENED, CUT, come(1, 200) | {"cut": _cut}, come(1, 300)]
    STORIES[f"behavior lamps back: power cut {_cut} their note, then the right number"] = [OPENED, CUT, come(1, 200) | {"cut": _cut}, come(1, 250), come(2, 300)]
    STORIES[f"behavior lamps back: power cut {_cut} their note, twice"] = [
        OPENED, CUT, come(1, 200) | {"cut": _cut}, come(2, 300, 7008) | ({"cut": _cut} if _cut != "half" else {}), come(2, 400, 7008), come(3, 500, 7009)]
STORIES |= {
    f"an answer 8 to {_end['kind']}, then a restart that would be bridged": [OPENED, flash("dead"), _end, flash("good", 50), restart(100), AGAIN | {"at": 200}]
    for _end in (DARK, ask("lamp", mv=0), ask("behavior_lamps", **NO_LAMPS), ask("session_close", session=OURS))}  # fmt: skip
STORIES["an answer 8 to dark, then 0, then a restart"] = [OPENED, flash("dead"), DARK, flash("good", 50), DARK | {"at": 60}, says(2, NEW, 70), restart(100),
                                                          ask("session_resume", 200, confirm=NEW, **AS_FIXED)]  # fmt: skip
#: What Call 4 and part 7 refuse with 2, and the most that they take.
OUT_OF_RANGE: list[dict] = [
    {"session": 0}, {"head": 0}, {"head": 3}, {"lamp_mv": 5001}, {"head": 1, "lamp_mv": 1}, {"lamps": 3}, {"flash_delay_us": 501},
    {"flash_us": 1051}, {"flash_us": 0}, {"lamps": 2, "flash_us": 1051}, {"lamps": 0, "flash_delay_us": 501},
]  # fmt: skip
for _wrong in OUT_OF_RANGE:
    _words = " ".join(f"{field} {value}" for field, value in _wrong.items())
    STORIES[f"out of range: session_open, {_words}"] = [*INTO["SETUP"], ask("session_open", 100, confirm=NEW, **AS_FIXED | _wrong)]
    STORIES[f"out of range: session_resume, {_words}"] = [OPENED, restart(100), AGAIN | {"at": 200} | _wrong, AGAIN | {"at": 300}]
    if not _wrong.keys() & {"session", "head", "lamp_mv"}:
        STORIES[f"out of range: behavior_lamps, {_words}"] = [*INTO["EMPTY"], ask("behavior_lamps", 100, **FLASH | _wrong)]
for _other in ({"session": OTHER}, {"lamp_mv": 1499}, {"lamps": 2}, {"lamps": 0}, {"flash_delay_us": 71}, {"flash_us": 1049}, {"head": 1, "lamp_mv": 0}):
    _words = " ".join(f"{field} {value}" for field, value in _other.items())
    STORIES[f"a resume with another number: {_words}"] = [OPENED, restart(100), AGAIN | {"at": 200} | _other, AGAIN | {"at": 300}]
_MOST = {"lamps": 1, "flash_delay_us": 500, "flash_us": 1050}
STORIES["the most that is taken"] = [
    ask("no_animal", confirm=LAST), ask("lamp", mv=5000), ask("behavior_lamps", **_MOST), ask("head_fixed", 100, confirm=NEW), ask("lamp", 100, mv=5000),
    ask("session_open", 200, confirm=NEWER, **AS_FIXED | _MOST | {"lamp_mv": 5000})]  # fmt: skip


def renewing(state: str) -> list[tuple[str, dict]]:
    """Requests that come while a confirmation is in force there, and leave it in force: all but `lamp_alive` with it."""
    left = []
    for event, asks in EVENTS.items():
        box = HeadState(Release(3), Memory())
        for step in INTO[state]:
            play(box, step)
        kind, fields = asks(state)
        box.ask(0, kind, **fields)
        if event != "lamp_alive, the last" and box.confirm == last(state):
            left.append((kind, fields))
    return left


def edges() -> dict[str, list[dict]]:
    """What must not lengthen a time, asked in the middle of it, and then the time's last ms."""
    told = {}
    for state in ("SETUP", "EMPTY", "FIXED", "FREED", "FREE", "BACK"):
        between = [ask(kind, 30_000 + 100 * at, **fields) for at, (kind, fields) in enumerate(renewing(state))]
        told[f"only lamp_alive moves the 60 s: {state}"] = [*INTO[state], *between, wait(59_999), wait(60_000)]
        alive = [ask("lamp_alive", at, confirm=LAST) for at in range(50_000, 1_800_000, 50_000)]
        if state in ("SETUP", "EMPTY"):
            late = [step | {"at": 1_720_000 + step["at"] // 100} for step in between]
            told[f"nothing lengthens the 30 minutes: {state}"] = [*INTO[state], *alive[:34], *late, alive[34], wait(1_799_999), wait(1_800_000)]
    told["a resume again does not move the 60 s"] = [OPENED, restart(1000), AGAIN | {"at": 11_000}, AGAIN | {"at": 41_000}, wait(70_999), wait(71_000)]
    told["a level in a setup, and what is left of its time"] = [ask("head_fixed", confirm=LAST), ask("lamp", 20_000, mv=900), ask("lamp", 40_000, mv=901), wait(59_999), wait(60_000)]
    return told


_FOR_1000 = {"lamps": 1, "flash_delay_us": 70, "flash_us": 1000}
#: What was released, and the flash or the mode of a session that is opened then, restarted, resumed, and said to be free.
RELEASES = [(None, FLASH), (None, STEADY), (None, NO_LAMPS), ([1, 1050], FLASH), ([1, 1050], STEADY), ([2, 1050], FLASH), ([2, 1050], STEADY), ([1, 1000], FLASH),
            ([1, 1000], _FOR_1000), ([1, 999], _FOR_1000), ([3, 1000], STEADY), ([3, 1050], NO_LAMPS)]  # fmt: skip


def by_release() -> list[tuple[str, list | None, list[dict]]]:
    told = []
    for released, how in RELEASES:
        fixed, free = AS_FIXED | how, AS_FREE | how
        name = f"released {released or 'nothing'}, opened with {how['lamps']} of {how['flash_us']} us"
        told.append((name, released, [
            ask("session_open", confirm=LAST, **fixed), restart(100), ask("session_resume", 200, confirm=LAST, **fixed), ask("behavior_lamps", 250, **NO_LAMPS),
            DARK | {"at": 300}, says(1, NEW + AFTER, 300), DARK | {"at": 400}, says(1, NEWER + AFTER, 400), ask("session_close", 500, session=OURS),
            ask("session_open", 600, confirm=of(5005, START + 1), **free), ask("session_close", 700, session=OURS),
            ask("no_animal", 800, confirm=of(6006, START + 1)), ask("behavior_lamps", 800, **FLASH)]))  # fmt: skip
        told.append((f"behavior lamps back: {name}", released, [
            ask("session_open", confirm=LAST, **fixed), CUT, come(1, 200), ask("behavior_lamps", 300, **NO_LAMPS), come(1, 400, 7008)]))  # fmt: skip
    return told


SHOWN = ("status", "then", "out", "notes")


def outputs(box: HeadState) -> list[int]:
    """In `OUT`'s order; no flash is 0 and 0."""
    out = box.outputs()
    delay, length = out["flash"] or (0, 0)
    return [out["level_mv"], int(out["eye_lamp_supply"]), delay, length, int(out["steady"]), int(out["behavior_supply"])]


def play(box: HeadState, step: dict) -> dict:
    """One step on a box: the step with what was answered, what the report says and the outputs are then, and what they were at each note."""
    at, do, memory = step["at"], step["do"], box.memory
    done = {key: value for key, value in step.items() if key not in SHOWN}
    notes: list[dict] = []

    def watch(note: eyebox.Note | None) -> None:
        said = {"zeros": True} if note is None else {
            "session": note.session.session if note.session else 0, "right": list(note.right or (0, 0)), "behavior": int(note.behavior), "ended": list(note.ended), "start": note.start}  # fmt: skip
        notes.append({"out": outputs(box)} | said)

    memory.watch = watch
    if do == "ask":
        memory.cut = step.get("cut")
        try:
            done["status"] = box.ask(at, step["kind"], **{k: v for k, v in step.items() if k not in ("at", "do", "kind", "cut", *SHOWN)})
        except eyebox.PowerCut:
            box.restart(eyebox.POWER_ON)
    elif do == "wait":
        box.tick(at)
    elif do == "restart":
        box.tick(at)
        memory.spoil(step["note"])
        if step.get("count") == "lost":
            memory.starts = None
        memory.cut = step.get("cut")
        try:
            box.restart(step["cause"])
        except eyebox.PowerCut:
            box.restart(eyebox.POWER_ON)
    elif do == "flash":
        box.tick(at)
        memory.flash = step["is"]
    else:
        raise ValueError(do)
    said = box.report()
    return done | {"then": [said[name] for name in THEN], "out": outputs(box)} | ({"notes": notes} if notes else {})


def box_of(trace: dict) -> HeadState:
    """The box that a trace begins with."""
    return HeadState(Release(*trace["released"]) if trace["released"] else None, Memory(trace["starts"]))


def traces() -> list[dict]:
    told = [(name, [3, 1050], steps) for name, steps in (STORIES | edges()).items()] + by_release()
    for event in (*EVENTS, SILENT, OVER, RESTARTS, POWER_LOST, IN_DOUBT):
        told += [(f"table: {event}: {state}", [3, 1050], [*into, *by_event(event, state)]) for state, into in INTO.items()]
    starts = dict.fromkeys((name for name, _, _ in told), START - 1)
    last = eyebox.COUNT_MAX
    told.append(("the last start that can be counted", [3, 1050], [
        ask("head_fixed", confirm=of(1, last)), DARK, ask("session_open", confirm=of(2, last), **AS_FIXED), restart(100),
        ask("session_resume", 200, confirm=of(2, last), **AS_FIXED), says(2, of(3, 0), 300)]))  # fmt: skip
    starts[told[-1][0]] = last - 1
    far = START + 65_536  # its lower 16 bits are START's
    told.append(("a number whose start is 65536 lower", [3, 1050], [
        ask("head_fixed", confirm=of(1)), ask("no_animal", confirm=of(2)), ask("session_open", confirm=of(3), **AS_FIXED), ask("session_open", confirm=of(4, far), **AS_FIXED),
        DARK, says(2, of(5)), says(1, of(6)), says(2, of(7, far))]))  # fmt: skip
    starts[told[-1][0]] = far - 1
    told.append(("a behavior_return whose start is 65536 lower", [3, 1050], [
        ask("session_open", confirm=of(3, far), **AS_FIXED), wait(60_000), ask("behavior_return", 60_100, session=OURS, number=of(4)),
        ask("behavior_return", 60_200, session=OURS, number=of(5, far))]))  # fmt: skip
    starts[told[-1][0]] = far - 1
    made = []
    for name, released, steps in told:
        trace = {"name": name, "released": released, "starts": starts[name], "steps": []}
        box = box_of(trace)
        for step in steps:
            trace["steps"].append(play(box, step))
            assert step["do"] != "ask" or ("cut" in step) == ("status" not in trace["steps"][-1]), f"{name}: no note was being written"
        made.append(trace)
    assert len(starts) == len(made), "two traces of one name"
    return made


def restarts() -> list[dict]:
    """The tracker's count of the box's restarts: at each report the time, the `boot_count`, and whether a resume may follow."""
    minute = 60_000
    made = {
        "two are bridged, the third is not": [(0, 17), (minute, 18), (2 * minute, 19), (3 * minute, 20)],
        "the third at 10 minutes to the ms is not": [(1000, 18), (2000, 19), (601_000, 20)],
        "the third 1 ms later is, and the next is not": [(1000, 18), (2000, 19), (601_001, 20), (601_002, 21)],
        "one every 6 minutes goes on": [(6 * minute * n, 17 + n) for n in range(1, 8)],
        "one that nobody saw counts as of now": [(0, 17), (minute, 19), (2 * minute, 20)],
        "three that nobody saw": [(minute, 20)],
        "asked again it counts once": [(1000, 18), (1100, 18), (1200, 18), (2000, 19), (2100, 19)],
        "a count that is 0 or goes back": [(1000, 0), (2000, 16), (3000, 17), (4000, 18)],
        "a clock that goes back": [(5000, 18), (4000, 19)],
    }
    told = []
    for name, seen in made.items():
        count = eyebox.Restarts(LAST)
        told.append({"name": name, "confirm": LAST, "reports": [[now, boot, count.bridged(now, boot)] for now, boot in seen]})
    return told


def files() -> dict[str, bytes]:
    """One case a line, so that a change shows which."""
    made = {"cases.json": cases(), "bad.json": bad(), "records.json": records(), "stream.json": streams(), "traces.json": traces(), "restarts.json": restarts()}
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
