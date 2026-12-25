"""The live sample's format: the document, the golden files, Python and C++ all say the same.

The offsets come from the tables in `docs/contracts/live-sample.md`, read here, so nothing in this file
is checked against the code's own idea of the layout. The C++ side runs as `xgaze_live_echo`, which
unpacks and re-packs whatever it is given: build it first (README)."""

from __future__ import annotations

import hashlib
import json
import math
import os
import random
import re
import struct
import subprocess
import sys
from dataclasses import asdict, replace
from itertools import product
from pathlib import Path

import live_before
import pytest

from wl_xgaze import live
from wl_xgaze.live import Barcode, Flag, FormatError, Mark, PulseMark, SaidBy, Tracker, Use

ROOT = Path(__file__).resolve().parent.parent
CONTRACT = ROOT / "docs" / "contracts" / "live-sample.md"
GOLDEN = ROOT / "tests" / "golden" / "live-v1"
#: From before `pulse_mark`: frozen, and `BEFORE_SHA256` is of their names and their bytes.
BEFORE = ["blink_both", "clock_unknown", "five_good", "from_openiris", "gap_saturated", "one_eye_no_image",
          "one_good", "optical_setup_stated", "p4_lost_left"]
BEFORE_SHA256 = "f640a6ac2fc961727e83aeb77750981ade6998ece37ebc5d96faf6ddf9293f94"
#: With it: what each eye says, left and right.
MARKED = {"pulse_certain_both": (1, 1), "pulse_in_doubt_beside_no_image": (2, 0), "pulse_in_doubt_left": (2, 1)}
NAMES = sorted([*BEFORE, *MARKED])
CODES = {"u8": "B", "u16": "H", "u32": "I", "u64": "Q", "i64": "q", "f32": "f"}
SIZES = {"Header": 48, "Sample": 136, "Eye": 56}
NAN = math.nan
NOWHERE = (NAN, NAN)


def golden(name: str) -> bytes:
    return (GOLDEN / f"{name}.bin").read_bytes()


def tables() -> dict[str, list[tuple[list[int], str, str]]]:
    """Each table's rows as (offsets, type, field). A row with no field is fixed or reserved."""
    found = {}
    for title, size, body in re.findall(r"^### (\w+), (\d+) bytes\n(.*?)(?=^#)", CONTRACT.read_text(), re.M | re.S):
        assert SIZES[title] == int(size)
        rows = []
        for line in body.splitlines():
            cells = [cell.strip() for cell in line.strip("|").split("|")]
            if line.startswith("|") and cells[0][0].isdigit():
                rows.append(([int(n) for n in cells[0].split(",")], cells[1].split("× ")[-1], cells[2].strip("`")))
        found[title] = rows
    assert found.keys() == SIZES.keys()
    return found


def fields() -> list[tuple[str, list[int], str]]:
    """Every field of a one-sample message: its dotted name, where its numbers are, and their type."""
    table = tables()
    out = [(name, at, kind) for at, kind, name in table["Header"]]
    for at, kind, name in table["Sample"]:
        if kind == "eye":
            out += [(f"{name}.{n}" if n else "", [48 + at[0] + a for a in ats], k) for ats, k, n in table["Eye"]]
        else:
            out.append((name, [48 + a for a in at], kind))
    return out


def width(kind: str) -> int:
    return int(kind.split()[0]) if kind.endswith(" bytes") else struct.calcsize("<" + CODES[kind])


def value(message: live.Message, name: str):
    """The field `name` of `message`'s newest sample, or of its header."""
    if hasattr(message, name):
        return getattr(message, name)
    found = message.samples[0]
    for part in name.split("."):
        found = getattr(found, part)
    return found


def changed(message: live.Message, name: str, new) -> live.Message:
    if hasattr(message, name):
        return replace(message, **{name: new})
    sample = message.samples[0]
    first, _, rest = name.partition(".")
    if rest:
        new = replace(getattr(sample, first), **{rest: new})
    return replace(message, samples=(replace(sample, **{first: new}), *message.samples[1:]))


def same(a, b) -> bool:
    return (math.isnan(a) and math.isnan(b)) or a == b


def patched(data: bytes, at: int, kind: str, new) -> bytes:
    out = bytearray(data)
    struct.pack_into("<" + kind, out, at, new)
    return bytes(out)


def through_cpp(buffers: list[bytes]) -> list[bytes]:
    """Each buffer unpacked and packed again by C++; empty where C++ refused it."""
    echo = Path(os.environ.get("XGAZE_BUILD", ROOT / "build")) / "xgaze_live_echo"
    assert echo.is_file(), f"{echo.name} is not built: cmake -S . -B build -G Ninja && cmake --build build"
    sent = b"".join(struct.pack("<I", len(b)) + b for b in buffers)
    got = subprocess.run([echo], input=sent, check=True, capture_output=True).stdout
    out, at = [], 0
    while at < len(got):
        (size,) = struct.unpack_from("<I", got, at)
        out.append(got[at + 4 : at + 4 + size])
        at += 4 + size
    assert len(out) == len(buffers)
    return out


def through_python(data: bytes) -> bytes:
    try:
        return live.pack(live.unpack(data))
    except FormatError:
        return b""


# The files and the document --------------------------------------------------------------------------


def make_golden(*args) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, ROOT / "tools" / "make_golden.py", *args], capture_output=True, text=True)


def test_golden_files_are_the_codes_own():
    checked = make_golden("--check")
    assert checked.returncode == 0, checked.stdout + checked.stderr
    assert sorted(path.stem for path in GOLDEN.glob("*.bin")) == NAMES
    assert len(golden("one_good")) == 184
    assert len(golden("five_good")) == 728


def test_the_golden_check_can_fail(tmp_path):
    assert make_golden("--dir", tmp_path).returncode == 0
    assert make_golden("--check", "--dir", tmp_path).returncode == 0
    (tmp_path / "one_good.bin").write_bytes(golden("five_good"))
    (tmp_path / "five_good.json").unlink()
    (tmp_path / "extra.bin").touch()
    checked = make_golden("--check", "--dir", tmp_path)
    assert checked.returncode == 1
    assert checked.stdout.split("\n")[:3] == ["differs: one_good.bin", "missing: five_good.json",
                                              "not one of ours: extra.bin"]


@pytest.mark.parametrize("title", SIZES)
def test_the_tables_cover_every_byte_once(title):
    covered = []
    for ats, kind, _ in tables()[title]:
        size = SIZES["Eye"] if kind == "eye" else width(kind)
        covered += [at + n for at in ats for n in range(size)]
    assert covered == list(range(SIZES[title]))


@pytest.mark.parametrize("name", NAMES)
def test_the_tables_alone_read_the_golden_files(name):
    """What another package would do with the document and nothing of ours: every byte means what the JSON says."""
    data, values = golden(name), json.loads((GOLDEN / f"{name}.json").read_text())
    samples = values.pop("samples")
    assert (data[:4], values.pop("format"), data[6]) == (b"XEYE", 1, len(samples))
    assert struct.unpack_from("<H", data, 4) == (1,)
    read = 0
    for number, sample in enumerate(samples):
        for field, ats, kind in fields():
            if not field:
                assert kind == "4 bytes" or ats[0] in (4, 6) or not any(data[ats[0] : ats[0] + width(kind)])
                continue
            in_header = field in values
            found = values[field] if in_header else sample
            for part in [] if in_header else field.split("."):
                # The files from before the mark do not name it. The document says what that means: 0.
                found = found.get(part, 0) if part == "pulse_mark" and name in BEFORE else found[part]
            wanted = [NAN if v is None else v for v in (found if isinstance(found, list) else [found])]
            ats = ats if in_header else [at + 136 * number for at in ats]
            got = [struct.unpack_from("<" + CODES[kind], data, at)[0] for at in ats]
            assert len(got) == len(wanted) and all(map(same, got, wanted)), (number, field, got, wanted)
            read += 1
    assert read == len(samples) * (9 + 6 + 2 * 14)


#: The two marks that stand for a number beside them, which the pulse's does not.
SIGNAL_MARKS = ("fine_mark", "coarse_mark")
#: A value each field may take beside `one_good`'s others. The rest of the fields take their own plus 1.
OTHERS = {
    "tracker": Tracker.OPENIRIS, "barcode": Barcode.UNKNOWN, "flags": Flag.ARRIVAL_TIME,
    "said_by": SaidBy.INFERRED, "fine_confidence": 0.5, "coarse_confidence": 0.5, "torsion_deg": 1.5,
}


def test_each_field_sits_at_its_documented_offset():
    """Changing one number of one field changes only its own bytes, to that number, and it reads back."""
    base = replace(live.unpack(golden("one_good")), samples=live.unpack(golden("five_good")).samples[:2])
    before = live.pack(base)
    seen = set()
    for name, ats, kind in fields():
        if not name or name.endswith(SIGNAL_MARKS):
            continue
        old = value(base, name)
        for place, at in enumerate(ats):
            number = old[place] if isinstance(old, tuple) else old
            new = OTHERS.get(name.split(".")[-1], number + 1)
            whole = (*old[:place], new, *old[place + 1 :]) if isinstance(old, tuple) else new
            after = live.pack(changed(base, name, whole))
            moved = {n for n in range(len(before)) if before[n] != after[n]}
            assert moved and moved <= set(range(at, at + width(kind))), (name, place, moved)
            assert struct.unpack_from("<" + CODES[kind], after, at) == (new,), (name, place)
            assert value(live.unpack(after), name) == whole, (name, place)
            seen.add((name, place))
    assert len(seen) == 12 + 6 + 2 * 15


@pytest.mark.parametrize("eye", ["left", "right"])
def test_each_mark_sits_at_its_documented_offset(eye):
    """A mark cannot change alone, so: the mark's byte, its two numbers and its confidence, and nothing else."""
    base = live.unpack(golden("one_good"))
    before = live.pack(base)
    where = {name: (ats, width(kind)) for name, ats, kind in fields() if name}
    for signal, mark in [("fine", Mark.P4_LOST), ("coarse", Mark.PUPIL_LOST)]:
        lost = {f"{signal}_mark": mark, signal: NOWHERE, f"{signal}_confidence": 0.0}
        after = live.pack(changed(base, eye, replace(value(base, eye), **lost)))
        allowed = {at + n for part in lost for at in where[f"{eye}.{part}"][0] for n in range(where[f"{eye}.{part}"][1])}
        assert {n for n in range(184) if before[n] != after[n]} <= allowed
        assert after[where[f"{eye}.{signal}_mark"][0][0]] == mark


def test_the_marks_are_the_documented_ones():
    listed = re.search(r"^\*\*Marks:\*\* (.*)\.$", CONTRACT.read_text(), re.M)[1]
    assert listed.replace("P", "p").split(", ") == [
        f"{m.value} {m.name.lower().replace('_', ' ')}" for m in Mark]


# Two languages ---------------------------------------------------------------------------------------


def test_python_and_cpp_read_each_others_bytes():
    originals = [golden(name) for name in NAMES]
    assert through_cpp(originals) == originals
    assert [through_python(data) for data in originals] == originals


def test_python_and_cpp_refuse_the_same_bytes():
    """Golden messages with one to three bytes changed, and floats the format treats specially: both
    languages take the same ones, and write the same bytes back."""
    rng = random.Random(2)
    special = [NAN, math.inf, -math.inf, 0.0, -0.0, 1.0, 1.0000001, -1e-45, 2.0]
    floats = [at for name, ats, kind in fields() if kind == "f32" for at in ats]
    buffers = []
    for _ in range(20_000):
        data = bytearray(golden(rng.choice(NAMES)))
        for _ in range(rng.randint(1, 3)):
            if rng.random() < 0.5:
                struct.pack_into("<f", data, rng.choice(floats), rng.choice(special))
            else:
                data[rng.randrange(184)] = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 255, rng.randrange(256)])
        buffers.append(bytes(data))
    python = [through_python(data) for data in buffers]
    assert through_cpp(buffers) == python
    taken = sum(map(bool, python))
    assert 2000 < taken < 18_000, f"{taken} taken: this compares nothing if nearly all go one way"


# What is refused -------------------------------------------------------------------------------------


def with_left(**changes) -> live.Message:
    base = live.unpack(golden("one_good"))
    return changed(base, "left", replace(base.samples[0].left, **changes))


def test_a_lost_signal_cannot_carry_a_number():
    """The mark is always written beside an honest signal first, so it is the number that is refused."""
    table = {name: ats for name, ats, _ in fields()}
    for signal, mark in [("fine", Mark.P4_LOST), ("fine", Mark.NOT_BELIEVABLE),
                         ("coarse", Mark.PUPIL_LOST), ("coarse", Mark.NOT_BELIEVABLE)]:
        honest = {f"{signal}_mark": mark, signal: NOWHERE, f"{signal}_confidence": 0.0}
        data = live.pack(with_left(**honest))
        assert live.unpack(data).samples[0].left.fine_mark == (mark if signal == "fine" else 0)
        x, y = table[f"left.{signal}"]
        confidence, = table[f"left.{signal}_confidence"]
        for part, at, bad in [({signal: (3.0, NAN)}, x, 3.0), ({signal: (NAN, 0.0)}, y, 0.0),
                              ({f"{signal}_confidence": 0.25}, confidence, 0.25)]:
            with pytest.raises(FormatError, match=f"left {signal}"):
                live.pack(with_left(**honest | part))
            with pytest.raises(FormatError, match=f"left {signal}"):
                live.unpack(patched(data, at, "f", bad))


GONE = dict(fine=NOWHERE, coarse=NOWHERE, fine_confidence=0.0, coarse_confidence=0.0, p1=NOWHERE)


@pytest.mark.parametrize("changes", [
    dict(fine=(NAN, 1.0)), dict(coarse=(1.0, NAN)), dict(fine=(math.inf, 1.0)),       # good, with no number
    dict(fine_confidence=1.5), dict(coarse_confidence=-0.25), dict(fine_confidence=NAN),
    dict(pupil_mm=math.inf), dict(lid_upper_mm=-math.inf), dict(lid_lower_mm=math.inf),
    dict(torsion_deg=math.inf), dict(p1=(math.inf, 1.0)), dict(pupil_mm=1e300), dict(pupil_mm="3.5"),
    dict(fine_mark=8), dict(said_by=0), dict(said_by=3), dict(lamp=0), dict(lamp=256),
    GONE | dict(fine_mark=Mark.BLINK, coarse_mark=Mark.BLINK, said_by=SaidBy.INFERRED),
])
def test_an_eye_the_format_forbids_is_refused(changes):
    with pytest.raises(FormatError):
        live.pack(with_left(**changes))


@pytest.mark.parametrize("mark", [Mark.BLINK, Mark.P1_LOST, Mark.LATE, Mark.NO_IMAGE])
def test_what_takes_the_whole_eye_marks_both_signals(mark):
    both = GONE | dict(fine_mark=mark, coarse_mark=mark)
    live.pack(with_left(**both))
    good = live.unpack(golden("one_good")).samples[0].left
    for alone in (dict(fine_mark=Mark.GOOD, fine=good.fine, fine_confidence=0.5),
                  dict(coarse_mark=Mark.GOOD, coarse=good.coarse, coarse_confidence=0.5),
                  dict(p1=(NAN, 298.75))):
        with pytest.raises(FormatError):
            live.pack(with_left(**both | alone))


@pytest.mark.parametrize("changes", [
    dict(tracker=0), dict(tracker=3), dict(um_per_px=(0.0, 30.0)), dict(um_per_px=(30.0, -1.0)),
    dict(um_per_px=(math.inf, 30.0)), dict(samples=()), dict(setup=-1), dict(run=2**32), dict(version=(1, 2)),
])
def test_a_header_the_format_forbids_is_refused(changes):
    with pytest.raises(FormatError):
        live.pack(replace(live.unpack(golden("one_good")), **changes))


def test_samples_are_one_to_five_and_newest_first():
    five = live.unpack(golden("five_good"))
    assert [s.pulse for s in five.samples] == [120456, 120455, 120454, 120453, 120452]
    for samples in (five.samples[::-1], (five.samples[0],) * 2,
                    (replace(five.samples[0], pulse=120457), *five.samples)):
        with pytest.raises(FormatError):
            live.pack(replace(five, samples=samples))


def test_a_sample_the_format_forbids_is_refused():
    for changes in (dict(barcode=3), dict(flags=8), dict(gap=65536), dict(pulse=-1), dict(error_ns=2**32)):
        (name, new), = changes.items()
        with pytest.raises(FormatError):
            live.pack(changed(live.unpack(golden("one_good")), name, new))


def test_reserved_bytes_and_bits_are_ignored():
    data = golden("one_good")
    reserved = [at for name, ats, kind in fields() if not name and ats[0] > 6 for at in range(ats[0], ats[0] + width(kind))]
    assert reserved == [26, 27, 125, 126, 127, 181, 182, 183]
    for name, ats, kind in fields():
        if not name and ats[0] > 6:
            for at in range(ats[0], ats[0] + width(kind)):
                assert through_python(patched(data, at, "B", 0xA5)) == data, at
    flags = next(ats[0] for name, ats, _ in fields() if name == "flags")
    assert through_python(patched(data, flags, "B", data[flags] | 0xF8)) == data


def test_any_nan_is_written_as_the_one_nan():
    (other,) = struct.unpack("<f", bytes.fromhex("4523c1ff"))
    assert math.isnan(other) and live.pack(with_left(torsion_deg=other)) == golden("one_good")


def test_damaged_messages_are_refused_never_misread():
    five = golden("five_good")
    bad = [five[:size] for size in range(len(five))] + [five + b"\0", b"XEYF" + five[4:]]
    bad += [patched(five, 4, "H", 2), patched(five, 6, "B", 0), patched(five, 6, "B", 6), patched(five, 6, "B", 4)]
    # A count that the length agrees with is still refused outside 1 to 5.
    bad += [patched(five, 6, "B", 6) + five[-136:], patched(five, 6, "B", 0)[:48]]
    marks = [ats[0] for name, ats, _ in fields() if name.endswith(SIGNAL_MARKS)]
    bad += [patched(five, at + 136 * n, "B", 8) for at in marks for n in range(5)]
    assert len(marks) == 4
    for data in bad:
        with pytest.raises(FormatError):
            live.unpack(data)
    rng = random.Random(1)
    for _ in range(10_000):
        data = rng.randbytes(rng.choice([rng.randrange(800), 184, 728]))
        for attempt in (data, b"XEYE\1\0" + bytes([(len(data) - 48) // 136 % 256]) + data[7:]):
            try:
                live.unpack(attempt)
            except FormatError:
                pass


# The mark of each eye's pulse ------------------------------------------------------------------------


def pulse_marks(message: live.Message) -> list[tuple[int, int]]:
    return [(s.left.pulse_mark, s.right.pulse_mark) for s in message.samples]


def pulse_mark_at() -> list[int]:
    return [ats[0] for name, ats, _ in fields() if name.endswith(".pulse_mark")]


def test_every_golden_file_from_before_reads_as_not_stated_and_packs_to_its_bytes():
    found = hashlib.sha256()
    for path in sorted(path for path in GOLDEN.iterdir() if path.stem in BEFORE):
        found.update(path.name.encode() + b"\0" + path.read_bytes())
    assert found.hexdigest() == BEFORE_SHA256, "a golden file from before the mark was changed"
    for name in BEFORE:
        message = live.unpack(golden(name))
        assert set(pulse_marks(message)) == {(PulseMark.NOT_STATED, PulseMark.NOT_STATED)}, name
        assert live.pack(message) == golden(name) == live_before.pack(live_before.unpack(golden(name))), name
        assert "pulse_mark" not in (GOLDEN / f"{name}.json").read_text(), name


def test_the_golden_files_with_the_mark_say_what_they_are_named_for():
    assert pulse_mark_at() == [124, 180]
    for name, marks in MARKED.items():
        data, sample = golden(name), live.unpack(golden(name)).samples[0]
        assert (data[124], data[180]) == marks == (sample.left.pulse_mark, sample.right.pulse_mark), name
        # As the tracker would send it: bit 1 off exactly where an eye is in doubt, no vergence then, and a wider error.
        doubt = 2 in marks
        assert bool(sample.flags & Flag.CLOCK_TRUSTED) == bool(sample.flags & Flag.IN_STEP) == (not doubt), name
        assert (sample.error_ns > 1_000_000) == doubt, name
        for eye in (sample.left, sample.right):
            assert (eye.pulse_mark == 0) == (eye.fine_mark == Mark.NO_IMAGE), name


def test_an_eye_says_nothing_of_its_pulse_unless_told():
    eye = live.unpack(golden("one_good")).samples[0].left
    values = asdict(eye)
    assert list(values)[-1] == "pulse_mark" and values.pop("pulse_mark") == 0
    assert live.EyeSample(**values).pulse_mark is PulseMark.NOT_STATED


def said(**causes) -> int:
    """What an eye gets where all is well but for `causes`."""
    return live.pulse_mark(**dict(box=True, clock_good=True, arrival_time=False, image=True, in_doubt=False) | causes)


def test_one_eye_in_doubt_gives_2_and_1():
    assert (said(in_doubt=True), said(in_doubt=False)) == (2, 1)


def test_clock_untrusted_alone_gives_0_0():
    assert said(clock_good=False) == 0


def test_an_arrival_alone_gives_0_0():
    assert said(arrival_time=True) == 0


def test_both_causes_give_0_0():
    """An eye in doubt under a clock that is not trusted, or beside an arrival: the clock comes first, for both eyes."""
    for other in (dict(clock_good=False), dict(arrival_time=True), dict(clock_good=False, arrival_time=True)):
        assert (said(in_doubt=True, **other), said(in_doubt=False, **other)) == (0, 0), other


def test_an_eye_without_an_image_gives_0():
    assert (said(image=False), said(image=False, in_doubt=True)) == (0, 0)


def test_without_a_box_it_is_always_0():
    names = ("clock_good", "arrival_time", "image", "in_doubt")
    for causes in product((False, True), repeat=len(names)):
        assert said(box=False, **dict(zip(names, causes))) == 0, causes


def test_1_and_2_always_mean_that_all_else_is_well():
    names = ("box", "clock_good", "arrival_time", "image", "in_doubt")
    stated = {causes: mark for causes in product((False, True), repeat=5) if (mark := said(**dict(zip(names, causes))))}
    assert stated == {(True, True, False, True, False): 1, (True, True, False, True, True): 2}


def test_no_cause_can_be_left_out():
    with pytest.raises(TypeError, match="in_doubt"):
        live.pulse_mark(box=True, clock_good=True, arrival_time=False, image=True)


@pytest.mark.parametrize("others", range(8))
def test_what_a_reader_does_with_each_value(others):
    """Bit 1 on: the sample is used. Off: 1 used, 2 used and marked, all else not. No other bit has a say."""
    flags = (others & 1) | (others >> 1) << 2  # every bit but bit 1
    for value in range(256):
        assert live.use_of(flags=flags | Flag.CLOCK_TRUSTED, mark=value) is Use.USE, value
        assert live.use_of(flags=flags, mark=value) is {1: Use.USE, 2: Use.USE_MARKED}.get(value, Use.DO_NOT_USE), value


def test_a_reader_names_the_flags_and_the_mark():
    """Two small numbers side by side: swapped, 1 and 2 would read as something else without a word."""
    with pytest.raises(TypeError):
        live.use_of(2, 1)


def pulse_table(title: str) -> list[list[str]]:
    """The rows of the table under `**title:**` in the contract's part on the mark, without its head."""
    part = CONTRACT.read_text().split("## The mark of each eye's pulse\n")[1].split("\n## ")[0]
    body = part.split(f"**{title}:**\n\n")[1].split("\n\n")[0]
    return [[cell.strip() for cell in line.strip("|").split("|")] for line in body.splitlines()][2:]


def test_the_documents_table_of_what_is_written_is_the_codes():
    others = [dict(clock_good=False), dict(arrival_time=True), dict(clock_good=False, arrival_time=True)]
    rows = {(bit, why.split(" (")[0]): cells for bit, why, *cells in pulse_table("What is written")}
    assert list(rows) == [("on", ""), ("off", "only that a pulse is in doubt"), ("off", "anything else")]
    # For each row, what each eye can get in it: (this eye in doubt, not in doubt). With bit 1 on no eye is in doubt.
    for image, column in ((True, 0), (False, 1)):
        sure, doubt = said(image=image), said(image=image, in_doubt=True)
        assert rows["on", ""][column] == f"{sure:d}"
        wanted = f"{doubt:d} if the doubt is about this eye, {sure:d} if not" if image else f"{doubt:d}"
        assert (rows["off", "only that a pulse is in doubt"][column], doubt == sure) == (wanted, not image)
        for other in others:
            for in_doubt in (False, True):
                assert rows["off", "anything else"][column] == f"{said(image=image, in_doubt=in_doubt, **other):d}"


def test_the_documents_table_of_how_it_is_read_is_the_codes():
    does = {"use the sample": Use.USE, "use this eye": Use.USE, "score this eye, and record it as marked": Use.USE_MARKED,
            "go by bit 1: do not use this eye": Use.DO_NOT_USE}
    table = {(bit, value): does[what.split(": its")[0]] for bit, value, what in pulse_table("How it is read")}
    assert len(table) == 4
    for bit, flags in (("on", Flag.CLOCK_TRUSTED), ("off", Flag(0))):
        for value in range(256):
            named = [key for key in ((bit, "any"), (bit, str(value)), (bit, "0, or any other value")) if key in table]
            assert table[named[0]] is live.use_of(flags=flags, mark=value), (bit, value)


def test_an_unknown_value_counts_as_0():
    """In both languages, in either eye and in any sample; the message is taken, and all else in it stands."""
    for name in ("pulse_in_doubt_left", "five_good"):
        data = golden(name)
        newest = data[6] - 1
        for at in (*pulse_mark_at(), *(at + 136 * newest for at in pulse_mark_at())):
            told = [patched(data, at, "B", value) for value in range(256)]
            read_as_0 = live.unpack(told[0])
            for value in range(3, 256):
                assert repr(live.unpack(told[value])) == repr(read_as_0), (name, at, value)
            wanted = told[:3] + [told[0]] * 253
            assert [through_python(data) for data in told] == wanted
            assert through_cpp(told) == wanted


@pytest.mark.parametrize("value", [3, 4, 127, 255, 256, -1, None, 1.5])
@pytest.mark.parametrize("eye", ["left", "right"])
def test_pack_refuses_a_value_above_2(eye, value):
    base = live.unpack(golden("five_good"))
    with pytest.raises(FormatError):
        live.pack(changed(base, f"{eye}.pulse_mark", value))
    oldest = changed(replace(base, samples=base.samples[-1:]), f"{eye}.pulse_mark", value).samples
    with pytest.raises(FormatError):
        live.pack(replace(base, samples=base.samples[:-1] + oldest))


def without_the_mark(message) -> str:
    """Every value of a message of either module by its name. A repr, for a NaN is not equal to itself."""
    values = asdict(message)
    for sample in values["samples"]:
        for eye in ("left", "right"):
            sample[eye].pop("pulse_mark", None)
    return repr(values)


def test_a_reader_that_skips_the_byte_reads_all_else_the_same():
    """The reader as it was before, on the same bytes: it takes and refuses the same, and reads the same."""
    rng = random.Random(3)
    buffers = [golden(name) for name in NAMES]
    for _ in range(3000):
        data = bytearray(golden(rng.choice(NAMES)))
        for at in pulse_mark_at():
            data[at] = rng.choice([0, 1, 2, 3, 255])
        if rng.random() < 0.5:
            data[rng.randrange(184)] = rng.choice([0, 1, 2, 3, 7, 8, 255])
        buffers.append(bytes(data))
    refused = 0
    for data in buffers:
        try:
            before = live_before.unpack(data)
        except live_before.FormatError as e:
            refused += 1
            with pytest.raises(FormatError, match=re.escape(str(e))):
                live.unpack(data)
        else:
            assert without_the_mark(live.unpack(data)) == without_the_mark(before)
    assert 100 < refused < 2000, f"{refused} refused: this compares nothing if nearly all go one way"


# The reader ------------------------------------------------------------------------------------------


def stream(pulses, run: int = 7, repeat: int = 4) -> list[bytes]:
    """One message for each of `pulses`, each repeating the `repeat` samples before it."""
    base = live.unpack(golden("one_good"))
    samples = [replace(base.samples[0], pulse=pulse) for pulse in pulses]
    return [live.pack(replace(base, run=run, samples=tuple(samples[max(0, n - repeat) : n + 1][::-1])))
            for n in range(len(samples))]


def read(reader: live.Reader, messages) -> list[int]:
    return [sample.pulse for data in messages for sample in reader.accept(data)]


def test_a_dropped_message_costs_nothing():
    sent = stream(range(1, 1001))
    reader = live.Reader()
    assert read(reader, (data for n, data in enumerate(sent) if n % 5 != 2)) == list(range(1, 1001))
    assert (reader.lost, reader.restarts) == (0, 0)
    reader = live.Reader()
    assert read(reader, sent[:500] + sent[505:]) == [*range(1, 501), *range(502, 1001)]
    assert (reader.lost, reader.restarts) == (1, 0)


def test_pulses_the_tracker_had_no_sample_for_count_as_lost():
    reader = live.Reader()
    assert read(reader, stream([10, 11, 15, 16])) == [10, 11, 15, 16]
    assert reader.lost == 3


def test_a_message_twice_or_out_of_order_gives_nothing_again():
    sent = stream(range(1, 11))
    reader = live.Reader()
    assert read(reader, [*sent[:8], sent[7], sent[3], *sent[8:]]) == list(range(1, 11))
    assert reader.lost == 0


def test_a_new_run_number_starts_over():
    reader = live.Reader()
    assert read(reader, stream([900], run=7)) == [900]
    assert read(reader, stream([3], run=8)) == [3]
    assert (reader.restarts, reader.lost) == (1, 0)


def test_a_late_message_of_the_run_before_is_dropped():
    old, new = stream(range(898, 902), run=7), stream([3, 4], run=8)
    reader = live.Reader()
    assert read(reader, [*old[:3], new[0], old[3], new[1]]) == [898, 899, 900, 3, 4]
    assert (reader.restarts, reader.lost) == (1, 0)


def test_a_refused_message_changes_nothing():
    sent = stream(range(1, 4))
    reader = live.Reader()
    read(reader, sent[:1])
    with pytest.raises(FormatError):
        reader.accept(patched(sent[2], 20, "I", 99)[:-1])
    assert read(reader, sent[1:]) == [2, 3]
    assert (reader.lost, reader.restarts) == (0, 0)
