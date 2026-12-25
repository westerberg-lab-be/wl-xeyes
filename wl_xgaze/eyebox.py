"""The eye box's control link: its frames, one pulse's record, and the reference of the head's state and both lamps.

Written from `docs/contracts/eye-box.md` alone, never from the box's Rust or the tracker's C++: both are held against this file and the
golden files it makes. WELFARE item 2: `HeadState` says when a lamp may be lit. It drives none, and nothing here runs in a session."""

from __future__ import annotations

import struct
from collections.abc import Callable
from dataclasses import dataclass

VERSION = 1
BAUD = 1_000_000
MAX_BODY = 300
MAX_ENCODED = 302  #: a body of 300 without a zero, before the 0x00 that ends it
MAX_RECORDS = 64
DELAY_MORE = 2046
DELAY_NONE = 2047

_OPEN = (
    ("session", "Q"), ("head", "B"), ("confirm", "Q"), ("lamp_mv", "H"), ("lamps", "B"), ("flash_delay_us", "H"), ("flash_us", "H"),
)
#: Every request: its kind and its payload's fields.
REQUESTS: dict[str, tuple[int, tuple[tuple[str, str], ...]]] = {
    "report": (0x01, ()),
    "train": (0x02, (("rate_hz", "H"), ("body_every", "B"))),
    "eye": (0x03, (("eye", "B"), ("what", "B"), ("at", "I"))),
    "records": (0x04, (("run", "B"), ("first", "I"), ("n", "B"))),
    "head_fixed": (0x10, (("confirm", "Q"),)),
    "dark": (0x11, (("silence", "B"),)),
    "lamp": (0x12, (("mv", "H"),)),
    "session_open": (0x13, _OPEN),
    "session_resume": (0x14, _OPEN),
    "session_confirm": (0x15, (("session", "Q"), ("head", "B"), ("confirm", "Q"))),
    "session_close": (0x16, (("session", "Q"),)),
    "lamp_alive": (0x17, (("confirm", "Q"),)),
    "no_animal": (0x18, (("confirm", "Q"),)),
    "behavior_lamps": (0x19, (("lamps", "B"), ("flash_delay_us", "H"), ("flash_us", "H"))),
    "behavior_return": (0x1A, (("session", "Q"), ("number", "Q"))),
    "relay": (0x20, (("on", "B"),)),
    "move": (0x21, (("slide", "B"), ("steps", "i"))),
}
ANSWER = 0x80
BATCH = 0xC0
KINDS = {name: kind for name, (kind, _) in REQUESTS.items()} | {"batch": BATCH}
STATUS = {
    "ok": 0, "session_open": 1, "out_of_range": 2, "not_now": 3, "bad_image": 4, "unknown_kind": 5, "not_confirmed": 6, "another_session": 7,
    "not_kept": 8,
}
REPORT = (
    ("fw_major", "B"), ("fw_minor", "B"), ("fw_patch", "B"), ("boot_count", "I"), ("reset_cause", "B"), ("uptime_ms", "I"),
    ("train_hz", "H"), ("body_every", "B"), ("run", "B"), ("pulse", "I"),
    ("left_what", "B"), ("left_sent", "I"), ("left_exposures", "I"), ("left_wrong", "I"),
    ("right_what", "B"), ("right_sent", "I"), ("right_exposures", "I"), ("right_wrong", "I"),
    ("setup", "B"), ("plate", "B"), ("head", "B"), ("dark_why", "B"), ("lamps_why", "B"), ("released", "B"), ("setup_left_s", "H"),
    ("session", "Q"), ("lamp_mv", "H"), ("lamps", "B"), ("relay", "B"), ("barcode_age_ms", "H"), ("faults", "I"), ("bad_frames", "H"),
)  # fmt: skip
#: A batch before its records.
BATCH_HEAD = (
    ("boot_count", "I"), ("run", "B"), ("first", "I"), ("n", "B"),
    ("left_exposures", "I"), ("left_wrong", "I"), ("right_exposures", "I"), ("right_wrong", "I"),
)  # fmt: skip
#: One pulse's 32 bits: each field's lowest bit and how many it has. Bit 31 is written 0 and ignored.
RECORD = {
    "barcode": (0, 1), "face": (1, 1), "body": (2, 1),
    "left_sent": (3, 1), "left_exposures": (4, 2), "left_delay": (6, 11),
    "right_sent": (17, 1), "right_exposures": (18, 2), "right_delay": (20, 11),
}  # fmt: skip

_NAMES = {kind: name for name, kind in KINDS.items()}
_STATUS_NAMES = {number: name for name, number in STATUS.items()}


class FrameError(ValueError):
    """A frame that must be refused. `fault` is the contract's word for why."""

    def __init__(self, fault: str, why: str = ""):
        super().__init__(f"{fault}: {why}" if why else fault)
        self.fault = fault


# Frames ------------------------------------------------------------------------------------------------------------------------------


def crc16(data: bytes) -> int:
    """CRC-16/IBM-3740."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = (crc << 1) ^ 0x1021 if crc & 0x8000 else crc << 1
        crc &= 0xFFFF
    return crc


def cobs_encode(data: bytes) -> bytes:
    """Without the 0x00 that ends a frame. No empty group follows a full one that ends the data."""
    out, rest = bytearray(), bytes(data)
    while True:
        group = rest[:254].split(b"\0", 1)[0]
        out += bytes([len(group) + 1]) + group
        if len(group) == len(rest):
            return bytes(out)
        rest = rest[len(group) + (len(group) < 254) :]


def cobs_decode(data: bytes) -> bytes:
    if not data or 0 in data:
        raise FrameError("cobs", "nothing, or a zero inside")
    out, at = bytearray(), 0
    while at < len(data):
        end = at + data[at]
        if end > len(data):
            raise FrameError("cobs", "a group runs past the end")
        out += data[at + 1 : end]
        if data[at] < 0xFF and end < len(data):
            out.append(0)
        at = end
    return bytes(out)


def _packed(fields: tuple[tuple[str, str], ...], values: dict) -> bytes:
    names = [name for name, _ in fields]
    if set(values) != set(names):
        raise ValueError(f"the fields are {names}, not {sorted(values)}")
    try:
        return struct.pack("<" + "".join(code for _, code in fields), *(values[name] for name in names))
    except struct.error as why:
        raise ValueError(str(why)) from None


def _unpacked(fields: tuple[tuple[str, str], ...], payload: bytes) -> dict:
    layout = struct.Struct("<" + "".join(code for _, code in fields))
    if len(payload) != layout.size:
        raise FrameError("length", f"{len(payload)} bytes, not {layout.size}")
    return dict(zip((name for name, _ in fields), layout.unpack(payload), strict=True))


def frame(kind: int, seq: int, payload: bytes, version: int = VERSION) -> bytes:
    """Any kind and payload, for golden files and tests. What a program sends is made by the three functions below."""
    body = bytes([version, kind, seq]) + payload
    body += struct.pack("<H", crc16(body))
    if len(body) > MAX_BODY:
        raise ValueError(f"a body of {len(body)} bytes")
    return cobs_encode(body) + b"\0"


def encode_request(seq: int, kind: str, **fields: int) -> bytes:
    number, layout = REQUESTS[kind]
    return frame(number, seq, _packed(layout, fields))


def _batch(fields: dict) -> bytes:
    fields = dict(fields)
    records = fields.pop("records")
    if not 1 <= len(records) <= MAX_RECORDS or fields.get("n") != len(records):
        raise ValueError(f"{len(records)} records, and n is {fields.get('n')}")
    return _packed(BATCH_HEAD, fields) + struct.pack(f"<{len(records)}I", *records)


def encode_reply(seq: int, kind: str, status: str | None = None, **fields) -> bytes:
    """An answer: to `report` the report's fields, to `records` a batch's or a status, to all others a status."""
    if status is not None:
        if fields or kind == "report" or (kind, status) == ("records", "ok"):
            raise ValueError(f"no such answer to {kind}")
        payload = bytes([STATUS[status]])
    elif kind == "report":
        payload = _packed(REPORT, fields)
    elif kind == "records":
        payload = _batch(fields)
    else:
        raise ValueError(f"an answer to {kind} is a status")
    return frame(REQUESTS[kind][0] | ANSWER, seq, payload)


def encode_batch(seq: int, **fields) -> bytes:
    """One that the box sends unasked."""
    return frame(BATCH, seq, _batch(fields))


def _read_batch(payload: bytes) -> dict:
    head = struct.calcsize("<" + "".join(code for _, code in BATCH_HEAD))
    if len(payload) < head:
        raise FrameError("length", "no whole batch")
    found = _unpacked(BATCH_HEAD, payload[:head])
    if not 1 <= found["n"] <= MAX_RECORDS or len(payload) != head + 4 * found["n"]:
        raise FrameError("length", f"{found['n']} records in {len(payload)} bytes")
    return found | {"records": list(struct.unpack_from(f"<{found['n']}I", payload, head))}


def _read_status(payload: bytes) -> dict:
    if len(payload) != 1:
        raise FrameError("length", "an answer is one status byte")
    if payload[0] not in _STATUS_NAMES:
        raise FrameError("status", str(payload[0]))
    return {"status": _STATUS_NAMES[payload[0]]}


def decode(wire: bytes) -> dict:
    """One frame with the 0x00 that ends it: `direction`, `seq` and `message`, as in the golden files. Raises `FrameError`."""
    if wire[-1:] != b"\0":
        raise FrameError("cobs", "no 0x00 at the end")
    if len(wire) - 1 > MAX_ENCODED:
        raise FrameError("long", f"{len(wire) - 1} bytes")
    body = cobs_decode(wire[:-1])
    if len(body) > MAX_BODY:
        raise FrameError("long", f"a body of {len(body)} bytes")
    if len(body) < 5:
        raise FrameError("short", f"a body of {len(body)} bytes")
    if crc16(body[:-2]) != int.from_bytes(body[-2:], "little"):
        raise FrameError("crc")
    version, kind, seq, payload = body[0], body[1], body[2], body[3:-2]
    if version != VERSION:
        raise FrameError("version", str(version))
    number = kind & ~ANSWER
    if kind == BATCH:
        message = {"kind": "batch"} | _read_batch(payload)
    elif kind == BATCH & ~ANSWER:
        raise FrameError("kind", hex(kind))
    elif kind & ANSWER:
        name = _NAMES.get(number)
        message = {"kind": name} if name else {"kind": "unknown", "number": number}
        if name == "report":
            message |= _unpacked(REPORT, payload)
        elif name == "records" and len(payload) != 1:
            message |= _read_batch(payload)
        else:
            message |= _read_status(payload)
            if (name, message["status"]) == ("records", "ok"):
                raise FrameError("length", "records without any")
    elif kind in _NAMES:
        message = {"kind": _NAMES[kind]} | _unpacked(REQUESTS[_NAMES[kind]][1], payload)
    else:
        message = {"kind": "unknown", "number": number, "payload": payload.hex()}
    return {"direction": "from box" if kind & ANSWER else "to box", "seq": seq, "message": message}


def read_stream(data: bytes, reader: str) -> list[dict | str]:
    """What `reader`, "box" or "tracker", finds in a run of bytes: a frame's `seq` and `message`, or the word for its fault. What has no end yet is left."""
    mine = {"box": "to box", "tracker": "from box"}[reader]
    found: list[dict | str] = []
    for run in data.split(b"\0")[:-1]:
        if not run:
            continue
        try:
            read = decode(run + b"\0")
        except FrameError as why:
            found.append(why.fault)
        else:
            found.append({"seq": read["seq"], "message": read["message"]} if read["direction"] == mine else "kind")
    return found


# One pulse's record ------------------------------------------------------------------------------------------------------------------


def pack_record(**fields: int) -> int:
    """One pulse's 32 bits. Refuses what the box never says: a body trigger without a face trigger, a count without a delay."""
    if set(fields) != set(RECORD):
        raise ValueError(f"the fields are {list(RECORD)}")
    word = 0
    for name, (at, bits) in RECORD.items():
        if not 0 <= fields[name] < 1 << bits:
            raise ValueError(f"{name} {fields[name]}")
        word |= fields[name] << at
    if fields["body"] and not fields["face"]:
        raise ValueError("a body trigger without a face trigger")
    for eye in ("left", "right"):
        if (fields[f"{eye}_exposures"] == 0) != (fields[f"{eye}_delay"] == DELAY_NONE):
            raise ValueError(f"{eye}: a count and a delay that contradict each other")
    return word


def unpack_record(word: int) -> dict[str, int]:
    return {name: word >> at & (1 << bits) - 1 for name, (at, bits) in RECORD.items()}


# The head's state and the lamps: WELFARE item 2 --------------------------------------------------------------------------------------

UNKNOWN, FREE, FIXED, NO_ANIMAL = range(4)  #: the report's `head`
STARTED, CLOSED, SILENCE, SETUP_OVER, ASKED, OTHER_SESSION, HEAD_FREE, NOT_RELEASED, NOT_KEPT = range(1, 10)  #: `dark_why` and `lamps_why`; 0 nothing
DARK, FLASH, STEADY = range(3)  #: `lamps`

SILENCE_MS = 60_000
SETUP_MS = 1_800_000
LEVEL_MAX_MV = 5000
FLASH_MAX_US = 1050
FLASH_DELAY_MAX_US = 500
SPENT_KEPT = 64
NOTE_FAULT = 1 << 15  #: the report's `faults`: the box's note is not in order
NOTE_ROOM = 1 << 16  #: there is little room left for notes
COUNT_MAX = 0xFFFFFFFF
CAUSE_UNKNOWN, POWER_ON, WATCHDOG, HELD_BREAK, LOADED, BROWN_OUT = range(6)  #: the report's `reset_cause`
BRIDGED = (WATCHDOG,)  #: the box did not lose its power, and can tell
RESTARTS_MS = 600_000  #: the tracker's: the third restart within this is not bridged
RESTARTS_BRIDGED = 2


@dataclass(frozen=True)
class Release:
    """What the PI has released for sessions. `modes`: 1 flash, 2 steady, 3 both."""

    modes: int
    longest_flash_us: int = FLASH_MAX_US


@dataclass(frozen=True)
class Opening:
    """What `session_open` and `session_resume` carry, without the confirmation."""

    session: int
    head: int
    lamp_mv: int
    lamps: int
    flash_delay_us: int
    flash_us: int


@dataclass(frozen=True)
class Note:
    """What outlives a restart: the contract's part 6. `right` is the kind and the number that were in force; `ended` has a setup's number too.

    `start` is the `boot_count` it was written in: so the one before a resume differs from the one that it replaces."""

    session: Opening | None = None
    right: tuple[int, int] | None = None
    ended: tuple[int, ...] = ()
    start: int = 0
    behavior: bool = False  #: the behavior lamps may come back in this session: nobody has put them out

    def says(self) -> tuple:
        return self.session, self.right, self.ended, self.behavior


class PowerCut(Exception):
    """The box lost its power. Whoever caught it starts it again with `HeadState.restart`."""


class Memory:
    """The flash, as far as part 6 needs it. How the notes lie in it is this reference's own: the firmware's may differ.

    `flash`: "good", "nearly full" (all is written, and there is little room), "full" (nothing can be written, the old note can be made
    unreadable), "no notes" (only the starts can be counted) or "dead". `cut`: where in the next write the power goes.
    `starts`: how often the box has started; None if that cannot be read.
    `watch` is told of every note before its first byte, and with None of the zeros."""

    VERSION = 1

    def __init__(self, starts: int | None = 16) -> None:
        self.data = b""
        self.starts = starts
        self.flash = "good"
        self.cut: str | None = None
        self.watch: Callable[[Note | None], None] = lambda note: None

    def start(self) -> int:
        """This start's `boot_count`: one more than any before it, written and read back. 0 if that is not certain."""
        cut, self.cut = self.cut, None
        if self.starts is None or self.starts >= COUNT_MAX or self.flash in ("full", "dead"):
            return 0
        if cut != "before":
            self.starts += 1  # a count that was begun is used up, whole or not
        if cut:
            raise PowerCut(cut)
        return self.starts

    def write(self, note: Note) -> bool:
        """Whether it was written and reads back."""
        self.watch(note)
        cut, self.cut = self.cut, None
        new = self._coded(note)
        if cut is None:
            if self.flash in ("good", "nearly full"):
                self.data = new
            return self.data == new and self.read() == note
        self.data = {"before": self.data, "half": new[: len(new) // 2], "after": new}[cut]
        raise PowerCut(cut)

    def void(self) -> bool:
        """Zeros over what is there: no erase is needed for it. The next start sees that something was there."""
        self.watch(None)
        if self.flash not in ("no notes", "dead"):
            self.data = bytes(len(self.data) or 1)
        return not any(self.data)

    def read(self) -> Note | None:
        """None for one that is in doubt. A memory that never had one gives an empty note."""
        if not self.data:
            return Note()
        if len(self.data) < 3 or not any(self.data) or crc16(self.data[:-2]) != int.from_bytes(self.data[-2:], "little") or self.data[0] != self.VERSION:
            return None
        head = struct.Struct("<BI QBHBHH BQ BB")
        if len(self.data) < head.size + 2 or len(self.data) != head.size + 8 * self.data[head.size - 1] + 2:
            return None  # the last byte of the head is how many numbers follow; a check of 16 bits can be right by chance
        _, start, *opening, kind, confirm, behavior, n = head.unpack_from(self.data)
        ended = struct.unpack_from(f"<{n}Q", self.data, head.size)
        return Note(Opening(*opening) if opening[0] else None, (kind, confirm) if confirm else None, ended, start, bool(behavior))

    def _coded(self, note: Note) -> bytes:
        s = note.session or Opening(0, 0, 0, 0, 0, 0)
        kind, confirm = note.right or (0, 0)
        data = struct.pack(
            "<BI QBHBHH BQ BB", self.VERSION, note.start, s.session, s.head, s.lamp_mv, s.lamps, s.flash_delay_us, s.flash_us, kind, confirm,
            note.behavior, len(note.ended),
        )  # fmt: skip
        data += struct.pack(f"<{len(note.ended)}Q", *note.ended)
        return data + struct.pack("<H", crc16(data))

    def spoil(self, how: str) -> None:
        """What a box finds when it starts: "as it was", "missing", "damaged", "half written", "another version" or "another length" (its
        count says one number more than follows). The last two pass the check."""
        if how == "missing":
            self.data = b""
        elif how == "damaged":
            self.data = self.data[:-1] + bytes([self.data[-1] ^ 0x10]) if self.data else b"\x01"
        elif how == "half written":
            self.data = self.data[: len(self.data) // 2] or b"\x01"
        elif how == "another version":
            whole = bytes([self.VERSION + 1]) + (self.data or self._coded(Note()))[1:-2]
            self.data = whole + struct.pack("<H", crc16(whole))
        elif how == "another length":
            if self.read():  # else it is in doubt already
                whole = bytearray((self.data or self._coded(Note()))[:-2])
                whole[31] += 1
                self.data = bytes(whole) + struct.pack("<H", crc16(bytes(whole)))
        elif how != "as it was":
            raise ValueError(how)


def _flash_allowed(lamps: int, delay_us: int, length_us: int) -> bool:
    return lamps <= STEADY and delay_us <= FLASH_DELAY_MAX_US and length_us <= FLASH_MAX_US and not (lamps == FLASH and length_us == 0)


class HeadState:
    """The contract's parts 6 and 7, on a clock in ms that it is given and that never goes back or wraps."""

    def __init__(self, released: Release | None = None, memory: Memory | None = None):
        self.released = released
        self.memory = memory or Memory()
        self.now = 0
        self.marker = 0  #: not in the flash: a register that only a watchdog's reset leaves as it was
        self.restart(POWER_ON)

    def restart(self, cause: int) -> None:
        """All dark; what the note says is still known. What was in force in its session waits if the power was not lost, and has ended if it was. The
        behavior lamps may come back after any restart, as after our own programs' silence, and only when `behavior_return` asks for it."""
        marker, self.marker = self.marker, 0
        if cause == WATCHDOG and not marker:
            cause = CAUSE_UNKNOWN
        self.reset_cause = cause
        self.boot_count = self.memory.start()  #: 0: the starts cannot be counted, and nothing lights
        note = self.memory.read()
        self.note_in_order = note is not None
        self.written = note  #: what the flash holds; None if that is in doubt
        note = note or Note()
        self.head = UNKNOWN
        self.confirm = 0  #: the one in force; 0 none
        self.session = note.session  #: the open one, as it was opened
        self.waits = note.right  #: after a restart: the kind and the number that a resume may bring back
        self.returns = note.behavior  #: the behavior lamps are lit in this session, or may come back after a restart or a silence
        self.spent = list(note.ended)
        self.level_mv = 0
        self.lamps = (DARK, 0, 0)  #: the behavior lamps' mode, the flash's delay and length
        self.dark_why = self.lamps_why = STARTED
        self.alive_at = self.given_at = self.now  #: for what waits, the start
        if self.waits and cause not in BRIDGED:
            self._end(STARTED, returns=True)
            self._keep()
            if not self.note_in_order:
                return  # the old note may still say that something waits: the next start must not bridge it
        self.marker = self.boot_count

    def ask(self, now: int, kind: str, **fields: int) -> str | None:
        """The answer's status; None for a request that is not about the lamps, which changes nothing here."""
        self.tick(now)
        does = getattr(self, f"_{kind}", None) if kind in _LAMP_REQUESTS else None
        if does is None and kind not in REQUESTS:
            raise ValueError(kind)
        return does(**fields) if does else None

    def tick(self, now: int) -> None:
        if now < self.now:
            raise ValueError("the clock went back")
        self.now = now
        if not self.confirm and not self.waits:
            return
        silent, over = self.alive_at + SILENCE_MS, self.given_at + SETUP_MS
        if self.session or silent <= over:
            why, at = SILENCE, silent
        else:
            why, at = SETUP_OVER, over
        if now >= at:
            self._end(why, returns=True)
            self._keep()

    def report(self) -> dict[str, int]:
        """The report's fields that this decides; of `faults` bits 15 and 16 only."""
        setup = self.confirm and not self.session
        faults = (0 if self.note_in_order else NOTE_FAULT) | (NOTE_ROOM if self.memory.flash in ("nearly full", "full") else 0)
        return {
            "boot_count": self.boot_count, "reset_cause": self.reset_cause, "head": self.head, "dark_why": self.dark_why, "lamps_why": self.lamps_why,
            "released": self.released.modes if self.released else 0,
            "setup_left_s": -((self.now - self.given_at - SETUP_MS) // 1000) if setup else 0,
            "session": self.session.session if self.session else 0, "lamp_mv": self.level_mv, "lamps": self.lamps[0],
            "faults": faults,
        }  # fmt: skip

    def outputs(self) -> dict:
        """What reaches the lamps: the level, the eye lamp driver's supply, the flash's delay and length, steady, the behavior lamps' supply."""
        mode, delay, length = self.lamps
        return {
            "level_mv": self.level_mv, "eye_lamp_supply": self.level_mv > 0,
            "flash": (delay, length) if mode == FLASH else None, "steady": mode == STEADY, "behavior_supply": mode != DARK,
        }  # fmt: skip

    # What a confirmation goes through

    def _spend(self, confirm: int) -> None:
        if confirm and confirm not in self.spent:
            self.spent = [*self.spent, confirm][-SPENT_KEPT:]

    def _end(self, why: int, returns: bool = False) -> None:
        """All dark, and the state unknown. With `returns` the behavior lamps may still come back if they might before. Whoever calls it keeps the note next."""
        returns = returns and self.returns
        if not self.confirm and not self.waits and self.returns == returns:
            return
        self._spend(self.waits[1] if self.waits else self.confirm)
        self.confirm, self.head, self.waits, self.returns = 0, UNKNOWN, None, returns
        self.level_mv, self.lamps = 0, (DARK, 0, 0)
        self.dark_why = self.lamps_why = why

    def _keep(self, anew: bool = False) -> bool:
        """The note as it should be now, written if it says something else, or `anew`. If it cannot be, none is left. False: an old one may still
        be there. Whoever calls it has made all dark."""
        right, ended = self.waits, self.spent
        if self.confirm and self.session and self.head != UNKNOWN:
            right = (self.head, self.confirm)
        elif self.confirm:
            ended = [*ended, self.confirm][-SPENT_KEPT:]  # a setup's, or that of `behavior_return`, is never taken again after a restart
        note = Note(self.session, right, tuple(ended), self.boot_count, self.returns)
        if not anew and self.written and note.says() == self.written.says():
            return True
        self.note_in_order = self.memory.write(note)
        if self.note_in_order:
            self.written = note
        else:
            self.written = Note() if self.memory.void() else None
        if self.written is None:
            self.marker = 0  # an old note may say too much: no restart is bridged before this box has started anew
        return self.written is not None

    def _fresh(self, confirm: int) -> bool:
        """A new one: made for this start of the box, and neither in force, waiting nor ended."""
        known = confirm in (0, self.confirm, *self.spent) or bool(self.waits and confirm == self.waits[1])
        return not known and confirm >> 32 == self.boot_count

    def _begin(self, head: int, confirm: int, session: Opening | None = None) -> bool:
        """Dark, the note, and only then in force. False if there is no note of it, or no count of the starts: then it has ended already."""
        self._end(ASKED)
        if not self.boot_count:
            self.dark_why = self.lamps_why = NOT_KEPT
            self._spend(confirm)
            self._keep()
            return False
        before, self.session = self.session, session
        self.head, self.confirm = head, confirm
        self.alive_at = self.given_at = self.now
        self.returns = session is not None and session.lamps != DARK
        self._keep()
        if self.note_in_order:
            return True
        self._end(NOT_KEPT)
        self.session = before
        return False

    def _gives(self, head: int) -> tuple[int, tuple[int, int, int], int]:
        """In the open session: the level, the behavior lamps, and why these are dark."""
        opened, release = self.session, self.released
        assert opened is not None
        flash = opened.lamps == FLASH
        allowed = release is not None and release.modes & opened.lamps and not (flash and opened.flash_us > release.longest_flash_us)
        lamps = (opened.lamps, opened.flash_delay_us, opened.flash_us) if allowed else (DARK, 0, 0)
        return opened.lamp_mv if head == FIXED else 0, lamps, NOT_RELEASED if opened.lamps and not allowed else 0

    def _light_session(self) -> str:
        self.level_mv, self.lamps, self.lamps_why = self._gives(self.head)
        self.dark_why = {FIXED: 0, FREE: HEAD_FREE, UNKNOWN: STARTED}[self.head]
        return "ok"

    def _refuse(self, status: str, confirm: int, returns: bool = False) -> str:
        """For the five requests that carry a confirmation, and `behavior_return`."""
        if status != "session_open":
            self._end(OTHER_SESSION if status == "another_session" else ASKED, returns)
        if confirm != self.confirm and not (self.waits and confirm == self.waits[1]):
            self._spend(confirm)
        if status != "session_open":  # a lamp may be lit then, and no note is written or wiped beside one
            self._keep()
        return status

    # The requests

    def _head_fixed(self, confirm: int) -> str:
        return self._confirm_outside(FIXED, confirm)

    def _no_animal(self, confirm: int) -> str:
        return self._confirm_outside(NO_ANIMAL, confirm)

    def _confirm_outside(self, head: int, confirm: int) -> str:
        if self.session:
            return self._refuse("session_open", confirm)
        if confirm and (head, confirm) == (self.head, self.confirm):
            return "ok"
        if not self._fresh(confirm):
            return self._refuse("not_confirmed", confirm)
        if not self._begin(head, confirm):
            return "not_kept"
        self.dark_why = 0
        if head == NO_ANIMAL:
            self.lamps_why = 0
        return "ok"

    def _dark(self, silence: int = 0) -> str:
        """With `silence` 1 as if the 60 s had run out; with anything else it ends all."""
        if silence == 1:
            self._end(SILENCE, returns=True)
        else:
            self._end(ASKED)
        return "ok" if self._keep() else "not_kept"

    def _given(self) -> tuple[int, tuple[int, int, int], int]:
        """What the session's confirmation gives, in force or waiting."""
        head = self.waits[0] if self.waits else self.head
        return self._gives(head) if self.session and head != UNKNOWN else (0, (DARK, 0, 0), 0)

    def _unsaid(self) -> bool:
        """Whether in this session an old note may still say what has ended: then all that puts out goes the way of `dark`, 8 until it is stored."""
        return self.session is not None and self.written is None

    def _lamp(self, mv: int) -> str:
        if mv == 0 and (self._given()[0] or self._unsaid()):
            return self._dark()
        if mv == self.level_mv:
            return "ok"
        if mv == 0:
            self.level_mv, self.dark_why = 0, ASKED
            return "ok"
        if self.session:
            return "session_open"
        if mv > LEVEL_MAX_MV:
            return "out_of_range"
        if self.head not in (FIXED, NO_ANIMAL):
            return "not_confirmed"
        self.level_mv, self.dark_why = mv, 0
        return "ok"

    def _behavior_lamps(self, lamps: int, flash_delay_us: int, flash_us: int) -> str:
        asked = (lamps, flash_delay_us, flash_us)
        if lamps == DARK:
            if self.returns or self._unsaid():  # also while the mode is not released
                return self._dark()
            if self.lamps[0] != DARK:
                self.lamps, self.lamps_why = (DARK, 0, 0), ASKED
            return "ok"
        if asked == self.lamps:
            return "ok"
        if self.session:
            return "session_open"
        if not _flash_allowed(*asked):
            return "out_of_range"
        if self.head != NO_ANIMAL:
            return "not_confirmed"
        self.lamps, self.lamps_why = asked, 0
        return "ok"

    @staticmethod
    def _in_range(asked: Opening) -> bool:
        return (
            asked.session != 0
            and asked.head in (FREE, FIXED)
            and asked.lamp_mv <= (LEVEL_MAX_MV if asked.head == FIXED else 0)
            and _flash_allowed(asked.lamps, asked.flash_delay_us, asked.flash_us)
        )

    def _session_open(self, confirm: int, **fields: int) -> str:
        asked = Opening(**fields)
        if self.session:
            again = asked == self.session and (asked.head, confirm) == (self.head, self.confirm)
            return "ok" if again else self._refuse("session_open", confirm)
        if not self._in_range(asked):
            return self._refuse("out_of_range", confirm)
        if self.head == NO_ANIMAL or not self._fresh(confirm):
            return self._refuse("not_confirmed", confirm)
        return self._light_session() if self._begin(asked.head, confirm, asked) else "not_kept"

    def _session_resume(self, confirm: int, **fields: int) -> str:
        asked, opened = Opening(**fields), self.session
        kind, number = self.waits or (self.head, self.confirm)
        if opened and number and kind != UNKNOWN:
            level = opened.lamp_mv if kind == FIXED else 0
            held = Opening(opened.session, kind, level, opened.lamps, opened.flash_delay_us, opened.flash_us)
            if (asked, confirm) == (held, number):
                return self._take_up() if self.waits else "ok"
        returns = not self.confirm  # after a restart or a silence only the confirmation is refused, and not the behavior lamps
        if not self._in_range(asked):
            return self._refuse("out_of_range", confirm, returns)
        return self._refuse("not_confirmed" if opened and asked.session == opened.session else "another_session", confirm, returns)

    def _take_up(self) -> str:
        """What waits is in force again, once a note of this start says so. Without one it has ended."""
        assert self.waits
        if not self.boot_count:
            self._end(NOT_KEPT, returns=True)
            self._keep()
            return "not_kept"
        (self.head, self.confirm), self.waits = self.waits, None
        self.alive_at = self.given_at = self.now
        self._keep(anew=True)
        if self.note_in_order:
            return self._light_session()
        self._end(NOT_KEPT)
        return "not_kept"

    def _session_confirm(self, session: int, head: int, confirm: int) -> str:
        ours = self.session is not None and session == self.session.session
        if head not in (FREE, FIXED):
            return self._refuse("out_of_range", confirm)
        if ours and confirm and (head, confirm) == (self.head, self.confirm):
            return "ok"
        if not ours:
            return self._refuse("another_session", confirm)
        if self.head != UNKNOWN or not self._fresh(confirm) or (head == FIXED and self.session.head == FREE):
            return self._refuse("not_confirmed", confirm)
        return self._light_session() if self._begin(head, confirm, self.session) else "not_kept"

    def _behavior_return(self, session: int, number: int) -> str:
        """After a restart or a silence, the behavior lamps alone, as the session was opened. `number` keeps them lit and confirms nothing."""
        if not self.session or session != self.session.session:
            return self._refuse("another_session", number)
        if number and number == self.confirm and self.head == UNKNOWN:
            return "ok"
        if not self.returns or self.confirm or not self._fresh(number):
            return self._refuse("not_confirmed", number, returns=0 < number >> 32 < self.boot_count)
        return self._light_session() if self._begin(UNKNOWN, number, self.session) else "not_kept"

    def _session_close(self, session: int) -> str:
        if self.session and session not in (0, self.session.session):
            return "another_session"
        self._end(CLOSED)
        if self.session:
            self.dark_why = self.lamps_why = CLOSED
        self.session = None
        return "ok" if self._keep() else "not_kept"

    def _lamp_alive(self, confirm: int) -> str:
        if not confirm or confirm != self.confirm:
            return "not_confirmed"
        self.alive_at = self.now
        return "ok"

    def _load_begin(self) -> str:
        """What it does to the lamps. Whether the image is taken is the plan's Task 9."""
        if self.session:
            return "session_open"
        self._end(ASKED)
        return "ok"


_LAMP_REQUESTS = (
    "head_fixed", "no_animal", "dark", "lamp", "behavior_lamps", "session_open", "session_resume", "session_confirm", "session_close",
    "lamp_alive", "load_begin", "behavior_return",
)  # fmt: skip


class Restarts:
    """The tracker's count of the box's restarts since a person confirmed, on a clock in ms that runs in sleep: the contract's part 8, point 5.

    It is kept beside the confirmation. A tracker that has lost it bridges nothing."""

    def __init__(self, confirm: int):
        self.made_in = confirm >> 32
        self.times: list[int] = []

    def bridged(self, now: int, boot_count: int) -> bool:
        """After a report: may a resume be sent? Starts that nobody saw are counted as of now."""
        unseen = boot_count - self.made_in - len(self.times)
        if not boot_count or unseen < 0 or (self.times and now < self.times[-1]):
            return False
        self.times += [now] * unseen
        return sum(now - at <= RESTARTS_MS for at in self.times) <= RESTARTS_BRIDGED
