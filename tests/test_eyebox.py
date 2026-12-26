"""The eye box's contract: the document, the golden files and the Python reference all say the same. WELFARE item 2 in `HeadState`'s part.

The tables are read from `docs/contracts/eye-box.md`, so what is expected here is the document's and not the code's."""

from __future__ import annotations

import binascii
import copy
import itertools
import json
import random
import re
import struct
import subprocess
import sys
from pathlib import Path

import pytest

from wl_xgaze import eyebox
from wl_xgaze.eyebox import KINDS, REQUESTS, STATUS, FrameError, HeadState, Memory, PowerCut, Release

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import make_golden_box as golden  # noqa: E402
from make_golden_box import (  # noqa: E402
    AFTER, AS_FIXED, AS_FREE, EVENTS, FLASH, FOREIGN, IN_DOUBT, LAST, NEW, NEWER, NO_LAMPS, OTHER, OURS, OUT_OF_RANGE, OVER, POWER_LOST, RESTARTS, SILENT,
    START, STEADY, last, new, of,
)  # fmt: skip

CONTRACT = ROOT / "docs" / "contracts" / "eye-box.md"
PLAN = ROOT / "docs" / "superpowers" / "plans" / "2026-12-25-eye-box.md"
GOLDEN = ROOT / "tests" / "golden" / "box-v1"
CASES = json.loads((GOLDEN / "cases.json").read_text())
BAD = json.loads((GOLDEN / "bad.json").read_text())
RECORDS = json.loads((GOLDEN / "records.json").read_text())
STREAMS = json.loads((GOLDEN / "stream.json").read_text())
TRACES = json.loads((GOLDEN / "traces.json").read_text())
CODES = {"u8": "B", "u16": "H", "u32": "I", "u64": "Q", "i32": "i"}
LARGEST = {"B": 0xFF, "H": 0xFFFF, "I": 0xFFFFFFFF, "Q": 0xFFFFFFFFFFFFFFFF, "i": 0x7FFFFFFF}


def tables() -> dict[tuple[str, ...], list[list[str]]]:
    """Every table of the contract by its first row."""
    found, rows = {}, []
    for line in [*CONTRACT.read_text().splitlines(), ""]:
        if line.startswith("|"):
            rows.append([cell.strip() for cell in line.strip().strip("|").split("|")])
        elif rows:
            assert set("".join(rows[1])) <= set("-"), rows[0]
            assert all(len(row) == len(rows[0]) for row in rows), rows[0]
            found.setdefault(tuple(rows[0]), rows[2:])
            rows = []
    return found


TABLES = tables()


def table(*first_cells: str) -> list[list[str]]:
    (found,) = [rows for head, rows in TABLES.items() if head[: len(first_cells)] == first_cells]
    return found


def word(cell: str) -> str:
    return cell.strip("`")


# The frame ---------------------------------------------------------------------------------------------------------------------------


def test_crc16_check_value():
    assert eyebox.crc16(b"123456789") == 0x29B1
    rng = random.Random(1)
    for n in range(300):  # Python's own: the same polynomial, given the same start
        data = rng.randbytes(n)
        assert eyebox.crc16(data) == binascii.crc_hqx(data, 0xFFFF)


def test_cobs_round_trips():
    rng = random.Random(2)
    for n in range(301):
        for data in (bytes(n), b"\xff" * n, rng.randbytes(n), bytes(rng.choice((0, 1, 255)) for _ in range(n))):
            coded = eyebox.cobs_encode(data)
            assert 0 not in coded and len(coded) <= 302
            assert eyebox.cobs_decode(coded) == data


@pytest.mark.parametrize(
    ("data", "coded"),
    [
        ("", "01"), ("00", "0101"), ("0000", "010101"), ("11220033", "0311220233"), ("11000000", "0211010101"),
        ("01" * 254, "ff" + "01" * 254), ("01" * 255, "ff" + "01" * 254 + "0201"), ("01" * 254 + "00", "ff" + "01" * 254 + "0101"),
        ("00" + "01" * 254, "01ff" + "01" * 254), ("01" * 253 + "00", "fe" + "01" * 253 + "01"),
    ],
)  # fmt: skip
def test_cobs_by_hand(data, coded):
    assert eyebox.cobs_encode(bytes.fromhex(data)).hex() == coded
    assert eyebox.cobs_decode(bytes.fromhex(coded)).hex() == data


def test_an_empty_group_after_a_full_one_is_taken():
    assert eyebox.cobs_decode(b"\xff" + b"\x01" * 254 + b"\x01") == b"\x01" * 254


# The golden files and the document ---------------------------------------------------------------------------------------------------


def make_golden(*args) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, ROOT / "tools" / "make_golden_box.py", *args], capture_output=True, text=True, cwd=ROOT)


def test_golden_files_are_the_codes_own_and_the_check_can_fail(tmp_path):
    checked = make_golden("--check")
    assert checked.returncode == 0, checked.stdout + checked.stderr
    assert make_golden("--dir", tmp_path).returncode == 0
    (tmp_path / "bad.json").write_bytes((GOLDEN / "records.json").read_bytes())
    (tmp_path / "cases.json").unlink()
    (tmp_path / "more.json").write_text("[]")
    checked = make_golden("--check", "--dir", tmp_path)
    assert checked.returncode == 1
    assert checked.stdout.split("\n")[:3] == ["differs: bad.json", "missing: cases.json", "not one of ours: more.json"]


def encoded(case: dict) -> bytes:
    message = dict(case["message"])
    kind = message.pop("kind")
    if kind == "unknown":
        payload = bytes.fromhex(message["payload"]) if "payload" in message else bytes([STATUS[message["status"]]])
        return eyebox.frame(message["number"] | (0x80 if case["direction"] == "from box" else 0), case["seq"], payload)
    if kind == "batch":
        return eyebox.encode_batch(case["seq"], **message)
    make = eyebox.encode_request if case["direction"] == "to box" else eyebox.encode_reply
    return make(case["seq"], kind, **message)


@pytest.mark.parametrize("case", CASES, ids=lambda case: case["name"])
def test_golden_cases_decode_and_encode_to_their_bytes(case):
    wire = bytes.fromhex(case["wire"])
    assert eyebox.decode(wire) == {key: case[key] for key in ("direction", "seq", "message")}
    assert encoded(case) == wire


def by_the_document(case: dict) -> bytes:
    """A case's body made from the contract's tables alone, without the codec under test."""
    message, asked = case["message"], case["direction"] == "to box"
    numbers = {word(name): (int(kind, 16), payload) for kind, name, payload, _ in table("Kind", "Name")}
    if message["kind"] == "unknown":
        kind = message["number"]
        payload = bytes.fromhex(message["payload"]) if asked else b""
    elif message["kind"] == "batch":
        kind = 0x40
    else:
        kind, listed = numbers[message["kind"]]
        payload = b"".join(struct.pack("<" + CODES[c], message[f]) for f, c in re.findall(r"`(\w+)` (\w+)", listed)) if asked else b""
    if "status" in message:
        payload = bytes([{word(name): int(n) for n, name, _ in table("Status")}[message["status"]]])
    elif not asked:
        batch = "records" in message
        rows = table_with("n" if batch else "boot_count", "fw_major" not in message)
        payload = b"".join(struct.pack("<" + CODES[c], message[word(f)]) for _, c, f, _ in rows)
        payload += b"".join(struct.pack("<I", record) for record in message.get("records", []))
    body = bytes([1, kind | (0 if asked else 0x80), case["seq"]]) + payload
    return body + binascii.crc_hqx(body, 0xFFFF).to_bytes(2, "little")


def table_with(field: str, batch: bool) -> list[list[str]]:
    """The report's table or the batch's: both have the same first row."""
    (found,) = [rows for rows in offset_tables() if (rows[0][2] == "`boot_count`") == batch]
    assert any(word(row[2]) == field for row in found)
    return found


def offset_tables() -> list[list[list[str]]]:
    text, found = CONTRACT.read_text(), []
    for block in re.findall(r"\| Offset \| Type .*\n\|[-|]+\n((?:\|.*\n)+)", text):
        found.append([[c.strip() for c in line.strip("|").split("|")] for line in block.splitlines()])
    assert len(found) == 2
    return found


@pytest.mark.parametrize("case", CASES, ids=lambda case: case["name"])
def test_the_documents_tables_alone_make_the_golden_bytes(case):
    assert eyebox.cobs_decode(bytes.fromhex(case["wire"])[:-1]) == by_the_document(case)


def test_the_offsets_are_the_sums_of_the_types():
    for rows, size in zip(offset_tables(), (74, 26), strict=True):
        at = 0
        for offset, kind, name, _ in rows:
            assert int(offset) == at, name
            at += struct.calcsize("<" + CODES[kind])
        assert at == size


def test_every_kind_and_status_has_a_golden_case():
    named = {word(name): int(kind, 16) for kind, name, _, _ in table("Kind", "Name")}
    assert named | {"batch": 0xC0} == KINDS
    assert {word(name): int(n) for n, name, _ in table("Status")} == STATUS
    seen = {(c["direction"], c["message"]["kind"], c["message"].get("status")) for c in CASES}
    for _, name, _, refused in table("Kind", "Name"):
        kind = word(name)
        assert ("to box", kind, None) in seen
        may = {s for s, n in STATUS.items() if str(n) in refused.split(", ")}
        may |= {None} if kind in ("report", "records") else {"ok"}
        assert {status for way, k, status in seen if (way, k) == ("from box", kind)} == may, kind
    assert ("from box", "batch", None) in seen
    assert {status for _, _, status in seen} - {None} == set(STATUS)


def test_every_field_has_a_case_at_its_largest():
    largest = {c["name"]: c["message"] for c in CASES if c["name"].endswith(".largest")}
    for kind, (_, fields) in REQUESTS.items():
        for name, code in fields:
            assert largest[f"{kind}.request.largest"][name] == LARGEST[code]
    for name, code in eyebox.REPORT:
        assert largest["report.answer.largest"][name] == LARGEST[code]
    for kind in ("batch.largest", "records.answer.largest"):
        for name, code in eyebox.BATCH_HEAD:
            assert largest[kind][name] == (64 if name == "n" else LARGEST[code])
    full = next(bytes.fromhex(c["wire"]) for c in CASES if c["name"] == "batch.largest")
    assert 0xFF == full[0], "no case has a COBS group of 254: both sides would agree on a wrong one"


@pytest.mark.parametrize("case", BAD, ids=lambda case: case["name"])
def test_bad_frames_are_named(case):
    wire = bytes.fromhex(case["wire"])
    assert wire.index(0) == len(wire) - 1, "a bad case is one frame"
    with pytest.raises(FrameError) as refused:
        eyebox.decode(wire)
    assert refused.value.fault == case["error"]


def test_every_fault_has_a_bad_case():
    faults = [word(name) for name, _ in table("Fault")]
    assert {case["error"] for case in BAD} == set(faults)


@pytest.mark.parametrize("wire", [b"", b"\0", b"\x02\x01", b"\x01\0\x01\0"], ids=["nothing", "empty", "no end", "a zero inside"])
def test_what_is_no_frame_is_cobs(wire):
    with pytest.raises(FrameError) as refused:
        eyebox.decode(wire)
    assert refused.value.fault == "cobs"


def test_no_wire_holds_a_zero_but_its_last_byte():
    for case in CASES:
        wire = bytes.fromhex(case["wire"])
        assert wire.index(0) == len(wire) - 1, case["name"]


def test_a_single_bit_flip_is_never_taken():
    """The CRC finds every single flip in a body. One in a COBS code moves bytes about; in all of these it is found as well."""
    for case in CASES:
        wire = bytes.fromhex(case["wire"])
        for bit in range(8 * (len(wire) - 1)):
            flipped = bytearray(wire)
            flipped[bit // 8] ^= 1 << bit % 8
            with pytest.raises(FrameError):
                eyebox.decode(bytes(flipped))


def test_a_batch_of_ten_is_73_bytes_on_the_wire():
    (ten,) = [c for c in CASES if c["name"] == "batch.of-10"]
    assert len(bytes.fromhex(ten["wire"])) == 73


def test_a_batch_of_64_fits():
    (full,) = [c for c in CASES if c["name"] == "batch.largest"]
    assert len(eyebox.cobs_decode(bytes.fromhex(full["wire"])[:-1])) == 287 <= eyebox.MAX_BODY
    message = {k: v for k, v in full["message"].items() if k != "kind"}
    for n, words in ((65, 65), (0, 0), (64, 63)):
        with pytest.raises(ValueError):
            eyebox.encode_batch(0, **message | {"n": n, "records": [1] * words})


@pytest.mark.parametrize(
    ("kind", "fields"),
    [("lamp", {}), ("lamp", {"mv": 1, "v": 2}), ("lamp", {"mv": 65536}), ("lamp", {"mv": -1}), ("dark", {}), ("dark", {"silence": 0, "why": 1})],
)
def test_what_does_not_fit_is_not_sent(kind, fields):
    with pytest.raises(ValueError):
        eyebox.encode_request(0, kind, **fields)


def test_an_answer_that_no_box_gives_is_not_made():
    for kind, status, fields in (("report", "ok", {}), ("records", "ok", {}), ("lamp", None, {}), ("lamp", "ok", {"mv": 1})):
        with pytest.raises(ValueError):
            eyebox.encode_reply(0, kind, status, **fields)
    with pytest.raises(ValueError):
        eyebox.frame(0x7F, 0, bytes(296))


@pytest.mark.parametrize("case", STREAMS, ids=lambda case: case["name"])
def test_streams_are_taken_apart(case):
    wire = bytes.fromhex(case["wire"])
    assert eyebox.read_stream(wire, case["reader"]) == case["found"]
    faults = [word(name) for name, _ in table("Fault")]
    whole = [run for run in wire.split(b"\0")[:-1] if run]
    assert len(case["found"]) == len(whole)
    for found, run in zip(case["found"], whole, strict=True):
        if isinstance(found, str):
            assert found in faults
        else:
            assert eyebox.decode(run + b"\0") == found | {"direction": "to box" if case["reader"] == "box" else "from box"}


def test_the_streams_show_what_the_document_says_of_a_reader():
    found = {case["name"]: case["found"] for case in STREAMS}
    assert found["a-run-of-1000-is-one-fault"][0] == "long" and len(found["a-run-of-1000-is-one-fault"]) == 2
    assert len(found["a-run-of-1000-without-an-end"]) == 1
    assert found["an-answer-at-the-box"][0] == found["a-batch-at-the-box"][0] == found["a-request-at-the-tracker"][0] == "kind"
    assert [f["message"]["kind"] for f in found["empty-runs-are-nothing"]] == ["lamp", "dark"]
    assert isinstance(found["half-a-frame-that-runs-into-the-next"][0], str) and found["half-a-frame-that-runs-into-the-next"][1]["seq"] == 7
    assert found["an-empty-group-after-a-full-one"][0]["message"]["number"] == 0x7F


def test_no_two_fields_of_one_type_are_alike_in_one_report():
    (message,) = [c["message"] for c in CASES if c["name"] == "report.answer.each-its-own"]
    for code in "BHI":
        values = [message[name] for name, kind in eyebox.REPORT if kind == code]
        assert len(set(values)) == len(values) >= 5


@pytest.mark.cargo
def test_rust_reproduces_every_golden_case():
    """The box's own codec, through `firmware/proto/examples/echo.rs`: it encodes every case, and reads every wire as a stream."""
    asked, expected = [], []
    for case in CASES:
        asked += [{key: case[key] for key in ("direction", "seq", "message")}]
        asked += [{"reader": "box" if case["direction"] == "to box" else "tracker", "wire": case["wire"]}]
        expected += [{"wire": case["wire"]}, {"found": [{"seq": case["seq"], "message": case["message"]}]}]
    for case in BAD:
        for reader in ("box", "tracker") if case["error"] in ("long", "cobs", "short", "crc", "version") else (_end(case["wire"]),):
            asked += [{"reader": reader, "wire": case["wire"]}]
            expected += [{"found": [case["error"]]}]
    for case in STREAMS:
        asked += [{"reader": case["reader"], "wire": case["wire"]}]
        expected += [{"found": case["found"]}]
    run = ["cargo", "run", "--quiet", "--locked", "--manifest-path", ROOT / "firmware" / "Cargo.toml", "-p", "eyebox-proto", "--example", "echo"]
    # From the root, where rust-toolchain.toml says which Rust.
    ran = subprocess.run(run, input="".join(json.dumps(line) + "\n" for line in asked), capture_output=True, text=True, cwd=ROOT, timeout=600)
    assert ran.returncode == 0, ran.stderr
    answers = [json.loads(line) for line in ran.stdout.splitlines()]
    assert len(answers) == len(expected) > 2 * len(CASES)
    for question, answer, right in zip(asked, answers, expected, strict=True):
        assert answer == right, question


def _end(wire: str) -> str:
    """Who reads such a frame: its kind's bit 7 says so."""
    return "tracker" if eyebox.cobs_decode(bytes.fromhex(wire)[:-1])[1] & 0x80 else "box"


# One pulse's record ------------------------------------------------------------------------------------------------------------------


def test_the_records_bits_are_the_documents():
    listed = {}
    for bits, name, _ in table("Bits"):
        low, _, high = bits.partition("-")
        listed[word(name)] = (int(low), int(high or low) - int(low) + 1)
    assert listed.pop("") == (31, 1)
    assert listed == eyebox.RECORD
    assert sorted(b for at, n in listed.values() for b in range(at, at + n)) == list(range(31))


def test_golden_records():
    for case in RECORDS:
        assert eyebox.pack_record(**case["fields"]) == case["word"] == sum(
            case["fields"][name] << at for name, (at, _) in eyebox.RECORD.items()
        ), case["name"]
        assert eyebox.unpack_record(case["word"]) == eyebox.unpack_record(case["word"] | 1 << 31) == case["fields"]


def test_a_record_holds_every_value_it_must():
    delays = [0, 1, 1023, 1024, 2044, 2045, eyebox.DELAY_MORE]
    one_eye = [(sent, 0, eyebox.DELAY_NONE) for sent in (0, 1)]
    one_eye += list(itertools.product((0, 1), (1, 2, 3), delays))
    one_eye += [(1, 1, delay) for delay in range(eyebox.DELAY_NONE)]
    seen = set()
    for barcode, (face, body), eye in itertools.product((0, 1), ((0, 0), (1, 0), (1, 1)), one_eye):
        for left, right in ((eye, (1, 1, 7)), ((0, 0, 2047), eye)):
            fields = dict(zip(eyebox.RECORD, (barcode, face, body, *left, *right), strict=True))
            packed = eyebox.pack_record(**fields)
            assert packed < 1 << 31 and eyebox.unpack_record(packed) == fields
            seen.add(packed)
    assert len(seen) > 12_000


@pytest.mark.parametrize(
    "wrong",
    [
        {"body": 1}, {"left_exposures": 0}, {"right_exposures": 0}, {"left_delay": 2047}, {"right_delay": 2047}, {"left_exposures": 4},
        {"right_delay": 2048}, {"barcode": 2}, {"left_delay": -1}, {"more": 0},
    ],
    ids=str,
)  # fmt: skip
def test_a_record_that_no_box_makes_is_refused(wrong):
    with pytest.raises(ValueError):
        eyebox.pack_record(**RECORDS[0]["fields"] | wrong)


# The head's state and the lamps ------------------------------------------------------------------------------------------------------

BOTH = Release(modes=3)
FIXED, FREE = AS_FIXED, AS_FREE
STATES = [head for head in next(h for h in TABLES if h[:2] == ("Event", "NONE"))[1:]]


def taken(box: HeadState, now: int, kind: str, **fields) -> None:
    assert box.ask(now, kind, **fields) == "ok"


def opened(box: HeadState, now: int = 0, confirm: int = LAST, how: dict = FIXED) -> HeadState:
    taken(box, now, "session_open", confirm=confirm, **how)
    return box


def in_state(state: str, released: Release | None = BOTH) -> HeadState:
    """A box in one of the contract's states, at 0 ms, lit as far as the state allows. `LAST` was the last confirmation."""
    box = HeadState(released, Memory())
    for step in golden.INTO[state]:
        assert golden.play(box, step).get("status", "ok") == "ok"
    assert name_of(box) == state
    return box


def name_of(box: HeadState) -> str:
    """The state from what the report says, from what the session was opened as, and from what waits."""
    said = box.report()
    if not said["session"]:
        assert not box.waits and not box.returns
        return {0: "NONE", 2: "SETUP", 3: "EMPTY"}[said["head"]]
    as_fixed = box.session.head == 2
    if box.waits:
        assert said["head"] == 0 and not box.confirm
        return "KEPT-FIXED" if box.waits[0] == 2 else "KEPT-FREED" if as_fixed else "KEPT-FREE"
    if said["head"] == 0 and (box.confirm or box.returns):
        assert box.returns
        return ("BACK" if box.confirm else "CUT") + ("" if as_fixed else "-FREE")
    return {0: "LOST" if as_fixed else "LOST-FREE", 1: "FREED" if as_fixed else "FREE", 2: "FIXED"}[said["head"]]


def seen(box: HeadState) -> tuple:
    """All that a tracker or an eye could see, and when it would end."""
    return tuple(box.report().items()), tuple(box.outputs().items()), box.confirm, box.confirm and (box.alive_at, box.given_at), box.waits, box.returns


def is_dark(box: HeadState) -> bool:
    said, out = box.report(), box.outputs()
    dark = not out["level_mv"] and not out["eye_lamp_supply"] and out["flash"] is None and not out["steady"] and not out["behavior_supply"]
    assert dark == (said["lamp_mv"] == 0 and said["lamps"] == 0)
    return dark


WITHOUT_ANSWER = (SILENT, OVER, RESTARTS, POWER_LOST, IN_DOUBT, "any other request")
TABLE = {row[0].replace("`", ""): dict(zip(STATES, row[1:], strict=True)) for row in table("Event", "NONE")}


def test_the_table_is_whole():
    assert set(TABLE) == {*EVENTS, *WITHOUT_ANSWER} and STATES == list(golden.INTO)
    assert [word(row[0].partition(":")[0]) for row in table("State")] == STATES
    assert all(re.fullmatch(r"([–0-7]|own) \S.*", cell) for row in TABLE.values() for cell in row.values())
    asked = {event.partition(",")[0] for event in EVENTS}
    assert asked - {"load_begin"} == set(REQUESTS) - {"report", "train", "eye", "records", "relay", "move"}


def lit_as(state: str) -> tuple[int, int]:
    """The eye lamp's level and the behavior lamps' mode when a state has just begun, by the contract's table of states, on a released box."""
    (_, _, _, eye, lamps) = next(row for row in table("State") if row[0].partition(":")[0] == state)
    return {"dark": 0, "dark until `lamp`": 0, "the session's level": 1500}[eye], {
        "dark": 0, "dark until `behavior_lamps`": 0, "the session's mode, if released": 1}[lamps]  # fmt: skip


@pytest.mark.parametrize("state", STATES)
def test_the_states_are_as_their_table_says(state):
    box = in_state(state)
    _, head, session, _, _ = next(row for row in table("State") if row[0].partition(":")[0] == state)
    assert box.report()["head"] == int(head)
    assert box.report()["session"] == (OURS if session == "open" else 0)
    if state not in ("SETUP", "EMPTY"):
        assert (box.report()["lamp_mv"], box.report()["lamps"]) == lit_as(state)


@pytest.mark.parametrize("state", STATES)
@pytest.mark.parametrize("event", EVENTS)
def test_head_state_table(state, event):
    status, _, then = TABLE[event][state].partition(" ")
    box = in_state(state)
    before, said = seen(box), box.report()
    kind, fields = EVENTS[event](state)
    assert str(STATUS[box.ask(1000 if then == "60 s anew" else 0, kind, **fields)]) == status
    now = box.report()
    if then == "=":
        assert seen(box) == before
    elif then == "60 s anew":
        assert (box.alive_at, box.given_at, now) == (1000, 0, now)
        assert {**now, "setup_left_s": 0} == {**said, "setup_left_s": 0}
    elif then == "that level":
        assert now == said | {"lamp_mv": 5000}
    elif then == "eye lamp dark":
        assert now == said | {"lamp_mv": 0, "dark_why": 5} and not box.outputs()["eye_lamp_supply"]
    elif then == "that mode":
        assert now == said | {"lamps": 2} and box.outputs()["steady"] and box.outputs()["flash"] is None
    elif then == "behavior lamps dark":
        assert now == said | {"lamps": 0, "lamps_why": 5} and not box.outputs()["behavior_supply"]
    else:
        assert name_of(box) == then
        assert (now["lamp_mv"], now["lamps"]) == lit_as(then)


def after(cell: str, state: str) -> str:
    said = cell.partition(" ")[2]
    return state if said == "=" else said


@pytest.mark.parametrize("state", STATES)
def test_the_events_without_an_answer(state):
    silent, over, restart, lost, doubt, other = (after(TABLE[event][state], state) for event in WITHOUT_ANSWER)
    box = in_state(state)
    before = seen(box)
    box.tick(59_999)
    assert {**box.report(), "setup_left_s": 0} == {**dict(before[0]), "setup_left_s": 0} and name_of(box) == state
    box.tick(60_000)
    assert name_of(box) == silent and is_dark(box)
    assert box.report()["dark_why"] == (dict(before[0])["dark_why"] if silent == state else 3)

    box = in_state(state)
    if box.confirm:
        for now in range(0, 1_800_000, 1000):
            box.ask(now, "lamp_alive", confirm=last(state))
        box.tick(1_799_999)
        assert name_of(box) == state and is_dark(box) == is_dark(in_state(state))
        box.tick(1_800_000)
        assert name_of(box) == over
        if over != state:
            assert is_dark(box) and whys(box) == (4, 4)

    for cause in (0, 1, 3, 4, 5, 6, 255):
        box = in_state(state)
        box.restart(cause)
        assert name_of(box) == lost and is_dark(box) and whys(box) == (1, 1) and box.report()["reset_cause"] == cause
        assert box.ask(1, "session_resume", **golden.the_same_resume(state)) != "ok"

    for note, then in (("as it was", restart), ("missing", doubt), ("damaged", doubt), ("half written", doubt), ("another version", doubt), ("another length", doubt)):
        box = in_state(state)
        box.memory.spoil(note)
        box.restart(eyebox.WATCHDOG)
        assert name_of(box) == then and is_dark(box) and whys(box) == (1, 1)
        assert box.report()["faults"] == (0 if note in ("as it was", "missing") else 0x8000)

    assert other == state
    for kind in ("report", "train", "eye", "records", "relay", "move"):
        box = in_state(state)
        assert box.ask(0, kind) is None and seen(box) == before


def whys(box: HeadState) -> tuple[int, int]:
    return box.report()["dark_why"], box.report()["lamps_why"]


def test_why_a_lamp_is_dark():
    """Each row of the contract's second table of reasons, from a box whose two reasons were 0."""
    said = {when: (eye, lamps) for when, eye, lamps in table("When", "`dark_why`")}
    seen_rows = set()

    def says(when: str, box: HeadState, before: tuple[int, int] = (0, 0), released: bool = True) -> None:
        eye, lamps = said[when]
        expect = [before[k] if cell == "stays" else (0 if released else 8) if cell == "0, or 8" else int(cell) for k, cell in enumerate((eye, lamps))]
        assert whys(box) == tuple(expect), when
        seen_rows.add(when)

    says("the box starts", HeadState())
    by_close = "a confirmation ends by a close, or an open session is closed"
    by_asking = "a confirmation ends by `dark`, `lamp` 0, `behavior_lamps` 0, a change of state, a refusal but 7, or `load_begin`"
    for state in ("EMPTY", "FIXED", "FREE", "LOST"):
        box = in_state(state)
        taken(box, 0, "session_close", session=0)
        says(by_close, box)
    for state in ("SETUP", "EMPTY", "FIXED", "FREED", "KEPT-FIXED", "KEPT-FREE"):
        box = in_state(state)
        box.tick(60_000)
        silent = "a confirmation ends by 60 s of silence, or by `dark` with `silence` 1"
        says(silent, box)
        box = in_state(state)
        taken(box, 0, "dark", silence=1)
        says(silent, box)
        box = in_state(state)
        taken(box, 0, "dark")
        says(by_asking, box)
        box = in_state(state)
        assert box.ask(0, "session_resume", confirm=NEW, **FIXED | {"head": 3}) == "out_of_range"
        says(by_asking, box)
        if state in ("FIXED", "KEPT-FIXED"):
            for out, fields in (("lamp", {"mv": 0}), ("behavior_lamps", NO_LAMPS)):
                box = in_state(state)
                taken(box, 0, out, **fields)
                says(by_asking, box)
        box = in_state(state)
        assert box.ask(0, "session_confirm", session=OTHER, head=2, confirm=NEW) == "another_session"
        says("a confirmation ends by a refusal 7", box)
    for state in ("SETUP", "EMPTY"):
        box = in_state(state)
        for now in range(0, 1_800_001, 50_000):
            box.ask(now, "lamp_alive", confirm=LAST)
        says("a confirmation ends by its 30 minutes", box)
        box = in_state(state)
        taken(box, 0, "load_begin")
        says(by_asking, box)
    box = HeadState()
    taken(box, 0, "head_fixed", confirm=NEW)
    says("SETUP begins", box, (1, 1))
    taken(box, 0, "lamp", mv=100)
    says("`lamp` sets a level", box, (0, 1))
    taken(box, 0, "lamp", mv=0)
    says("`lamp` 0 puts the eye lamp out, in SETUP and EMPTY", box, (0, 1))
    taken(box, 0, "lamp", mv=100)
    says("`lamp` sets a level", box, (0, 1))
    taken(box, 0, "no_animal", confirm=NEWER)
    says("EMPTY begins", box)
    taken(box, 0, "behavior_lamps", **FLASH)
    says("`behavior_lamps` sets a mode", box)
    taken(box, 0, "behavior_lamps", **NO_LAMPS)
    says("`behavior_lamps` 0 puts the behavior lamps out, in EMPTY", box)
    taken(box, 0, "behavior_lamps", **FLASH)
    says("`behavior_lamps` sets a mode", box)
    for released in (True, False):
        for state, when in (("FIXED", "FIXED begins"), ("FREE", "FREE or FREED begins"), ("FREED", "FREE or FREED begins")):
            says(when, in_state(state, BOTH if released else None), released=released)
            says("BACK or BACK-FREE begins", in_state("BACK" + "-FREE" * (state == "FREE"), BOTH if released else None), released=released)
    for state, kind in (("NONE", "head_fixed"), ("SETUP", "no_animal")):
        box = in_state(state)
        box.memory.flash = "full"
        assert box.ask(0, kind, confirm=NEW) == "not_kept"
        says("a note could not be written for a confirmation that was to light, or the starts cannot be counted", box)
    assert seen_rows == set(said)
    assert [int(n) for n, _ in table("Number")] == list(range(10))


#: Each as often as it is asked for: what Call 4 names, with what puts out and what keeps lit.
TWICE = [
    ("SETUP", "head_fixed", {"confirm": NEW}), ("NONE", "head_fixed", {"confirm": NEW}), ("NONE", "no_animal", {"confirm": NEW}),
    ("EMPTY", "behavior_lamps", STEADY), ("SETUP", "lamp", {"mv": 1234}), ("EMPTY", "lamp", {"mv": 1234}), ("SETUP", "lamp", {"mv": 0}),
    ("FIXED", "lamp", {"mv": 1500}), ("FREE", "behavior_lamps", FLASH),
    ("NONE", "session_open", {"confirm": NEW} | FIXED), ("SETUP", "session_open", {"confirm": NEW} | FREE),
    ("KEPT-FIXED", "session_resume", {"confirm": LAST} | FIXED), ("KEPT-FREE", "session_resume", {"confirm": LAST} | FREE),
    ("KEPT-FIXED", "session_confirm", {"session": OURS, "head": 2, "confirm": NEW + AFTER}), ("KEPT-FIXED", "dark", {}),
    ("LOST", "session_confirm", {"session": OURS, "head": 2, "confirm": NEW}),
    ("LOST", "session_confirm", {"session": OURS, "head": 1, "confirm": NEW}),
    ("CUT", "behavior_return", {"session": OURS, "number": NEW + AFTER}), ("CUT-FREE", "behavior_return", {"session": OURS, "number": NEW + AFTER}),
    ("FIXED", "session_close", {"session": OURS}), ("FIXED", "dark", {}),
]  # fmt: skip


@pytest.mark.parametrize(("state", "kind", "fields"), TWICE)
def test_every_request_twice_is_the_same_as_once(state, kind, fields):
    box = in_state(state)
    taken(box, 10, kind, **fields)
    once = seen(box)
    taken(box, 900, kind, **fields)
    after = seen(box)
    assert {**dict(after[0]), "setup_left_s": 0} == {**dict(once[0]), "setup_left_s": 0}
    assert after[1:] == once[1:], "neither a level, nor the 60 s, nor the 30 minutes"


@pytest.mark.parametrize("state", [s for s in STATES if TABLE["lamp_alive, the last"][s] != "6 ="])
def test_only_lamp_alive_moves_the_60_s(state):
    """Every request that leaves the confirmation in force, ten times a second: dark at 60 s all the same."""
    every = [EVENTS[event](state) for event in EVENTS if not event.startswith("lamp_alive, the last")]
    every += [(kind, {}) for kind in ("report", "train", "eye", "records", "relay", "move")]
    kept = 0
    for kind, fields in every:
        box = in_state(state)
        box.ask(100, kind, **fields)
        if box.confirm != last(state):
            continue
        kept += 1
        for now in range(200, 60_000, 100):
            box.ask(now, kind, **fields)
        assert box.confirm == last(state)
        box.tick(60_000)
        assert is_dark(box) and not box.confirm, kind
    assert kept > 12
    box = in_state(state)
    taken(box, 59_999, "lamp_alive", confirm=last(state))
    box.tick(119_998)
    assert box.confirm == last(state)
    assert box.ask(119_999, "lamp_alive", confirm=last(state)) == "not_confirmed", "it came as the 60 s were over"
    assert is_dark(box)


@pytest.mark.parametrize(
    ("state", "kind", "fields"),
    [
        ("NONE", "head_fixed", {}), ("NONE", "no_animal", {}), ("SETUP", "session_open", FIXED),
        ("LOST", "session_confirm", {"session": OURS, "head": 2}), ("KEPT-FREE", "session_confirm", {"session": OURS, "head": 1}),
    ],
)  # fmt: skip
def test_the_60_s_begin_when_a_confirmation_comes_into_force(state, kind, fields):
    box = in_state(state)
    taken(box, 40_000, kind, confirm=new(state), **fields)
    box.tick(99_999)
    assert box.confirm == new(state)
    box.tick(100_000)
    assert not box.confirm and is_dark(box) and whys(box) == (3, 3)


def test_a_confirmation_of_one_kind_is_no_other():
    """In force and ended, in every request that takes one of another kind: refused, and dark."""
    takes = {
        "SETUP": ("no_animal", "session_open", "session_resume", "session_confirm"),
        "EMPTY": ("head_fixed", "session_open", "session_resume", "session_confirm"),
        "FREE": ("session_open", "session_resume", "session_confirm", "head_fixed", "no_animal"),
        "FIXED": ("session_open", "session_resume", "session_confirm", "head_fixed", "no_animal"),
    }
    for state, kinds in takes.items():
        other_head = FIXED if state == "FREE" else FREE
        for kind, ended in itertools.product(kinds, (False, True)):
            for how in (other_head, FIXED, FREE):
                box = in_state(state)
                if ended:
                    taken(box, 0, "session_close" if box.session else "dark", **({"session": 0} if box.session else {}))
                if not ended and box.session and kind in ("session_open", "session_resume", "session_confirm") and how is not other_head:
                    continue  # its own kind
                fields = {"confirm": LAST}
                if kind == "session_confirm":
                    fields |= {"session": OURS, "head": how["head"]}
                elif kind in ("session_open", "session_resume"):
                    fields |= how
                in_session, before = bool(box.session), seen(box)
                assert box.ask(0, kind, **fields) != "ok", (state, kind, ended)
                if in_session and kind in ("session_open", "head_fixed", "no_animal"):
                    assert seen(box) == before
                else:
                    assert is_dark(box) and not box.confirm


def test_a_spent_confirmation_is_never_taken_again():
    ends = {
        "dark": {}, "session_close": {"session": 0}, "load_begin": {}, "session_open": {"confirm": 0} | FIXED,
        "session_resume": {"confirm": 0} | FIXED, "head_fixed": {"confirm": 0}, "tick": {},
    }  # fmt: skip
    for state, (end, fields) in itertools.product(("SETUP", "EMPTY"), ends.items()):
        for kind, more in (("head_fixed", {}), ("no_animal", {}), ("session_open", FIXED), ("session_open", FREE), ("session_resume", FIXED)):
            box = in_state(state)
            box.tick(60_000) if end == "tick" else box.ask(0, end, **fields)
            assert is_dark(box) and LAST in box.spent, end
            status = box.ask(60_000, kind, confirm=LAST, **more)
            assert status == ("another_session" if kind == "session_resume" else "not_confirmed"), (state, end, kind)
            assert is_dark(box)


def test_the_last_64_that_ended_are_known():
    box = HeadState()
    for n in range(1, 66):
        taken(box, 0, "head_fixed", confirm=of(n))
    taken(box, 0, "dark")
    assert box.spent == [of(n) for n in range(2, 66)]
    assert box.ask(0, "head_fixed", confirm=of(2)) == "not_confirmed"
    assert box.spent == [of(n) for n in range(2, 66)], "one that is there keeps its place"
    taken(box, 0, "head_fixed", confirm=of(100))
    assert box.ask(0, "session_resume", confirm=of(200), **FIXED) == "another_session"
    assert box.spent[-2:] == [of(100), of(200)], "the one in force first, then the one carried"
    known = box.spent
    box.restart(eyebox.WATCHDOG)
    assert box.spent == known and len(known) == 64, "over a restart too"


def test_a_refused_open_ends_what_it_carried():
    for how in (FREE, FIXED):
        box = in_state("EMPTY")
        for _ in range(3):
            assert box.ask(0, "session_open", confirm=NEW, **how) == "not_confirmed"
            assert is_dark(box) and name_of(box) == "NONE"
        lit = in_state("FIXED")
        before = seen(lit)
        for _ in range(3):
            assert lit.ask(0, "session_open", confirm=NEW, **how | {"session": OTHER}) == "session_open"
            assert seen(lit) == before and not is_dark(lit)
        taken(lit, 0, "session_close", session=OURS)
        assert lit.ask(0, "session_open", confirm=NEW, **how) == "not_confirmed", "refused with 1, it has ended all the same"


@pytest.mark.parametrize(
    ("kind", "fields"),
    [("head_fixed", {}), ("no_animal", {}), ("session_open", FIXED | {"session": OTHER}), ("session_open", FIXED | {"lamp_mv": 9})],
)
def test_a_refusal_1_that_carries_the_one_in_force_or_the_one_that_waits_ends_nothing(kind, fields):
    for state in ("FIXED", "KEPT-FIXED"):
        box = in_state(state)
        before = seen(box)
        assert box.ask(0, kind, confirm=LAST, **fields) == "session_open"
        assert seen(box) == before and LAST not in box.spent
        taken(box, 0, "session_resume", confirm=LAST, **FIXED)
        taken(box, 0, "lamp_alive", confirm=LAST)


def test_a_refused_request_ends_the_number_it_carried():
    for state, kind, fields in (
        ("LOST", "session_confirm", {"session": OTHER, "head": 2}),
        ("LOST", "session_confirm", {"session": OURS, "head": 3}),
        ("KEPT-FIXED", "session_confirm", {"session": OURS, "head": 0}),
    ):
        box = in_state(state)
        assert box.ask(0, kind, confirm=new(state), **fields) != "ok"
        right = {"session": OURS, "head": 2}
        assert box.ask(0, kind, confirm=new(state), **right) == "not_confirmed", kind
        taken(box, 0, kind, confirm=new(state) + 1, **right)


def test_open_alone_confirms_and_lights():
    for state in ("NONE", "SETUP"):
        box = opened(in_state(state), 5, NEW)
        assert box.outputs() == {"level_mv": 1500, "eye_lamp_supply": True, "flash": (70, 1050), "steady": False, "behavior_supply": True}
        assert whys(box) == (0, 0) and box.report()["setup_left_s"] == 0
        box = opened(in_state(state), 5, NEW, FREE | STEADY)
        assert box.outputs() == {"level_mv": 0, "eye_lamp_supply": False, "flash": None, "steady": True, "behavior_supply": True}


def test_a_setups_confirmation_opens_no_session():
    for how in (FIXED, FREE):
        box = in_state("SETUP")
        assert box.ask(0, "session_open", confirm=LAST, **how) == "not_confirmed"
        assert is_dark(box) and name_of(box) == "NONE"


@pytest.mark.parametrize("wrong", OUT_OF_RANGE, ids=str)
def test_a_refused_open_darkens_a_setup(wrong):
    box = in_state("SETUP")
    assert box.ask(0, "session_open", confirm=NEW, **FIXED | wrong) == "out_of_range"
    assert is_dark(box) and name_of(box) == "NONE"
    assert box.ask(0, "session_open", confirm=NEW, **FIXED) == "not_confirmed"
    kept = in_state("KEPT-FIXED")
    assert kept.ask(0, "session_resume", confirm=LAST, **FIXED | wrong) == "out_of_range" and is_dark(kept)
    assert kept.ask(0, "session_resume", confirm=LAST, **FIXED) == "not_confirmed" and is_dark(kept)


def test_the_highest_that_is_allowed_is_taken():
    box = opened(HeadState(BOTH), how=FIXED | {"lamp_mv": 5000, "flash_delay_us": 500, "flash_us": 1050})
    assert box.outputs()["level_mv"] == 5000 and box.outputs()["flash"] == (500, 1050)
    for lamps in (0, 2):
        opened(HeadState(BOTH), how=FIXED | {"lamps": lamps, "flash_us": 0})


def test_free_in_a_session_is_dark_then_confirmed():
    box = in_state("FIXED")
    taken(box, 1, "dark")
    assert is_dark(box) and name_of(box) == "LOST"
    taken(box, 2, "session_confirm", session=OURS, head=1, confirm=NEW)
    assert box.outputs()["level_mv"] == 0 and not box.outputs()["eye_lamp_supply"] and box.outputs()["flash"] == (70, 1050)
    for mv in (1, 1500, 5000):
        assert box.ask(3, "lamp", mv=mv) == "session_open"
    assert box.ask(3, "lamp_alive", confirm=LAST) == "not_confirmed"
    taken(box, 4, "dark")
    taken(box, 5, "session_confirm", session=OURS, head=2, confirm=NEWER)
    assert box.outputs()["level_mv"] == 1500, "the session's own level, and no other"


def test_after_a_box_restart_the_session_is_what_it_was_opened_as():
    for state, then in (("KEPT-FREED", "FIXED"), ("KEPT-FREE", "LOST-FREE")):
        box = in_state(state)
        taken(box, 0, "session_resume", confirm=LAST, **FREE)
        assert not is_dark(box) and box.outputs()["level_mv"] == 0
        taken(box, 0, "dark")
        assert (box.ask(0, "session_confirm", session=OURS, head=2, confirm=new(state)) == "ok") == (then == "FIXED")
        assert name_of(box) == then


def test_a_resume_lights_only_what_the_note_says_in_every_number():
    for state in ("KEPT-FIXED", "KEPT-FREED", "KEPT-FREE"):
        right = golden.the_same_resume(state)
        for field, value in ((f, v + d) for f, v in right.items() for d in (-1, 1)):
            if value < 0:
                continue
            box = in_state(state)
            assert box.ask(0, "session_resume", **right | {field: value}) != "ok", field
            assert is_dark(box) and not box.waits
            assert box.ask(0, "session_resume", **right) == "not_confirmed", "one wrong resume, and the right has gone"
            box.restart(eyebox.WATCHDOG)
            assert box.ask(0, "session_resume", **right) == "not_confirmed" and is_dark(box)


def test_a_resume_gives_a_fresh_60_s_only_after_a_restart():
    box = in_state("FIXED")
    taken(box, 50_000, "session_resume", confirm=LAST, **FIXED)
    box.tick(59_999)
    assert not is_dark(box)
    box.restart(eyebox.WATCHDOG)
    taken(box, 60_000, "session_resume", confirm=LAST, **FIXED)
    taken(box, 90_000, "session_resume", confirm=LAST, **FIXED)
    box.tick(119_999)
    assert not is_dark(box)
    box.tick(120_000)
    assert is_dark(box)


@pytest.mark.parametrize("wrong", [{"lamp_mv": 1499}, {"lamps": 2}, {"flash_us": 1049}, {"flash_delay_us": 71}, {"head": 1, "lamp_mv": 0}], ids=str)
def test_a_resume_with_another_number_is_refused_and_dark(wrong):
    box = in_state("FIXED")
    assert box.ask(0, "session_resume", confirm=LAST, **FIXED | wrong) == "not_confirmed"
    assert is_dark(box) and name_of(box) == "LOST" and LAST in box.spent


def test_what_was_put_out_in_a_session_stays_out():
    for state, (kind, fields) in itertools.product(("FIXED", "KEPT-FIXED"), (("lamp", {"mv": 0}), ("behavior_lamps", NO_LAMPS | {"flash_us": 9999}))):
        for again in (False, True):
            box = in_state(state)
            taken(box, 0, kind, **fields)
            assert is_dark(box) and name_of(box) == "LOST"
            if again:
                box.restart(eyebox.WATCHDOG)
            assert box.ask(0, "session_open", confirm=LAST, **FIXED) == "session_open"
            assert box.ask(0, "session_resume", confirm=LAST, **FIXED) == "not_confirmed"
            assert box.ask(0, "session_confirm", session=OURS, head=2, confirm=LAST) == "not_confirmed"
            assert box.ask(0, "lamp", mv=1500) == box.ask(0, "behavior_lamps", **FLASH) == "session_open"
            assert is_dark(box)
            taken(box, 0, "session_confirm", session=OURS, head=2, confirm=of(2002, box.boot_count))
            assert box.report()["lamp_mv"] == 1500 and box.report()["lamps"] == 1


def test_what_has_nothing_to_put_out_ends_nothing():
    for release, how, kind, fields in (
        (BOTH, FIXED | {"lamp_mv": 0}, "lamp", {"mv": 0}), (BOTH, FREE, "lamp", {"mv": 0}),
        (BOTH, FIXED | NO_LAMPS, "behavior_lamps", NO_LAMPS),
    ):  # fmt: skip
        box = opened(HeadState(release, Memory()), how=how)
        taken(box, 0, kind, **fields)
        assert box.confirm == LAST
        box.restart(eyebox.WATCHDOG)
        taken(box, 0, kind, **fields)
        taken(box, 0, "session_resume", confirm=LAST, **how)


def test_without_a_release_the_behavior_lamps_are_dark_but_in_no_animal():
    for state in ("FIXED", "FREED", "FREE"):
        box = in_state(state, None)
        assert box.report()["released"] == box.report()["lamps"] == 0 and box.report()["lamps_why"] == 8
        assert not box.outputs()["behavior_supply"]
    assert in_state("FIXED", None).outputs()["level_mv"] == 1500, "the eye lamp's is not touched by it"
    box = in_state("EMPTY", None)
    assert box.outputs()["flash"] == (70, 1050) and box.report()["lamps_why"] == 0
    taken(box, 0, "behavior_lamps", **STEADY)
    assert box.outputs()["steady"]


@pytest.mark.parametrize(
    ("release", "how", "why"),
    [
        (Release(1), FLASH, 0), (Release(1), STEADY, 8), (Release(2), FLASH, 8), (Release(2), STEADY, 0), (Release(3), STEADY, 0),
        (Release(1, 1000), FLASH, 8), (Release(1, 1000), FLASH | {"flash_us": 1000}, 0), (Release(3, 1000), STEADY, 0), (None, NO_LAMPS, 0),
        (Release(3), NO_LAMPS, 0),
    ],
)  # fmt: skip
def test_a_longer_flash_or_a_mode_not_released_is_dark(release, how, why):
    box = opened(HeadState(release), how=FREE | how)
    assert box.report()["lamps_why"] == why
    assert box.report()["lamps"] == (0 if why else how["lamps"])
    assert box.report()["released"] == (release.modes if release else 0)


def test_a_close_that_names_another_session_changes_nothing():
    for state in ("FIXED", "FREED", "FREE", "LOST"):
        box = in_state(state)
        before = seen(box)
        assert box.ask(0, "session_close", session=OTHER) == "another_session"
        assert seen(box) == before


def test_a_close_for_0_or_with_none_open_is_done():
    for state in STATES:
        box = in_state(state)
        taken(box, 0, "session_close", session=0)
        assert is_dark(box) and name_of(box) == "NONE"
        taken(box, 0, "session_close", session=OTHER)
        assert is_dark(box) and name_of(box) == "NONE"


def test_a_late_close_after_the_next_open():
    box = in_state("FIXED")
    taken(box, 0, "session_close", session=OURS)
    opened(box, 1, NEW, FIXED | {"session": OTHER})
    before = seen(box)
    assert box.ask(1, "session_close", session=OURS) == "another_session"
    assert seen(box) == before and box.outputs()["level_mv"] == 1500


def test_a_session_outlives_the_30_minutes_of_the_setup_before_it():
    box = in_state("SETUP")
    opened(box, 59_000, NEW)
    for now in range(59_000, 4_000_000, 30_000):
        taken(box, now, "lamp_alive", confirm=NEW)
    assert not is_dark(box)


def test_what_is_left_of_a_setup_and_which_end_came_first():
    box = in_state("SETUP")
    for now, left in ((0, 1800), (1, 1800), (999, 1800), (1000, 1799), (59_999, 1741)):
        box.tick(now)
        assert box.report()["setup_left_s"] == left
    for last_alive, why in ((1_740_000, 3), (1_740_001, 4), (1_739_999, 3)):
        box = in_state("SETUP")
        for now in (*range(0, 1_739_000, 50_000), last_alive):
            taken(box, now, "lamp_alive", confirm=LAST)
        box.tick(5_000_000)
        assert whys(box) == (why, why) and box.report()["setup_left_s"] == 0


def test_the_clock_never_goes_back_and_an_unknown_request_is_an_error():
    box = in_state("SETUP")
    box.tick(10)
    with pytest.raises(ValueError):
        box.tick(9)
    with pytest.raises(ValueError):
        box.ask(10, "light")


def test_a_lamp_is_lit_only_under_the_right_confirmation_in_100_000_steps():
    """Any request with any value in any order: what must hold whatever the table says."""
    rng, steps = random.Random(20261225), 0
    lit = {"eye": 0, "lamps": 0, "back": 0}
    while steps < 100_000:
        release = rng.choice((None, BOTH, Release(1, 1000)))
        box, now, given, back = HeadState(release), 0, {}, set()
        for _ in range(100):
            steps += 1
            now += rng.choice((0, 0, 10, 1000, 30_000, 60_000))
            kind = rng.choice([k for k in KINDS if k not in ("batch",)])
            may_return = box.returns and not box.confirm and not box.waits and rng.random() < 0.5
            if may_return:  # else it is hardly ever asked when it can be done
                kind, now = "behavior_return", box.now
            how = {
                "session": rng.choice((0, 5, 6)), "head": rng.choice((1, 2, 2, 3)), "lamp_mv": rng.choice((0, 0, 700, 5001)),
                "lamps": rng.randrange(4), "flash_delay_us": 70, "flash_us": rng.choice((1000, 1050, 1051)),
            }  # fmt: skip
            made_in = rng.choice((box.boot_count, box.boot_count, box.boot_count, START, box.boot_count + 1, 0))
            confirm = of(rng.randrange(12), made_in) if rng.random() < 0.8 else rng.getrandbits(64)  # few, so that they come again
            if may_return:
                how["session"], confirm = box.session.session, of(100 + steps, box.boot_count)
            pool = how | {"confirm": confirm, "number": confirm, "mv": rng.choice((0, 700, 800, 5001)), "silence": rng.randrange(3)}
            fields = {name: pool[name] for name, _ in REQUESTS[kind][1] if name in pool}
            before, waited = box.confirm, box.waits
            status = box.ask(now, kind, **fields)
            out, said = box.outputs(), box.report()
            if status == "ok" and box.confirm and box.confirm != before:
                assert box.confirm == confirm not in given.get("ended", set()) and confirm != 0
                assert confirm >> 32 == box.boot_count or (kind == "session_resume" and waited and confirm == waited[1])
            if kind == "behavior_return" and status == "ok":
                back.add(box.confirm)
                lit["back"] += out["behavior_supply"]
            if before and box.confirm != before:
                given.setdefault("ended", set()).add(before)
            if waited and not box.waits and box.confirm != waited[1]:
                given.setdefault("ended", set()).add(waited[1])
            if out["eye_lamp_supply"]:
                lit["eye"] += 1
                assert box.confirm and box.confirm not in back and said["head"] in (2, 3) and 0 < out["level_mv"] <= 5000
            if out["behavior_supply"]:
                lit["lamps"] += 1
                assert box.confirm and (said["head"] == 3 or (said["session"] and release))
                assert not (out["steady"] and out["flash"])
                assert said["head"] == 3 or not out["flash"] or out["flash"][1] <= release.longest_flash_us
            if kind in ("dark", "session_close") and status == "ok":
                assert is_dark(box)
            assert not (said["head"] == 3 and said["session"])
            if rng.random() < (0.3 if out["behavior_supply"] and said["session"] else 0.03):
                box.restart(rng.choice((eyebox.WATCHDOG, eyebox.POWER_ON)))
                assert is_dark(box) and not box.confirm
    assert lit["eye"] > 300 and lit["lamps"] > 200 and lit["back"] > 5, "too seldom lit to show anything"


# The note, the flash and the traces ---------------------------------------------------------------------------------------------------


@pytest.mark.parametrize("trace", TRACES, ids=lambda trace: trace["name"])
def test_the_traces_are_played_as_they_are_written(trace):
    box = golden.box_of(trace)
    for step in trace["steps"]:
        assert golden.play(box, step) == step


def test_the_traces_show_every_output_and_no_light_at_a_note():
    steps = [step for trace in TRACES for step in trace["steps"]]
    notes = [note for step in steps for note in step.get("notes", [])]
    assert len(notes) > 500 and all(note["out"] == [0] * len(golden.OUT) for note in notes)
    assert any(note.get("zeros") for note in notes)
    for step in steps:
        out, then = dict(zip(golden.OUT, step["out"], strict=True)), dict(zip(golden.THEN, step["then"], strict=True))
        assert out["level_mv"] == then["lamp_mv"] <= 5000 and out["eye_lamp_supply"] == (then["lamp_mv"] > 0)
        assert (out["flash_us"] > 0, out["steady"], out["behavior_supply"]) == (then["lamps"] == 1, then["lamps"] == 2, then["lamps"] > 0)
        assert out["flash_us"] <= 1050 and out["flash_delay_us"] <= 500
    assert {step["out"][0] for step in steps} >= {0, 900, 901, 1500, 5000} and {step["out"][2] for step in steps} >= {0, 70, 500}
    assert {step["then"][-2] for step in steps} >= {0, START, START + 1, START + 2, eyebox.COUNT_MAX}


def test_every_cell_of_the_table_has_a_trace_that_says_the_same():
    """Read against the document alone: the statuses and the states in the golden file are the table's."""
    found = {trace["name"]: trace for trace in TRACES if trace["name"].startswith("table: ")}
    assert len(found) == (len(TABLE) - 1) * len(STATES)
    head_of = {row[0].partition(":")[0]: (int(row[1]), OURS if row[2] == "open" else 0) for row in table("State")}
    for event, state in itertools.product(TABLE, STATES):
        if event == "any other request":
            continue
        steps = found[f"table: {event}: {state}"]["steps"]
        status, _, then = TABLE[event][state].partition(" ")
        assert status == ("–" if "status" not in steps[-1] else str(STATUS[steps[-1]["status"]])), (event, state)
        head, session = head_of[then if then in STATES else state]
        opened_other = event.startswith("session_open") and status == "0" and state in ("NONE", "SETUP")
        assert steps[-1]["then"][:2] == [head, OTHER if opened_other else session], (event, state)


def is_kept(box: HeadState) -> tuple:
    """What the note would give after a restart: the session, what waits, and the numbers that ended."""
    memory = copy.deepcopy(box.memory)
    memory.watch, memory.flash = lambda note: None, "good"
    again = HeadState(None, copy.deepcopy(memory))
    again.memory = memory
    again.restart(eyebox.WATCHDOG)
    return again.session, again.waits, again.spent, again.returns


@pytest.mark.parametrize("state", STATES)
@pytest.mark.parametrize("event", EVENTS)
def test_an_answer_means_that_the_note_says_so_too(state, event):
    box = in_state(state)
    kind, fields = EVENTS[event](state)
    if box.ask(500, kind, **fields) == "session_open":
        return  # refused beside a lamp that may be lit: test_a_refusal_1_neither_writes_nor_wipes
    session, waits, ended, returns = is_kept(box)
    assert session == box.session
    confirmed = box.session and box.head
    assert waits == ((box.head, box.confirm) if confirmed else box.waits) and returns == box.returns
    assert set(ended) == {*box.spent, *([box.confirm] if box.confirm and not confirmed else [])}


def watched(box: HeadState) -> list[tuple]:
    """Every note from here on, None for the zeros, with whether all was dark at that moment."""
    seen_by: list[tuple] = []
    box.memory.watch = lambda note: seen_by.append((note, is_dark(box)))
    return seen_by


@pytest.mark.parametrize("state", STATES)
@pytest.mark.parametrize("event", [*EVENTS, SILENT])
def test_dark_first_then_the_note_then_light(state, event):
    box = in_state(state)
    writes = watched(box)
    kind, fields = EVENTS[event](state) if event in EVENTS else (None, {})
    status = box.ask(500, kind, **fields) if kind else box.tick(60_000)
    assert all(dark for _, dark in writes), "dark before the first byte"
    assert len(writes) <= 1, "one change, one note"
    if kind == "lamp_alive" or status == "session_open" or (TABLE[event][state].endswith("=") and status == "ok"):
        assert not writes
    if kind == "session_resume" and status == "ok" and state.startswith("KEPT"):
        ((note, _),) = writes
        assert note.start == box.boot_count == START + 1 and note.right == (box.head, LAST), "a note of this start, before a resume lights"


@pytest.mark.parametrize("cut", ["before", "half", "after"])
@pytest.mark.parametrize("state", STATES)
def test_a_cut_of_power_at_any_point_of_a_write_is_dark_and_brings_back_no_more_than_a_whole_note(state, cut):
    happened = 0
    for event in EVENTS:
        kind, fields = EVENTS[event](state)
        done = in_state(state)
        done.ask(500, kind, **fields)
        old, new = is_kept(in_state(state)), is_kept(done)
        box = in_state(state)
        box.memory.cut = cut
        try:
            box.ask(500, kind, **fields)
            continue
        except PowerCut:
            happened += 1
        assert is_dark(box), "dark before the first byte"
        assert is_kept(box) == {"before": old, "half": (None, None, [], False), "after": new}[cut]
        box.restart(eyebox.POWER_ON)
        assert is_dark(box) and not box.waits
        assert box.session == {"before": old, "half": (None,), "after": new}[cut][0]
        assert box.report()["faults"] == (0x8000 if cut == "half" else 0)
        box.ask(600, "session_resume", **golden.the_same_resume(state))
        assert is_dark(box), "the power was lost: only a person lights the eye lamp again"
        box = in_state(state)
        box.memory.cut = cut
        with pytest.raises(PowerCut):
            box.ask(500, kind, **fields)
        box.restart(eyebox.POWER_ON)
        may = {"before": old, "half": (None, None, [], False), "after": new}[cut][3]
        status = box.ask(600, "behavior_return", session=OURS if box.session is None else box.session.session, number=of(9, box.boot_count))
        assert (status == "ok") == may == bool(box.lamps[0]) and not box.level_mv, "the behavior lamps by what the newest note says"
    assert happened > 5


@pytest.mark.parametrize("flash", ["full", "dead"])
@pytest.mark.parametrize("state", STATES)
@pytest.mark.parametrize("event", EVENTS)
def test_a_flash_that_fails_lights_nothing_new(event, state, flash):
    status = TABLE[event][state].partition(" ")[0]
    kind, fields = EVENTS[event](state)
    good = in_state(state)
    needed = watched(good)
    good.ask(500, kind, **fields)
    box = in_state(state)
    box.memory.flash = flash
    answer = STATUS[box.ask(500, kind, **fields)]
    if not needed:
        assert str(answer) == status and seen(box)[1:] == seen(good)[1:], "no note was needed"
        assert box.report()["faults"] & 0x8000 == 0
        return
    if status == "0" and kind in ("head_fixed", "no_animal", "session_open", "session_confirm", "session_resume", "behavior_return"):
        assert answer == 8 and is_dark(box) and not box.confirm and not box.returns and fields.get("confirm", fields.get("number")) in box.spent and whys(box) == (9, 9)
        lost = "LOST" if state in ("LOST", "KEPT-FIXED", "KEPT-FREED", "CUT", "BACK") else "LOST-FREE"
        assert name_of(box) == (lost if kind in ("session_confirm", "session_resume", "behavior_return") else "NONE"), "a session that was not opened is not open"
    elif status == "0":
        assert is_dark(box) and answer == (0 if flash == "full" else 8)
    else:
        assert str(answer) == status and is_dark(box)
    assert box.report()["faults"] == (0x18000 if flash == "full" else 0x8000)
    if flash == "full":
        assert is_kept(box) == (None, None, [], False), "nothing is left that a restart could light"
    box.memory.flash = "good"
    taken(box, 600, "session_close", session=0)
    assert box.report()["faults"] == 0 and is_kept(box)[:2] == (None, None)


@pytest.mark.parametrize("flash", ["good", "full", "dead"])
@pytest.mark.parametrize("state", ["FIXED", "FREED", "FREE", "LOST", "KEPT-FIXED"])
def test_a_refusal_1_neither_writes_nor_wipes(state, flash):
    for kind, fields in (("head_fixed", {}), ("no_animal", {}), ("session_open", FIXED | {"session": OTHER}), ("session_open", FREE | {"lamp_mv": 9})):
        box = in_state(state)
        before, kept, writes = seen(box), is_kept(box), watched(box)
        box.memory.flash = flash
        assert box.ask(1, kind, confirm=new(state), **fields) == "session_open"
        assert not writes and seen(box)[1:] == before[1:] and is_kept(box) == kept and box.report()["faults"] & 0x8000 == 0
        assert new(state) in box.spent, "it has ended all the same, until the next start, which takes no number of this one"


def test_after_zeros_and_a_restart_something_was_there():
    box = in_state("FIXED")
    box.memory.flash = "full"
    taken(box, 1, "dark")
    box.memory.flash = "good"
    for _ in range(2):
        box.restart(eyebox.WATCHDOG)
        assert box.report()["faults"] == 0x8000 and name_of(box) == "NONE" and is_kept(box) == (None, None, [], False)
    taken(box, 2, "head_fixed", confirm=of(2002, box.boot_count))
    assert box.report()["faults"] == 0
    assert HeadState().report()["faults"] == 0, "nothing was ever there"


def test_little_room_is_not_a_fault_of_the_note():
    box = in_state("SETUP")
    for flash, faults in (("nearly full", 0x10000), ("good", 0)):
        box.memory.flash = flash
        opened(box, 0, of(7, START))
        assert box.report()["faults"] == faults and not is_dark(box)
        taken(box, 0, "session_close", session=0)
        break
    box.memory.flash = "dead"
    assert box.ask(0, "head_fixed", confirm=NEW) == "not_kept" and box.report()["faults"] == 0x8000


# The count of the starts ---------------------------------------------------------------------------------------------------------------


@pytest.mark.parametrize("state", STATES)
def test_a_new_number_is_taken_only_if_it_was_made_for_this_start(state):
    takes = [event for event in EVENTS if TABLE[event][state][0] == "0" and EVENTS[event](state)[1].get("confirm") == new(state)]
    assert (len(takes) > 0) == (state not in ("FIXED", "FREED", "FREE"))
    for event, start in itertools.product(takes, (0, 1, START - 1, START, START + 1, START + 2, eyebox.COUNT_MAX)):
        box = in_state(state)
        kind, fields = EVENTS[event](state)
        status = box.ask(0, kind, **fields | {"confirm": of(9, start)})
        assert (status == "ok") == (start == box.boot_count) and status in ("ok", "not_confirmed"), (event, start)
        assert status == "ok" or is_dark(box)


def test_a_number_from_before_a_restart_is_refused_whatever_became_of_the_note():
    for state, note in itertools.product(STATES, ("as it was", "missing", "damaged", "half written", "another version", "another length")):
        for kind, more in (("head_fixed", {}), ("no_animal", {}), ("session_open", FIXED), ("session_confirm", {"session": OURS, "head": 2}), ("session_resume", FIXED)):
            for number in (golden.FIRST, LAST, NEW, FOREIGN):
                box = in_state(state)
                box.memory.spoil(note)
                box.restart(eyebox.WATCHDOG)
                waits = box.waits
                if box.ask(0, kind, confirm=number, **more) == "ok":
                    assert kind == "session_resume" and waits == (2, number) and note == "as it was"
                else:
                    assert is_dark(box)


def test_a_count_is_never_said_twice():
    """Any cuts, failures and starts: what the report says goes up, or is 0."""
    for seed in range(500):
        rng, box, last = random.Random(seed), HeadState(), START
        for _ in range(30):
            box.memory.flash = rng.choice(("good", "good", "nearly full", "full", "dead"))
            box.memory.cut = rng.choice((None, None, "before", "half", "after"))
            try:
                box.restart(eyebox.WATCHDOG)
            except PowerCut:
                continue
            now, box.memory.cut = box.report()["boot_count"], None
            assert now == 0 if box.memory.flash in ("full", "dead") else now > last
            last = max(now, last)


@pytest.mark.parametrize("why", ["lost", "at its end", "full", "dead"])
@pytest.mark.parametrize("state", STATES)
def test_without_a_count_nothing_lights(state, why):
    for event in EVENTS:
        box = in_state(state)
        if why == "lost":
            box.memory.starts = None
        elif why == "at its end":
            box.memory.starts = eyebox.COUNT_MAX
        else:
            box.memory.flash = why
        box.restart(eyebox.WATCHDOG)
        assert box.report()["boot_count"] == 0 and is_dark(box)
        kind, fields = EVENTS[event](state)
        for confirm in (fields.get("confirm", 0), of(9, 0), of(9, START + 1), of(9, START + 2)):
            box.ask(0, kind, **fields | ({"confirm": confirm} if "confirm" in fields else {}))
            assert is_dark(box) and not box.confirm, event


def test_the_box_bridges_a_watchdogs_reset_and_nothing_else():
    """The PI, 2026-12-25: "Only after a restart". The document's row, and every number a byte can hold."""
    bridged = {int(number) for number, _, _, answer in table("`reset_cause`", "Means") if answer == "yes"}
    assert bridged == set(eyebox.BRIDGED) == {2}
    for state, cause in itertools.product(("KEPT-FIXED", "KEPT-FREE", "KEPT-FREED"), range(256)):
        box = in_state(state)
        box.restart(cause)
        assert (box.ask(1, "session_resume", **golden.the_same_resume(state)) == "ok") == (cause == 2) != is_dark(box)
        assert box.session, "the session stays open"


def test_after_any_restart_the_behavior_lamps_come_back_alone():
    """The PI, 2026-12-25: "Come back at any time", "Come back in these cases too". Every state, every cause, hours later, and never the eye lamp."""
    lit_before = ("FIXED", "FREED", "FREE", "KEPT-FIXED", "KEPT-FREED", "KEPT-FREE", "CUT", "CUT-FREE", "BACK", "BACK-FREE")
    for state, cause, later in itertools.product(STATES, range(256), (1, 36_000_000)):
        box = in_state(state)
        box.restart(cause)
        box.tick(later)
        assert is_dark(box), "nothing by itself"
        number, comes = of(9, box.boot_count), state in lit_before
        assert (box.ask(later, "behavior_return", session=OURS, number=number) == "ok") == comes == (not is_dark(box)), (state, cause)
        assert not box.level_mv and not box.outputs()["eye_lamp_supply"] and box.report()["head"] == 0
        if comes:
            assert box.outputs()["flash"] == (70, 1050) and whys(box) == (1, 0)
            taken(box, later + 1, "lamp_alive", confirm=number)
            assert box.ask(later + 2, "lamp", mv=1500) == "session_open"
            for kind, fields in (("session_confirm", {"session": OURS, "head": 2}), ("session_resume", FIXED), ("session_confirm", {"session": OURS, "head": 0}),
                                 ("session_resume", FREE | {"head": 0})):  # fmt: skip
                again = copy.deepcopy(box)
                assert again.ask(later + 3, kind, confirm=number, **fields) != "ok" and is_dark(again), "its number confirms nothing"


@pytest.mark.parametrize("out", [("dark", {}), ("lamp", {"mv": 0}), ("behavior_lamps", NO_LAMPS), ("session_close", {"session": OURS})], ids=str)
def test_what_was_put_out_does_not_come_back_after_a_power_cut(out):
    for state, cuts, release in itertools.product(("FIXED", "KEPT-FIXED", "CUT", "BACK"), (1, 2, 3), (BOTH, None)):
        if out[0] == "lamp" and state in ("CUT", "BACK"):
            continue  # the eye lamp is dark there already, and nobody has touched the behavior lamps
        box = in_state(state, release)
        taken(box, 1, out[0], **out[1])
        for _ in range(cuts):
            box.restart(eyebox.POWER_ON)
            assert box.ask(box.now, "behavior_return", session=OURS, number=of(9, box.boot_count)) != "ok" and is_dark(box)


def test_after_our_own_silence_the_behavior_lamps_come_back_alone():
    """The PI, 2026-12-25: "Behavior lamps come back too". By the box's own 60 s or by the tracker's `dark`, and never the eye lamp but by a person."""
    offs = {"dark": {"silence": 0}, "session_close": {"session": OURS}, "behavior_lamps": NO_LAMPS}
    for state, release, hushed in itertools.product(("FIXED", "FREED", "FREE", "KEPT-FIXED", "BACK", "CUT"), (BOTH, None), (True, False)):
        box = in_state(state, release)
        taken(box, 1, "dark", silence=1) if hushed else box.tick(60_000)
        assert is_dark(box) and name_of(box) == ("CUT-FREE" if state == "FREE" else "CUT") and is_kept(box)[1] is None
        for off, fields in offs.items():
            put_out = copy.deepcopy(box)
            taken(put_out, 60_001, off, **fields)
            assert put_out.ask(60_002, "behavior_return", session=OURS, number=of(9, box.boot_count)) != "ok" and is_dark(put_out)
        old = copy.deepcopy(box)
        assert old.ask(60_001, "behavior_return", session=OTHER, number=of(9, box.boot_count)) == "another_session" and is_dark(old)
        assert box.ask(60_001, "session_resume", **golden.the_same_resume(state)) != "ok" and is_dark(box)
        taken(box, 36_000_000, "behavior_return", session=OURS, number=of(9, box.boot_count))
        assert not box.level_mv and box.report()["head"] == 0 and bool(box.lamps[0]) == bool(release)
        if state != "FREE":
            taken(box, 36_000_001, "session_confirm", session=OURS, head=2, confirm=of(10, box.boot_count))
            assert box.level_mv == 1500


def test_off_is_answered_8_each_time_until_it_is_stored():
    """After an 8 the old note may still say that these lamps may come back, so the same again must not look done."""
    offs = [("lamp", {"mv": 0}), ("behavior_lamps", dict.fromkeys(("lamps", "flash_delay_us", "flash_us"), 0)), ("dark", {"silence": 0})]
    for state, (first, how), (then, again) in itertools.product(("FIXED", "KEPT-FIXED"), offs, offs):
        box = in_state(state)
        box.memory.flash = "dead"
        assert [box.ask(1, first, **how), box.ask(2, then, **again), box.ask(3, then, **again)] == ["not_kept"] * 3 and is_dark(box)
        box.memory.flash = "good"
        assert box.ask(4, then, **again) == "ok"
        box.restart(eyebox.WATCHDOG)
        assert box.ask(5, "behavior_return", session=OURS, number=of(9, box.boot_count)) == "not_confirmed" and is_dark(box)


def test_a_refused_resume_leaves_the_behavior_lamps_their_right():
    for state in ("KEPT-FIXED", "KEPT-FREED", "KEPT-FREE", "CUT", "CUT-FREE"):
        for wrong in ({"confirm": NEW}, {"lamp_mv": 9}, {"session": OTHER}, {"head": 3}):
            box = in_state(state)
            assert box.ask(1, "session_resume", **{"confirm": LAST} | FIXED | wrong) != "ok" and is_dark(box) and not box.waits
            assert box.ask(2, "session_resume", **golden.the_same_resume(state)) != "ok", "the eye lamp's is over"
            taken(box, 3, "behavior_return", session=OURS, number=of(9, box.boot_count))
            assert box.lamps[0] and not box.level_mv
    for state in ("FIXED", "FREED", "FREE", "BACK"):
        box = in_state(state)
        assert box.ask(1, "session_resume", confirm=NEW, **FIXED) == "not_confirmed" and name_of(box).startswith("LOST"), "it was lit: a person looks"


def test_a_number_of_an_earlier_start_ends_what_was_lit_then_and_no_more():
    for state in ("KEPT-FIXED", "CUT", "BACK"):
        box = in_state(state)
        assert box.ask(1, "behavior_return", session=OURS, number=of(9, START)) == "not_confirmed"
        assert is_dark(box) and name_of(box) == "CUT" and is_kept(box) == (box.session, None, box.spent, True)
        taken(box, 2, "behavior_return", session=OURS, number=of(10, box.boot_count))
        for fields in ({"number": of(9, START + 2)}, {"number": 9}, {"number": 0}, {"session": OTHER, "number": of(9, START)}):
            box = in_state(state)
            assert box.ask(1, "behavior_return", **{"session": OURS} | fields) != "ok" and is_dark(box) and name_of(box) == "LOST", fields


def test_a_power_cut_is_not_forgotten_at_the_next_start():
    for flash in ("good", "full", "no notes", "dead"):
        box = in_state("FIXED")
        box.memory.flash = flash
        box.restart(eyebox.POWER_ON)
        box.memory.flash = "good"
        for _ in range(3):
            box.restart(eyebox.WATCHDOG)
            assert box.ask(box.now, "session_resume", confirm=LAST, **FIXED) != "ok" and is_dark(box)


def test_a_watchdogs_reset_needs_the_marker_of_the_start_before():
    """The register is 0 after a start that could not count, or that owed a note and did not get it."""
    for flash, cause, marked in (("good", eyebox.POWER_ON, True), ("no notes", eyebox.POWER_ON, False), ("dead", eyebox.POWER_ON, False),
                                 ("full", eyebox.POWER_ON, False), ("no notes", eyebox.WATCHDOG, True), ("dead", eyebox.WATCHDOG, False)):  # fmt: skip
        box = in_state("FIXED")
        assert box.marker == box.boot_count
        box.memory.flash = flash
        box.restart(cause)
        assert box.marker == (box.boot_count if marked else 0), (flash, cause)
        box.memory.flash = "good"
        box.restart(eyebox.WATCHDOG)
        assert box.reset_cause == (eyebox.WATCHDOG if marked else eyebox.CAUSE_UNKNOWN), (flash, cause)
        assert box.marker == box.boot_count


# The tracker's count of the restarts ---------------------------------------------------------------------------------------------------


@pytest.mark.parametrize("case", json.loads((GOLDEN / "restarts.json").read_text()), ids=lambda case: case["name"])
def test_the_golden_restarts(case):
    count = eyebox.Restarts(case["confirm"])
    assert [[now, boot, count.bridged(now, boot)] for now, boot, _ in case["reports"]] == case["reports"]


def test_the_third_restart_within_any_ten_minutes_is_not_bridged():
    """Counted here from the words alone: "After 3 in 10 minutes" (the PI, 2026-12-25)."""
    rng, both = random.Random(3), set()
    for _ in range(2000):
        count, now, seen = eyebox.Restarts(LAST), 0, []
        for start in range(START + 1, START + 8):
            now += rng.choice((1000, 200_000, 299_999, 300_000, 300_001, 600_000, 600_001))
            seen.append(now)
            expect = len([at for at in seen if at >= now - 600_000]) < 3
            both.add(expect)
            assert count.bridged(now, start) == expect
            if not expect:
                break  # it is dark, a person confirms, and the count begins anew with that number
        assert eyebox.Restarts(of(1, start)).bridged(now, start) and eyebox.Restarts(of(1, start)).bridged(now, start + 2)
    assert both == {True, False}


def test_without_a_count_the_answer_is_8_after_every_other_refusal():
    for kind, more in (("head_fixed", {}), ("no_animal", {}), ("session_open", FIXED), ("session_open", FREE)):
        box = HeadState(BOTH, Memory(None))
        assert box.ask(0, kind, confirm=of(9), **more) == "not_confirmed", "made for another start"
        assert box.ask(0, kind, confirm=of(9, 0), **more) == "not_kept" and whys(box) == (9, 9) and name_of(box) == "NONE"
        assert box.ask(0, kind, confirm=of(9, 0), **more) == "not_confirmed", "it has ended"
    box = opened(HeadState(BOTH, Memory()))
    box.memory.starts = None
    box.restart(eyebox.WATCHDOG)
    assert box.ask(0, "session_resume", confirm=LAST, **FIXED) == "not_kept" and name_of(box) == "CUT" and is_kept(box)[1] is None
    box.memory.starts = START + 1
    box.restart(eyebox.WATCHDOG)
    taken(box, 1, "behavior_return", session=OURS, number=of(9, box.boot_count))


def test_silence_is_in_the_note_without_a_request():
    for state in ("FIXED", "FREED", "FREE", "KEPT-FIXED", "KEPT-FREED", "KEPT-FREE"):
        box = in_state(state)
        assert is_kept(box)[1]
        box.tick(60_000)
        box.restart(eyebox.WATCHDOG)
        assert not box.waits and LAST in box.spent
        assert box.ask(60_001, "session_resume", **golden.the_same_resume(state)) == "not_confirmed" and is_dark(box)


def test_a_dark_that_was_answered_8_is_done_when_it_is_said_again():
    box = in_state("FIXED")
    box.memory.flash = "dead"
    assert box.ask(1, "dark") == box.ask(2, "dark") == "not_kept" and is_dark(box)
    assert is_kept(box)[1] == (2, LAST), "the old note is there still: that is why it is not 0"
    box.memory.flash = "good"
    taken(box, 3, "dark")
    assert is_kept(box)[1] is None


def test_the_box_never_goes_back_to_an_older_note():
    for note in ("half written", "damaged", "another version", "another length"):
        box = in_state("FIXED")
        box.memory.spoil(note)
        for _ in range(2):
            box.restart(eyebox.WATCHDOG)
            assert box.session is None and box.report()["faults"] == 0x8000
            assert box.ask(1, "session_resume", confirm=LAST, **FIXED) == "another_session" and is_dark(box)
            box.memory.spoil(note)


def test_a_note_whose_length_does_not_fit_is_in_doubt():
    """Its check can be right all the same: 16 bits are right by chance once in 65536."""
    for state in ("FIXED", "FREE"):  # byte 31 is the count of the numbers that have ended
        box = in_state(state)
        for step in range(5):  # so that some numbers have ended
            box.ask(1 + step, "dark", silence=0)
            box.ask(1 + step, "session_confirm", session=OURS, head=1, confirm=of(50 + step, box.boot_count))
        whole = box.memory.data[:-2]
        assert box.memory.read() is not None
        for body in [whole[:size] for size in range(1, len(whole))] + [whole + bytes(more) for more in (1, 7, 8, 16)] + [
            whole[:31] + bytes([count]) + whole[32:] for count in range(256) if count != whole[31]]:
            box.memory.data = body + eyebox.crc16(body).to_bytes(2, "little")
            assert box.memory.read() is None, (state, len(body))
            box.restart(eyebox.WATCHDOG)
            assert is_dark(box) and box.session is None and box.waits is None and box.report()["faults"] == 0x8000


# A tracker that forgets wrongly -------------------------------------------------------------------------------------------------------


class Tracker:
    """Part 8 in small, with a restarter's copy and lost frames; `wrong` names what it does badly. A person speaks through it."""

    def __init__(self, rng: random.Random, wrong: frozenset[str]):
        self.rng, self.wrong = rng, wrong
        self.box = HeadState(BOTH, Memory())
        self.now, self.made, self.numbers, self.sessions = 0, 100, [], [1]
        self.session = self.holds = self.copy = self.mark = None  # holds and copy: head, confirm, when the last "ok" was sent
        self.resuming = self.told = False
        self.lamps_of = None  #: in the copy, over a restart of the PC too: the session whose behavior lamps were lit and nobody put out
        self.back = None  #: the number of `behavior_return`, when its last "ok" was sent (None: not taken yet), its tries
        self.came_back = 0
        self.word = "none"  #: the last that a person said
        self.lit = 0

    def number(self) -> int:
        """Random but for the box's `boot_count` from the report that was read before."""
        self.made += 1
        self.numbers.append(of(self.made, self.box.boot_count))
        return self.numbers[-1]

    def send(self, kind: str, **fields) -> str | None:
        """Lost on the way, or its answer lost, or done."""
        luck = self.rng.random()
        if luck < 0.15:
            return None
        lit, had = self.box.level_mv > 0, self.box.lamps[0]
        status = self.box.ask(self.now, kind, **fields)
        if self.box.lamps[0] and not had:
            assert not self.told, f"the behavior lamps came on after the box was told dark: {kind} {fields}"
            assert self.word == "fixed" or self.wrong, "nor after an off that has not reached the box"
            assert self.box.session.session == self.session or self.wrong
        if kind == "behavior_return":
            assert lit or not self.box.level_mv, "never the eye lamp"
            self.came_back += self.box.lamps[0] > 0 and not had
        if kind in ("dark", "session_close") and fields.get("silence") != 1 and status == "ok" and self.word != "fixed":
            self.told = True
        self.lit += self.box.level_mv > 0
        if self.box.level_mv and not lit:
            assert not self.told, f"the box lit the eye lamp after it was told dark: {kind} {fields}"
            assert self.word == "fixed" or self.wrong, "a tracker that does it right never lights a head that is free"
        return None if luck < 0.3 else status

    def forget(self, end: str) -> None:
        self.holds, self.resuming, self.mark, self.back = None, False, end, None
        if end != "silence" and "forgets an off" not in self.wrong:
            self.lamps_of = None
        if "keeps the copy" not in self.wrong:
            self.copy = None

    def person(self, says: str) -> None:
        if says == "fixed" and not self.holds and (not self.mark or "ignores the mark" in self.wrong):
            self.word, self.told, confirm = "fixed", False, self.number()
            kind = "session_confirm" if self.session else "session_open"
            self.session = self.session or 5000 + self.made
            self.sessions.append(self.session)
            fields = self.opening(2, confirm) if kind == "session_open" else {"session": self.session, "head": 2, "confirm": confirm}
            sent = self.now
            if any(self.send(kind, **fields) == "ok" for _ in range(3)):
                self.holds = self.copy = (2, confirm, sent)
                self.lamps_of, self.back = self.session, None
            else:
                self.forget("dark" if kind == "session_confirm" else "session_close")
        elif says in ("free", "close"):
            self.word = "free"
            self.forget("dark" if says == "free" and self.mark != "session_close" else "session_close")

    def opening(self, head: int, confirm: int) -> dict:
        return {"session": self.session or 1, "head": head, "confirm": confirm, "lamp_mv": 143} | FLASH

    def turn(self) -> None:
        if self.mark:
            how = {"session_close": ("session_close", {"session": 0}), "dark": ("dark", {"silence": 0}), "silence": ("dark", {"silence": 1})}
            kind, fields = how[self.mark]
            if self.send(kind, **fields) == "ok":
                self.session = None if self.mark == "session_close" else self.session
                self.mark = None
        elif self.holds:
            head, confirm, sent = self.holds
            if self.now - sent >= 60_000 and "forgets the time" not in self.wrong:
                return self.forget("silence")
            if self.resuming:
                status = self.send("session_resume", **self.opening(head, confirm))
            else:
                status = self.send("lamp_alive", confirm=confirm)
            if status == "ok":
                self.holds, self.resuming = (head, confirm, self.now), False
                self.copy = self.holds
            elif status and self.resuming:
                self.after(confirm)
            elif status:
                self.resuming = True  # as if a report had shown another boot count; if it had not, the box refuses the resume

        elif self.back:
            number, sent, tries = self.back
            if sent is not None and self.now - sent >= 60_000:
                self.forget("silence")
            elif sent is not None:
                status = self.send("lamp_alive", confirm=number)
                if status == "ok":
                    self.back = number, self.now, 0
                elif status:
                    self.after(number)
            else:
                asked = self.now
                status = self.send("behavior_return", session=self.lamps_of, number=number)
                if status == "ok":
                    self.back = number, asked, 0
                elif number >> 32 != self.box.boot_count:
                    self.back = None  # the box has restarted once more
                elif tries == 2 or status == "another_session":
                    self.forget("dark")
                else:
                    self.back = number, None, tries + 1
        elif self.lamps_of:
            self.back = self.number(), None, 0

    def after(self, number: int) -> None:
        """A refusal, and a report asked for afterwards: a restart or a silence, or something that a person must look at."""
        said = self.box.report()
        if said["session"] == self.lamps_of and said["head"] == 0 and (number >> 32 != said["boot_count"] or said["dark_why"] == 3):
            self.holds, self.resuming, self.back, self.copy = None, False, None, None
        else:
            self.forget("dark")

    def starts_again(self, pc: bool = False) -> None:
        if pc:
            self.copy = None  # no confirmation is in a file
        if "an old copy" in self.wrong and self.lamps_of:
            self.lamps_of = self.rng.choice(self.sessions)
        self.holds, self.resuming, self.back = self.copy, True, None
        if "ignores the mark" in self.wrong:
            self.mark = None
        elif self.mark:
            self.holds = None

    def step(self) -> None:
        luck = self.rng.random()
        if luck < 0.55:
            self.turn()
        elif luck < 0.70:
            self.person(self.rng.choice(("fixed", "fixed", "free", "close")))
        elif luck < 0.80:
            self.box.restart(self.rng.choice((eyebox.WATCHDOG, eyebox.WATCHDOG, eyebox.POWER_ON)))
        elif luck < 0.90:
            self.starts_again(pc=self.rng.random() < 0.3)
        else:
            self.now += self.rng.choice((100, 1000, 30_000, 59_999, 61_000))
            self.box.tick(self.now)


@pytest.mark.parametrize(
    "wrong", [(), ("keeps the copy",), ("ignores the mark",), ("forgets the time",), ("forgets an off",), ("an old copy",),
              ("keeps the copy", "ignores the mark", "forgets the time", "forgets an off", "an old copy")], ids=str
)
def test_the_lamps_stay_dark_whatever_the_tracker_forgot(wrong):
    """The PI's decision of 2026-12-25: once the box has answered that a head is dark, free or closed, only a person's new word lights it."""
    lit = back = 0
    for seed in range(1500):
        tracker = Tracker(random.Random(seed), frozenset(wrong))
        for _ in range(40):
            tracker.step()
        lit, back = lit + (tracker.lit > 0), back + (tracker.came_back > 0)
    assert lit > 700 and back > 100, "too seldom lit to show anything"


def test_what_is_left_is_what_the_document_says():
    """The four cases of part 6's last table that are still open, so that nobody takes them for closed."""
    for cause in (eyebox.WATCHDOG, eyebox.POWER_ON):  # "free" was never answered, since the box hung before its note
        box = in_state("FIXED")
        box.restart(cause)
        assert (box.ask(2, "session_resume", confirm=LAST, **FIXED) == "ok") == (cause == eyebox.WATCHDOG)
    for cause in (eyebox.WATCHDOG, eyebox.POWER_ON):  # a dark that was answered 8, and a flash that works again
        box = in_state("FIXED")
        box.memory.flash = "dead"
        assert box.ask(1, "dark") == "not_kept" and not box.marker
        box.memory.flash = "good"
        box.restart(cause)
        lost = copy.deepcopy(box)
        assert lost.ask(2, "session_resume", confirm=LAST, **FIXED) == "not_confirmed" and is_dark(lost), "no eye lamp after either"
        assert box.ask(2, "behavior_return", session=OURS, number=of(9, box.boot_count)) == "ok" and not box.level_mv
    for between, answer in ((True, "ok"), (False, "not_confirmed")):
        box = in_state("LOST")  # the box never saw a "fixed" with NEWER, and answers a "free" now
        assert box.ask(1, "session_confirm", session=OURS, head=1, confirm=NEW) == "ok"
        if between:
            assert box.ask(1, "dark") == "ok"
        assert box.ask(2, "session_confirm", session=OURS, head=2, confirm=NEWER) == answer
        assert bool(box.level_mv) == between
    for since, answer in ((63, "not_confirmed"), (64, "ok")):  # the first of those that ended is LAST
        box = in_state("LOST")
        for number in range(since):
            assert box.ask(1, "session_confirm", session=OURS, head=1, confirm=of(5000 + number)) == "ok"
            assert box.ask(1, "dark") == "ok"
        assert box.ask(3, "session_confirm", session=OURS, head=2, confirm=LAST) == answer
    answers = [row[1] for row in table("Case", "Is it still open")]
    assert [answer.startswith("**Yes") for answer in answers] == [True] * 4 + [False] * 3


def test_staff_read_the_same_words_everywhere():
    """What the console says of the box is one text in the contract and in what wl-xcon was told."""
    asks = (ROOT / "docs" / "asks" / "wl-xcon.md").read_text()
    said = " ".join(CONTRACT.read_text().split())
    rows = dict(re.findall(r"^   \| `(box_\w+)` \| (.*) \|$", asks, re.M))
    assert set(rows) == {"box_memory", "box_power_lost", "box_restarts", "box_restart_soon"}
    for code in ("box_memory", "box_power_lost", "box_restarts"):
        assert rows[code] in said, code
    for ending in ("The behavior lamps came back by themselves.", "The behavior lamps are dark.", "It is not known whether the behavior lamps are lit."):
        assert ending in said and ending in asks
    task = " ".join((ROOT / "docs" / "superpowers" / "plans" / "2026-12-25-eye-box.md").read_text().split())
    for sentence in ("Our program or the cable to the eye box was silent for a minute or more. The eye lamp stays dark until a person looks and confirms the head again.",
                     "Not confirmed: the eye box was restarting. All lamps are dark, the behavior lamps too. Confirm again.",
                     "This turns off all lamps in this session. To light them again, confirm the head."):  # fmt: skip
        assert sentence in task and sentence in asks
    assert "| `box_restarting` **[new]** | Not confirmed: the eye box was restarting. All lamps are dark, the behavior lamps too. Confirm again. |" in asks
    assert "`box_restarting`" in task and "`highest_order`" in task and "`highest_order`" in asks
    assert f"| `box_memory` | {rows['box_memory']} |" in asks.replace("   | `box_memory`", "")


def test_no_old_number_ever_lights_after_an_answered_dark():
    """The strongest forgetful side: any number ever made, in any request, with restarts, cuts, lost notes and a flash that fails and stays so."""
    how = {"lamp_mv": 143} | FLASH
    lit = back = 0
    for seed, faults in itertools.product(range(700), ((), ("cut",), ("full",), ("dead",), ("note",), ("cut", "full", "dead", "note"))):
        rng, box, now, told, numbers = random.Random(seed), HeadState(BOTH), 0, False, [FOREIGN]
        out = False  # whether a dark was answered 0 since a person last confirmed
        for step in range(45):
            luck, old = rng.random(), rng.choice(numbers)
            box.memory.cut = rng.choice(("before", "half", "after")) if "cut" in faults and rng.random() < 0.15 else None
            was, had, person = box.level_mv, box.lamps[0], False
            try:
                if luck < 0.2:
                    person, told, out = True, False, False
                    numbers.append(of(step + 1, box.boot_count))
                    if box.session:
                        box.ask(now, "session_confirm", session=box.session.session, head=2, confirm=numbers[-1])
                    else:
                        box.ask(now, "session_open", session=OURS, head=2, confirm=numbers[-1], **how)
                elif luck < 0.4:
                    kind = rng.choice(("dark", "session_close"))
                    told = box.ask(now, kind, **({"session": 0} if kind == "session_close" else {})) == "ok" or told
                    out = told
                elif luck < 0.55:
                    box.restart(rng.choice((eyebox.WATCHDOG, eyebox.WATCHDOG, eyebox.POWER_ON)))
                elif luck < 0.62:
                    now += rng.choice((1000, 59_999, 60_000))
                    box.tick(now)
                elif luck < 0.68:
                    broken = [flash for flash in ("full", "dead") if flash in faults]
                    if broken and box.memory.flash == "good":
                        box.memory.flash = rng.choice(broken)
                    elif "note" in faults:
                        box.memory.spoil(rng.choice(("missing", "damaged", "half written", "another length")))
                        box.restart(eyebox.WATCHDOG)
                elif rng.random() < 0.3:
                    number = rng.choice((old, of(step + 1, box.boot_count)))
                    box.ask(now, "behavior_return", session=rng.choice((OURS, OURS, OTHER)), number=number)
                    numbers.append(number)  # and is tried as a confirmation later
                    back += box.lamps[0] > 0 and not had
                    assert not box.level_mv or was, "never the eye lamp"
                elif told:  # nobody has said "fixed" since
                    kind = rng.choice(("session_resume", "session_confirm", "session_open", "head_fixed", "no_animal", "lamp"))
                    pool = {"session": OURS, "head": 2, "confirm": old, "mv": 143} | how
                    box.ask(now, kind, **{name: pool[name] for name, _ in REQUESTS[kind][1]})
            except PowerCut:
                box.memory.cut = None
                box.restart(eyebox.POWER_ON)
            box.memory.cut = None
            lit += box.level_mv > 0
            assert person or not (box.lamps[0] and not had and out), (seed, faults, step)
            assert person or not (box.level_mv and not was and told), (seed, faults, step)
    assert lit > 3000 and back > 100, "too seldom lit to show anything"


# What the document says in words -----------------------------------------------------------------------------------------------------


def test_who_falls_silent_is_the_plans_table_word_for_word():
    def rows(path: Path) -> list[str]:
        lines = path.read_text().splitlines()
        at = lines.index("| Who falls silent | What the lamps do | After it |")
        return list(itertools.takewhile(lambda line: line.startswith("|"), lines[at:]))

    assert len(rows(PLAN)) == 7 and rows(CONTRACT) == rows(PLAN)


def test_the_documents_numbers_are_the_codes():
    text = CONTRACT.read_text()
    assert "1 000 000 baud" in text and eyebox.BAUD == 1_000_000
    assert "at most **300** bytes" in text and eyebox.MAX_BODY == 300 and "At most 302 bytes" in text and eyebox.MAX_ENCODED == 302
    assert "`version` u8 (1)" in text and eyebox.VERSION == 1
    assert "at 60 000 ms, not at 59 999" in text and eyebox.SILENCE_MS == 60_000
    assert "keeps the last 64 that ended" in text and eyebox.SPENT_KEPT == 64
    assert "the box's `boot_count`" in text and f"it is {eyebox.COUNT_MAX} already" in text
    assert "above 1050" in text and eyebox.FLASH_MAX_US == 1050 and "above 500 " in text and eyebox.FLASH_DELAY_MAX_US == 500
