#!/usr/bin/env python3
"""Write the eye box's golden files, `tests/golden/box-v1/`, or check them.

    python tools/make_golden_box.py           write cases, bad, records, stream and traces.json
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
    "train": (1, 2), "eye": (2, 3), "records": (2, 3), "head_fixed": (1, 6, 8), "dark": (8,), "lamp": (1, 2, 6, 8),
    "session_open": (1, 2, 6, 8), "session_resume": (2, 6, 7), "session_confirm": (2, 6, 7, 8), "session_close": (7, 8), "lamp_alive": (6,),
    "no_animal": (1, 6, 8), "behavior_lamps": (1, 2, 6, 8), "relay": (1, 2), "move": (1, 2, 3),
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
    for kind in ("train", "eye", "records", "session_open", "session_resume", "session_confirm", "behavior_lamps", "move"):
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
        ("a-report-of-71-bytes", eyebox.frame(report | answer, 7, b"\0" * 71), "length"),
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
    lamp, dark = eyebox.encode_request(7, "lamp", mv=143), eyebox.encode_request(8, "dark")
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
FIRST, LAST, NEW, NEWER = 1000, 1001, 2002, 3003
OURS, OTHER = 77, 88
AS_FIXED = {"session": OURS, "head": 2, "lamp_mv": 1500} | FLASH
AS_FREE = {"session": OURS, "head": 1, "lamp_mv": 0} | FLASH
THEN = ("head", "session", "lamp_mv", "lamps", "dark_why", "lamps_why", "setup_left_s", "faults")


def ask(kind: str, at: int = 0, **fields) -> dict:
    return {"at": at, "do": "ask", "kind": kind, **fields}


def restart(at: int = 0, note: str = "as it was") -> dict:
    return {"at": at, "do": "restart", "note": note}


def wait(at: int) -> dict:
    return {"at": at, "do": "wait"}


def flash(how: str, at: int = 0) -> dict:
    return {"at": at, "do": "flash", "is": how}


def says(head: int, confirm: int, at: int = 0) -> dict:
    return ask("session_confirm", at, session=OURS, head=head, confirm=confirm)


OPENED = ask("session_open", confirm=LAST, **AS_FIXED)
OPENED_FREE = ask("session_open", confirm=LAST, **AS_FREE)
DARK, AGAIN = ask("dark"), ask("session_resume", confirm=LAST, **AS_FIXED)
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


def of_free(state: str) -> bool:
    """Whether `LAST` was a "free" there."""
    return "FREE" in state


def the_same_open(state: str) -> dict:
    return {"confirm": FIRST if "FREED" in state else LAST} | (AS_FREE if of_free(state) and "FREED" not in state else AS_FIXED)


def the_same_resume(state: str) -> dict:
    return {"confirm": LAST} | (AS_FREE if of_free(state) else AS_FIXED)


def confirming(confirm: int, head: int, session: int = OURS) -> dict:
    return {"session": session, "head": head, "confirm": confirm}


#: The contract's events, by the words of its table.
EVENTS = {
    "head_fixed, new": lambda s: ("head_fixed", {"confirm": NEW}),
    "head_fixed, the last": lambda s: ("head_fixed", {"confirm": LAST}),
    "head_fixed, 0": lambda s: ("head_fixed", {"confirm": 0}),
    "no_animal, new": lambda s: ("no_animal", {"confirm": NEW}),
    "no_animal, the last": lambda s: ("no_animal", {"confirm": LAST}),
    "no_animal, 0": lambda s: ("no_animal", {"confirm": 0}),
    "lamp, another level above 0": lambda s: ("lamp", {"mv": 5000}),
    "lamp, 0": lambda s: ("lamp", {"mv": 0}),
    "lamp, above 5000": lambda s: ("lamp", {"mv": 5001}),
    "behavior_lamps, another mode or flash": lambda s: ("behavior_lamps", STEADY),
    "behavior_lamps, dark": lambda s: ("behavior_lamps", NO_LAMPS),
    "behavior_lamps, out of range": lambda s: ("behavior_lamps", FLASH | {"flash_us": 1051}),
    "session_open, fixed, new": lambda s: ("session_open", {"confirm": NEW} | AS_FIXED | {"session": OTHER}),
    "session_open, free, new": lambda s: ("session_open", {"confirm": NEW} | AS_FREE | {"session": OTHER}),
    "session_open, another session with the last": lambda s: ("session_open", {"confirm": LAST} | AS_FIXED | {"session": OTHER}),
    "session_open, confirmation 0": lambda s: ("session_open", {"confirm": 0} | AS_FIXED | {"session": OTHER}),
    "session_open, out of range": lambda s: ("session_open", {"confirm": NEW} | AS_FIXED | {"session": OTHER, "lamp_mv": 5001}),
    "session_open, the one that opened its session, again": lambda s: ("session_open", the_same_open(s)),
    "session_resume, its session, the last": lambda s: ("session_resume", the_same_resume(s)),
    "session_resume, its session, the last, another level, mode, flash or head": lambda s: (
        "session_resume", the_same_resume(s) | {"flash_us": 1049}),
    "session_resume, its session as free, new": lambda s: ("session_resume", {"confirm": NEW} | AS_FREE),
    "session_resume, its session as fixed, new": lambda s: ("session_resume", {"confirm": NEW} | AS_FIXED),
    "session_resume, its session, confirmation 0": lambda s: ("session_resume", the_same_resume(s) | {"confirm": 0}),
    "session_resume, another session, new": lambda s: ("session_resume", {"confirm": NEW} | AS_FIXED | {"session": OTHER}),
    "session_resume, out of range": lambda s: ("session_resume", {"confirm": NEW} | AS_FREE | {"lamp_mv": 1}),
    "session_confirm, its session, fixed, new": lambda s: ("session_confirm", confirming(NEW, 2)),
    "session_confirm, its session, free, new": lambda s: ("session_confirm", confirming(NEW, 1)),
    "session_confirm, its session, the last": lambda s: ("session_confirm", confirming(LAST, 1 if of_free(s) else 2)),
    "session_confirm, its session, the last with the other head": lambda s: ("session_confirm", confirming(LAST, 2 if of_free(s) else 1)),
    "session_confirm, its session, confirmation 0": lambda s: ("session_confirm", confirming(0, 1)),
    "session_confirm, another session, new": lambda s: ("session_confirm", confirming(NEW, 1, OTHER)),
    "session_confirm, head not 1 or 2": lambda s: ("session_confirm", confirming(NEW, 3)),
    "session_close, its session": lambda s: ("session_close", {"session": OURS}),
    "session_close, 0": lambda s: ("session_close", {"session": 0}),
    "session_close, another session": lambda s: ("session_close", {"session": OTHER}),
    "dark": lambda s: ("dark", {}),
    "lamp_alive, the last": lambda s: ("lamp_alive", {"confirm": LAST}),
    "lamp_alive, another or 0": lambda s: ("lamp_alive", {"confirm": NEW}),
    "load_begin": lambda s: ("load_begin", {}),
}  # fmt: skip
#: Those that no request makes.
SILENT = "60 s without lamp_alive; for what waits, 60 s since the start"
OVER = "30 minutes since the confirmation"
RESTARTS = "the box restarts"
IN_DOUBT = "the box restarts, its note in doubt or missing"


def by_event(event: str, state: str) -> list[dict]:
    if event == SILENT:
        return [wait(59_999), wait(60_000)]
    if event == OVER:
        return [*(ask("lamp_alive", at, confirm=LAST) for at in range(50_000, 1_800_000, 50_000)), wait(1_799_999), wait(1_800_000)]
    if event == RESTARTS:
        return [restart(500)]
    if event == IN_DOUBT:
        return [restart(500, "damaged")]
    kind, fields = EVENTS[event](state)
    return [ask(kind, 500, **fields)]


def confirmed_by(state: str) -> dict:
    """What gives that state a new confirmation."""
    return {
        "SETUP": ask("head_fixed", 500, confirm=NEW), "EMPTY": ask("no_animal", 500, confirm=NEW),
        "FIXED": ask("session_open", 500, confirm=NEW, **AS_FIXED), "FREE": ask("session_open", 500, confirm=NEW, **AS_FREE),
        "FREED": says(1, NEW, 500),
    }[state]  # fmt: skip


#: Told as they would happen. Each one's `released` is both modes unless it is said.
STORIES: dict[str, list[dict]] = {
    "a box that never had a note": [wait(0), AGAIN, OPENED, ask("session_open", confirm=NEW, **AS_FIXED)],
    "back on by itself": [OPENED, ask("lamp_alive", 1000, confirm=LAST), restart(1500), ask("lamp_alive", 2000, confirm=LAST), AGAIN | {"at": 2100},
                          AGAIN | {"at": 2150}, ask("lamp_alive", 3000, confirm=LAST), wait(62_999), wait(63_000)],
    "said free, box restarts, a tracker that forgot wrongly": [OPENED, DARK, says(1, NEW), restart(100), AGAIN | {"at": 200}, says(2, LAST, 300),
                                                               says(2, NEW, 400), ask("session_resume", 500, confirm=NEW, **AS_FREE)],
    "dark, box restarts, the old copy": [OPENED, DARK, restart(100), AGAIN | {"at": 200}, says(2, NEW, 300)],
    "closed, box restarts, the old copy": [OPENED, ask("session_close", session=OURS), restart(100), AGAIN | {"at": 200}, says(2, LAST, 300),
                                           ask("head_fixed", 400, confirm=LAST), ask("session_open", 500, confirm=LAST, **AS_FIXED)],
    "silence, box restarts, the old copy": [OPENED, wait(60_000), restart(60_100), AGAIN | {"at": 60_200}],
    "lamp 0, box restarts, the old copy": [OPENED, ask("lamp", mv=0), restart(100), AGAIN | {"at": 200}, says(2, NEW, 300)],
    "lamp 0 just after a restart": [OPENED, restart(100), ask("lamp", 200, mv=0), AGAIN | {"at": 300}],
    "behavior_lamps 0, box restarts, the old copy": [OPENED, ask("behavior_lamps", **NO_LAMPS), restart(100), AGAIN | {"at": 200}],
    "dark just after a restart": [OPENED, restart(100), DARK | {"at": 200}, AGAIN | {"at": 300}],
    "a refused resume, box restarts, the right one": [OPENED, restart(100), AGAIN | {"at": 200, "lamp_mv": 1499}, restart(300), AGAIN | {"at": 400}],
    "a setup's confirmation after a restart": [*INTO["SETUP"], restart(100), ask("head_fixed", 200, confirm=LAST), ask("no_animal", 200, confirm=LAST),
                                               ask("head_fixed", 300, confirm=NEW)],
    "fixed, free, fixed again, box restarts": [OPENED, DARK, says(1, NEW), DARK, says(2, NEWER), restart(100),
                                               ask("session_resume", 200, confirm=NEWER, **AS_FIXED)],
    "opened free, box restarts, fixed is refused": [OPENED_FREE, restart(100), ask("session_resume", 200, confirm=LAST, **AS_FREE), DARK | {"at": 300},
                                                    says(2, NEW, 400)],
    "a resume as free never lights the eye lamp": [OPENED, restart(100), ask("session_resume", 200, confirm=LAST, **AS_FREE), AGAIN | {"at": 300}],
    "a resume never brings a new number": [OPENED, DARK, restart(100), ask("session_resume", 200, confirm=NEW, **AS_FIXED), says(2, NEW, 300),
                                           says(2, NEWER, 400)],
    "59.999 s after the start": [OPENED, restart(5000), AGAIN | {"at": 64_999}],
    "60 s after the start": [OPENED, restart(5000), wait(64_999), AGAIN | {"at": 65_000}, restart(65_100), AGAIN | {"at": 65_200}],
    "a resume gives a fresh 60 s": [OPENED, restart(5000), AGAIN | {"at": 30_000}, AGAIN | {"at": 50_000}, wait(89_999), wait(90_000)],
    "the same open again after a restart": [OPENED, restart(100), OPENED | {"at": 200}, AGAIN | {"at": 300}],
    "two restarts": [OPENED, restart(5000), restart(50_000), AGAIN | {"at": 109_999}],
    "a restart in a session keeps what it forbids": [OPENED, restart(100), ask("load_begin", 200), ask("head_fixed", 200, confirm=NEW),
                                                     ask("no_animal", 200, confirm=NEWER), AGAIN | {"at": 300}],
    "a session from before is closed with 0": [OPENED, restart(100), wait(100_000), ask("session_close", 100_100, session=0),
                                               ask("head_fixed", 100_200, confirm=NEW)],
    "a close of another session just after a restart": [OPENED, restart(100), ask("session_close", 200, session=OTHER), AGAIN | {"at": 300}],
    "a number refused with 1 has ended after a restart too": [OPENED, ask("head_fixed", confirm=NEW), restart(100),
                                                             ask("session_close", 200, session=OURS), ask("head_fixed", 300, confirm=NEW)],
    "lit past 2^32 ms": [OPENED | {"at": 2**32 - 30_000}, wait(2**32 + 29_999), wait(2**32 + 30_000)],
    "without eyes, a box restart": [ask("session_open", confirm=LAST, **AS_FREE), DARK, says(1, NEW), restart(100),
                                    ask("session_resume", 200, confirm=NEW, **AS_FREE)],
}  # fmt: skip
for _note in ("missing", "damaged", "half written", "another version"):
    STORIES[f"a note that is {_note}"] = [OPENED, restart(100, _note), AGAIN | {"at": 200}, says(2, NEW, 300), ask("session_open", 400, confirm=NEWER, **AS_FIXED),
                                          restart(500), ask("session_resume", 600, confirm=NEWER, **AS_FIXED)]  # fmt: skip
for _how in ("full", "dead"):
    for _state, _from in (("SETUP", "NONE"), ("EMPTY", "NONE"), ("FIXED", "SETUP"), ("FREE", "NONE"), ("FREED", "LOST"), ("FREED", "KEPT-FIXED")):
        STORIES[f"a flash that is {_how}: {_from} to {_state}"] = [*INTO[_from], flash(_how), confirmed_by(_state), flash("good", 600), DARK | {"at": 700}]
    for _end in (DARK, ask("session_close", session=OURS), ask("lamp", mv=0), ask("behavior_lamps", **NO_LAMPS)):
        STORIES[f"a flash that is {_how}: {_end['kind']} in FIXED"] = [
            OPENED, flash(_how), _end | {"at": 500}, _end | {"at": 600}, flash("good", 700), _end | {"at": 800}, restart(900), AGAIN | {"at": 1000}]  # fmt: skip
    STORIES[f"a flash that is {_how}: 60 s of silence"] = [OPENED, flash(_how), wait(60_000), DARK | {"at": 60_100}]
for _cut in ("before", "half", "after"):
    for _state, _from in (("FIXED", "NONE"), ("FIXED", "SETUP"), ("FREED", "LOST"), ("FREED", "KEPT-FIXED")):
        _asked = confirmed_by(_state)
        STORIES[f"power cut {_cut}: {_from} to {_state}"] = [*INTO[_from], _asked | {"cut": _cut},
                                                             ask("session_resume", 600, confirm=NEW, **(AS_FREE if _state == "FREED" else AS_FIXED)),
                                                             AGAIN | {"at": 700}]  # fmt: skip
    for _end in (DARK, ask("session_close", session=OURS), ask("lamp", mv=0)):
        for _from in ("FIXED", "KEPT-FIXED"):
            STORIES[f"power cut {_cut}: {_end['kind']} in {_from}"] = [*INTO[_from], _end | {"at": 500, "cut": _cut}, _end | {"at": 600}, AGAIN | {"at": 700}]
NOT_RELEASED = {
    "nothing released": [OPENED, ask("behavior_lamps", **NO_LAMPS), restart(100), AGAIN | {"at": 200}, says(1, NEW, 300), DARK | {"at": 300}, says(1, NEWER, 400)],
}


def play(box: HeadState, step: dict) -> dict:
    """One step on a box: the step with what was answered and what the report says then."""
    at, do, memory = step["at"], step["do"], box.memory
    done = {key: value for key, value in step.items() if key not in ("status", "then")}
    if do == "ask":
        memory.cut = step.get("cut")
        try:
            done["status"] = box.ask(at, step["kind"], **{k: v for k, v in step.items() if k not in ("at", "do", "kind", "cut", "status", "then")})
        except eyebox.PowerCut:
            box.restart()
    elif do == "wait":
        box.tick(at)
    elif do == "restart":
        box.tick(at)
        memory.spoil(step["note"])
        box.restart()
    elif do == "flash":
        box.tick(at)
        memory.flash = step["is"]
    else:
        raise ValueError(do)
    said = box.report()
    return done | {"then": [said[name] for name in THEN]}


def traces() -> list[dict]:
    told = [(name, [3, 1050], steps) for name, steps in STORIES.items()]
    told += [(name, None, steps) for name, steps in NOT_RELEASED.items()]
    for event in (*EVENTS, SILENT, OVER, RESTARTS, IN_DOUBT):
        told += [(f"table: {event}: {state}", [3, 1050], [*into, *by_event(event, state)]) for state, into in INTO.items()]
    made = []
    for name, released, steps in told:
        box, done = HeadState(Release(*released) if released else None, Memory()), []
        for step in steps:
            done.append(play(box, step))
            assert ("cut" in step) == ("status" not in done[-1]) or step["do"] != "ask", f"{name}: no note was being written"
        made.append({"name": name, "released": released, "steps": done})
    return made


def files() -> dict[str, bytes]:
    """One case a line, so that a change shows which."""
    made = {"cases.json": cases(), "bad.json": bad(), "records.json": records(), "stream.json": streams(), "traces.json": traces()}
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
