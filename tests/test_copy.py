"""From the recording PC to the lab's storage: at every moment an original or a checked copy of everything recorded is there,
whatever goes wrong and wherever.

The recordings are the C++ recorder's own, made by `xgaze_record_tool` (one of them killed over it). `xgaze_copy_tool` is
`xgaze-copy` with something going wrong at one call of the system that the test names (`tests/cpp/copy_tool.cpp`). Whether a
copy is good is asked of Python's own reading, which shares no code with the program."""

from __future__ import annotations

import fcntl
import json
import os
import pickle
import re
import resource
import shutil
import signal
import subprocess
import sys
import time
import zlib
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path, PurePosixPath

import numpy as np
import pictures
import pytest
import sessions
from pictures import program

from wl_xgaze import cameras, files, live, packed, rawvideo
from wl_xgaze.rawvideo import Eye

WIDE = HIGH = 24


# What there is to copy -------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Bench:
    """A drive of the recording PC with one session on it, `pc/one`, and the lab's storage, marked, `lab`."""

    at: Path

    @property
    def pc(self) -> Path:
        return self.at / "pc" / "one"

    @property
    def lab(self) -> Path:
        return self.at / "lab"

    @property
    def to(self) -> Path:
        return self.lab / "animal" / "one"

    def copy(self, *more, tool="xgaze-copy", from_=None, to=None, timeout=60, **env) -> subprocess.CompletedProcess:
        return subprocess.run([program(tool), "--from", from_ or self.pc, "--to", to or self.to, *map(str, more)],
                              capture_output=True, text=True, timeout=timeout, env={**os.environ, **{k: str(v) for k, v in env.items()}})

    def here(self) -> dict[str, bytes]:
        return recorded(self.pc)

    def session(self, number: int, where: str) -> files.Session:
        """As it is read on the recording PC, or on the lab's storage."""
        return files.open(self.at / "session" / "xeyes" / str(number), self.at / {"pc": "pc", "lab": "lab/animal"}[where])


def recorded(folder: Path) -> dict[str, bytes]:
    """The files that hold what was recorded, as they are on the recording PC: "1/video/left-0001.ximg"."""
    return {str(p.relative_to(folder)): p.read_bytes() for p in sorted(folder.rglob("*")) if p.suffix in (".ximg", ".bin")}


def stored(folder: Path) -> dict[str, bytes]:
    """The same, under the same names, of every copy on the lab's storage that has its own name. One that cannot be read is empty."""
    out = {}
    for path in folder.rglob("*"):
        name = path.relative_to(folder)
        if path.suffix == ".bin":
            out[str(name)] = path.read_bytes()
        elif path.suffix == ".ximz":
            try:
                out[str(name.with_suffix(".ximg"))] = b"".join(packed.blocks(path))
            except packed.Damaged:
                out[str(name.with_suffix(".ximg"))] = b""
    return out


def nothing_lost(bench: Bench, all_of_it: dict[str, bytes], *places: Path) -> None:
    """**The one promise.** Each file that was recorded is here as it was, or on the lab's storage as it was."""
    here = bench.here()
    there = [stored(place) for place in places or (bench.to,) if place.is_dir()]
    for name, data in all_of_it.items():
        assert here.get(name) == data or any(one.get(name) == data for one in there), f"{name} is lost"


def all_there(bench: Bench, all_of_it: dict[str, bytes]) -> None:
    assert bench.here() == {} and stored(bench.to) == all_of_it
    assert not list(bench.at.rglob("*.part"))
    for number in bench.pc.iterdir():
        said = json.loads((bench.to / number.name / "storage.json").read_text())
        assert said["copied"]["whole"] is True


def feed(bench: Path, number: int, lines: list[str], minute_s: float) -> list:
    (bench / "pc").mkdir(parents=True, exist_ok=True)
    return [program("xgaze_record_tool"), "feed", bench / "session" / "xeyes", "eyes", bench / "pc", "one",
            "full", "1000", str(WIDE), str(HIGH), str(minute_s)]


def record(bench: Path, number: int, pulses: int, minute_s: float, how="g g", then=()) -> None:
    lines = [f"{p} {how}" for p in range(pulses)] + list(then)
    subprocess.run(feed(bench, number, lines, minute_s), input="\n".join(lines), text=True, check=True, capture_output=True, timeout=60)


def record_and_kill(bench: Path, number: int, pulses: int, minute_s: float) -> None:
    """A recorder that is gone in the middle: its last video files and its patches have no sum, and `closed` stays null."""
    run = subprocess.Popen(feed(bench, number, [], minute_s), stdin=subprocess.PIPE, text=True)
    try:
        run.stdin.write("".join(f"{p} g g\n" for p in range(pulses)) + "settled\n")
        run.stdin.flush()
        there = wait_for_its_files(bench, number)
    finally:
        run.kill()
        run.wait()
        run.stdin.close()
    os.truncate(there[2], there[2].stat().st_size - 100)  # in the middle of an image, as a power cut leaves it


def wait_for_its_files(bench: Path, number: int) -> list[Path]:
    video = bench / "pc" / "one" / str(number) / "video"
    there = [video / "left-0001.json", video / "right-0001.json", video / "left-0002.ximg", video / "right-0002.ximg", video.parent / "patches.bin"]

    def rows() -> int:
        return len(files.open(bench / "session" / "xeyes" / str(number)).rows)

    # And rows enough for the tests' row 20: they go to live.bin on a thread of their own, and once on Linux none was there yet.
    until(lambda: all(path.is_file() and path.stat().st_size for path in there) and rows() > 20)
    return there


def until(there, seconds=20.0):
    end = time.monotonic() + seconds
    while not there():
        assert time.monotonic() < end
        time.sleep(0.002)


@pytest.fixture(scope="module")
def made(tmp_path_factory) -> Bench:
    """Two recordings of one session: the first was killed, the second ended in order. Nobody changes it."""
    at = tmp_path_factory.mktemp("made")
    record_and_kill(at, 1, 400, 0.25)
    record(at, 2, 200, 0.1)
    marked(at / "lab")
    return Bench(at)


@pytest.fixture(scope="module")
def ended(tmp_path_factory) -> Bench:
    """As `made`, and wl-xcon said as the second closed that the session is over: its `session_over` line."""
    at = tmp_path_factory.mktemp("ended")
    record_and_kill(at, 1, 400, 0.25)
    record(at, 2, 200, 0.1, then=["over console"])
    marked(at / "lab")
    return Bench(at)


@pytest.fixture(scope="module", params=["closed", pytest.param("killed", marks=pytest.mark.long)])
def small(request, tmp_path_factory) -> Bench:
    """One recording, for what is done a hundred times: closed, with one video file for each eye, or one whose program was killed."""
    at = tmp_path_factory.mktemp("small")
    if request.param == "closed":
        record(at, 1, 40, 60)
    else:
        record_and_kill(at, 1, 400, 0.25)
    marked(at / "lab")
    return Bench(at)


def marked(lab: Path) -> None:
    lab.mkdir()
    subprocess.run([program("xgaze-copy"), "--mark", lab], check=True, capture_output=True)


def fresh(bench: Bench, at: Path) -> Bench:
    shutil.copytree(bench.at, at, dirs_exist_ok=True)
    return Bench(at)


@pytest.fixture
def bench(made, tmp_path) -> Bench:
    return fresh(made, tmp_path)


@pytest.fixture
def few(small, tmp_path) -> Bench:
    return fresh(small, tmp_path)


# There and back -----------------------------------------------------------------------------------------------


def first_block_version(path: Path) -> int:
    with packed.zstd.open(path, "rb") as file:
        return packed._HEAD.unpack(file.read(packed._HEAD.size))[1]


def test_a_round_trip_is_bit_for_bit(bench):
    """Of a recording that was closed and one whose program was killed; and read there as it was read here."""
    before = bench.here()
    assert len(before) == 10 and all(before.values())
    was = {n: bench.session(n, "pc") for n in (1, 2)}
    rows = {(n, eye): [(i.pulse, i.frame, i.camera_ns, i.pixels) for i in was[n].video(eye)] for n in was for eye in Eye}
    patches = {n: [pickle.dumps(was[n].patches(k)) for k in (0, 20, -1)] for n in was}
    said = {n: was[n].check() for n in was}
    run = bench.copy()
    assert run.returncode == 0, run.stdout + run.stderr
    assert "1 was never closed" in run.stdout and "2 was never closed" not in run.stdout
    assert f"checked {len(before)} files" in run.stdout and f"removed {len(before)} here; kept 0" in run.stdout
    all_there(bench, before)
    for n in was:
        there = bench.session(n, "lab")
        assert {(n, eye): [(i.pulse, i.frame, i.camera_ns, i.pixels) for i in there.video(eye)] for eye in Eye} == {
            (n, eye): rows[n, eye] for eye in Eye}
        assert [pickle.dumps(there.patches(k)) for k in (0, 20, -1)] == patches[n]
        assert there.check() == [line.replace(".ximg", ".ximz") for line in said[n]]
    assert said[2] == [] and any("not finished" in line for line in said[1])
    for path in bench.to.rglob("*.ximz"):
        about = json.loads(path.with_suffix(".json").read_text())
        data = before[str(path.relative_to(bench.to).with_suffix(".ximg"))]
        assert (about["bytes"], about["crc32"]) == (len(data), f"0x{zlib.crc32(data):08x}")
        assert about["packed"]["bytes"] == path.stat().st_size
        assert about["packed"]["version"] == first_block_version(path) == packed.FORMAT_VERSION_DEEP, "raw video of version 2, packed in 1"
        assert ("sum_taken" in about) == ("images" not in about)  # only what a killed program left unfinished


def test_the_pc_says_where_its_files_went(bench):
    """What stays here says that the rest was moved, not that it is missing."""
    bench.copy()
    session = bench.session(2, "pc")
    wrong = session.check()
    assert wrong and all("lab's storage" in line for line in wrong), wrong
    with pytest.raises(files.FormatError, match="lab's storage"):
        list(session.video(Eye.LEFT))
    with pytest.raises(files.FormatError, match="lab's storage"):
        session.patches(0)
    assert {line["file"] for line in session.copies if line["event"] == "checked"} == session.moved and len(session.moved) == 5


def test_one_recordings_own_folder_is_enough(bench):
    before = bench.here()
    run = bench.copy(from_=bench.pc / "2", to=bench.to / "2")
    assert run.returncode == 0, run.stdout
    assert {name for name in bench.here()} == {name for name in before if name.startswith("1/")}
    nothing_lost(bench, before)


def test_kept_when_asked_and_gone_at_the_next_run(bench):
    before = bench.here()
    run = bench.copy("--keep")
    assert run.returncode == 0 and "removed 0 here" in run.stdout
    assert bench.here() == before == stored(bench.to)
    run = bench.copy()
    assert run.returncode == 0 and "Copying took 0.000 s" in run.stdout, run.stdout  # the copies that are there are checked again
    all_there(bench, before)
    run = bench.copy()  # with nothing left to do it says so, and all is well
    assert run.returncode == 0 and "checked 0 files" in run.stdout


# On the way -----------------------------------------------------------------------------------------------------


def calls(bench: Bench, at: Path) -> list[tuple[str, str]]:
    """Every call that changes a drive, in order, of a run in which nothing goes wrong."""
    trace = at / "trace"
    run = bench.copy(tool="xgaze_copy_tool", XGAZE_TRACE=trace)
    assert run.returncode == 0, run.stdout + run.stderr
    return [tuple(line.split(" ", 2)[1:]) for line in trace.read_text().splitlines()]


@pytest.fixture(scope="module")
def steps(small, tmp_path_factory) -> list[tuple[str, str]]:
    at = tmp_path_factory.mktemp("steps")
    return calls(fresh(small, at / "bench"), at)


def test_a_copy_damaged_on_the_way_is_caught(small, steps, tmp_path):
    """One bit of one write to the lab's storage, at each write in turn: the original stays, it is said, and the next try works."""
    tried = 0
    for at, (call, path) in enumerate(steps, 1):
        if call != "write" or "/lab/" not in path:
            continue
        bench = fresh(small, tmp_path / str(at))
        before = bench.here()
        run = bench.copy(tool="xgaze_copy_tool", XGAZE_AT=at, XGAZE_DO="flip")
        assert run.returncode == 1, (path, run.stdout)
        nothing_lost(bench, before)
        assert stored(bench.to).items() <= before.items(), "a bad copy has a name of its own"
        data = path.endswith(".part") and ".json." not in path
        events = [json.loads(line) for line in (bench.pc / "1" / "copies.jsonl").read_text().splitlines()]
        if data:
            kept = [line for line in events if line["event"] == "kept"]
            assert len(kept) == 1 and "damaged on the lab's storage" in kept[0]["why"], events
            assert f"1/{kept[0]['file']}" in bench.here()
            assert "KEPT 1/" in run.stdout
        else:
            assert "does not give back what was written" in run.stdout
        assert bench.copy().returncode == 0
        all_there(bench, before)
        tried += 1
    assert tried >= 8


def killed(small: Bench, folder: Path, at: int, do: str) -> None:
    bench = fresh(small, folder)
    before = bench.here()
    run = bench.copy(tool="xgaze_copy_tool", XGAZE_AT=at, XGAZE_DO=do)
    assert run.returncode == -signal.SIGKILL, run.stdout
    nothing_lost(bench, before)
    if bench.here() and (bench.to / "1" / "storage.json").is_file():
        assert "the copying to this storage has not come to its end. Run `xgaze-copy` again" in bench.session(1, "lab").check()
    run = bench.copy()
    assert run.returncode == 0, run.stdout + run.stderr
    all_there(bench, before)
    shutil.rmtree(folder)


def each(work, over) -> None:
    with ThreadPoolExecutor(2) as pool:
        for done in [pool.submit(work, *one) for one in over]:
            done.result()


def test_nothing_is_removed_before_its_copy_is_checked(small, steps, tmp_path):
    """Killed before each call that changes a drive, and halfway through each write. Then run again, and all is there."""
    over = [(small, tmp_path / f"{at}", at, "kill") for at in range(1, len(steps) + 1)]
    over += [(small, tmp_path / f"{at}h", at, "half") for at, (call, _) in enumerate(steps, 1) if call == "write"]
    assert len(steps) > 50
    each(killed, over)


def test_what_is_on_the_drive_is_there_before_the_original_goes(steps):
    """Against a power cut, which takes whatever was not synced: before each original goes, its copy, its description and both
    their names were synced, and nothing was written to any of them since."""
    removed = [k for k, (call, path) in enumerate(steps) if call == "unlinkat" and "/pc/" in path]
    assert len(removed) in (3, 5)
    for k in removed:
        name = Path(steps[k][1]).name
        there = {"patches.bin": ["patches.bin", "storage.json"]}.get(name, [name.replace(".ximg", ".ximz"), name.replace(".ximg", ".json")])
        for one in there:
            named = max(j for j in range(k) if steps[j][0] == "renameat" and Path(steps[j][1]).name == one and "/lab/" in steps[j][1])
            folder = str(Path(steps[named][1]).parent)
            assert ("fsync", folder) in steps[named:k], one
            parts = [j for j in range(named) if Path(steps[j][1]).name.startswith(one + ".")]
            last_write = max(j for j in parts if steps[j][0] == "write")
            assert any(steps[j][0] == "fsync" for j in parts if j > last_write), one


# The lab's storage goes away ---------------------------------------------------------------------------------------


def test_no_destination_keeps_everything(bench):
    """Not there; there, but only the empty folder it is mounted on; a folder that nobody marked."""
    before = bench.here()
    bench.lab.rename(bench.at / "away")
    for make in (lambda: None, bench.lab.mkdir, lambda: bench.to.mkdir(parents=True)):
        make()
        run = bench.copy()
        assert run.returncode == 1 and "Is the storage mounted?" in run.stderr, run.stderr
        assert "nothing was copied and nothing removed" in run.stderr
        assert bench.here() == before
        assert not [p for p in bench.lab.rglob("*") if p.is_file()]
    shutil.rmtree(bench.lab)
    (bench.at / "away").rename(bench.lab)
    assert bench.copy().returncode == 0
    all_there(bench, before)


@pytest.mark.parametrize("other", ["empty", "marked"])
def test_another_storage_under_the_same_name_gets_nothing_removed(small, steps, tmp_path, other):
    """The storage vanishes before each call in turn, and another folder has its name: an empty one, as a drive that is not
    mounted leaves, or another that is marked. From then on no original goes, but the one that was being removed just then."""
    said = []

    def one(at, call, path):
        bench = fresh(small, tmp_path / str(at))
        before = bench.here()
        (bench.at / "other").mkdir()
        if other == "marked":
            subprocess.run([program("xgaze-copy"), "--mark", bench.at / "other"], check=True, capture_output=True)
        trace = bench.at / "trace"
        run = bench.copy(tool="xgaze_copy_tool", XGAZE_AT=at, XGAZE_DO="swap", XGAZE_ONE=bench.lab, XGAZE_OTHER=bench.at / "other", XGAZE_TRACE=trace)
        nothing_lost(bench, before, bench.at / "lab.gone" / "animal" / "one")
        after = [line.split(" ", 2)[1:] for line in trace.read_text().splitlines()][at - 1:]
        removed = [k for k, (call, path) in enumerate(after) if call == "unlinkat" and "/pc/" in path]
        # The last look at the storage comes before the line in copies.jsonl: two calls, and then the original goes.
        assert len(removed) <= 1 and all(k <= 2 for k in removed), (at, after)
        if bench.here():
            assert run.returncode == 1 and "STOPPED" in run.stdout, run.stdout
        said.append(run.stdout)

    # The two share the steps between them, but for those where it matters most.
    each(one, [(at, *step) for at, step in enumerate(steps, 1) if at % 2 == (other == "empty") or step[0] == "unlinkat"])
    assert any("under the lab's storage's name there is another folder now" in text for text in said)


def test_another_drive_at_the_same_place_is_known_by_its_mark(few):
    """The first folder of every drive can have the same number. Then only the mark tells them apart."""
    before = few.here()
    (few.at / "other").write_text(json.dumps({"format": "xeyes-lab-storage", "id": "another"}))
    run = few.copy(tool="xgaze_copy_tool", XGAZE_AT=8, XGAZE_DO="swap", XGAZE_ONE=few.lab / "xeyes-lab-storage.json", XGAZE_OTHER=few.at / "other")
    assert run.returncode == 1 and "there is another folder now" in run.stdout, run.stdout
    assert few.here() == before


def test_a_copy_that_somebody_replaces_is_noticed(few, steps):
    """Checked, named, and then another file has its name: the original stays."""
    before = few.here()
    copy = few.to / "1" / "video" / "left-0001.ximz"
    (few.at / "other").write_bytes(b"not it")
    named = next(k for k, (call, path) in enumerate(steps, 1) if call == "renameat" and path.endswith("video/left-0001.ximz"))
    run = few.copy(tool="xgaze_copy_tool", XGAZE_AT=named + 1, XGAZE_DO="swap", XGAZE_ONE=copy, XGAZE_OTHER=few.at / "other")
    assert run.returncode == 1 and "the copy that was checked is not where it was put" in run.stdout, run.stdout
    assert few.here()["1/video/left-0001.ximg"] == before["1/video/left-0001.ximg"]


def test_a_storage_that_fills_keeps_the_rest(small, steps, tmp_path):
    """No room from some write on: it stops, says why, leaves no half copy under any name, and goes on once there is room."""
    writes = [at for at, (call, path) in enumerate(steps, 1) if call == "write" and "/lab/" in path]
    for at in writes:
        bench = fresh(small, tmp_path / str(at))
        before = bench.here()
        run = bench.copy(tool="xgaze_copy_tool", XGAZE_AT=at, XGAZE_DO="full")
        assert run.returncode == 1 and "the lab's storage is full" in run.stdout, run.stdout
        assert not list(bench.lab.rglob("*.part"))
        nothing_lost(bench, before)
        assert bench.copy().returncode == 0
        all_there(bench, before)


# Never one that is not ours to remove ----------------------------------------------------------------------------------


def test_an_original_that_changes_stays(small, steps, tmp_path):
    """One byte of it, its times set back, before each call in turn. Whatever was read of it, what is there now was not.

    Where nobody took its sum while it was recorded, a change before it was first read is what was recorded, for all anybody knows."""
    name = "left-0002" if (small.pc / "1" / "video" / "left-0002.ximg").is_file() else "left-0001"

    stayed = []

    def one(at, call, path):
        bench = fresh(small, tmp_path / str(at))
        target = bench.pc / "1" / "video" / f"{name}.ximg"
        was = target.read_bytes()
        run = bench.copy(tool="xgaze_copy_tool", XGAZE_AT=at, XGAZE_DO="touch", XGAZE_ONE=target)
        gone = next(k for k, (c, p) in enumerate(steps, 1) if c == "unlinkat" and p.endswith(f"/pc/one/1/video/{name}.ximg"))
        if target.is_file():
            assert target.read_bytes() != was and run.returncode == 1, (at, run.stdout)
            assert f"KEPT 1/video/{name}.ximg" in run.stdout
            stayed.append(at)
        elif at < gone:
            there = stored(bench.to)[f"1/video/{name}.ximg"]
            assert name == "left-0002" and there != was and zlib.crc32(there[:-1] + bytes([there[-1] ^ 1])) == zlib.crc32(was), at

    each(one, [(at, *step) for at, step in enumerate(steps, 1)])
    assert len(stayed) > 10


def test_an_original_that_is_damaged_stays_and_is_said(bench):
    """Damaged before it was ever read: its sum is not the recorded one, and no copy is called good."""
    target = bench.pc / "2" / "video" / "left-0001.ximg"
    data = bytearray(target.read_bytes())
    data[1000] ^= 1
    target.write_bytes(data)
    before = bench.here()
    run = bench.copy()
    assert run.returncode == 1 and "KEPT 2/video/left-0001.ximg: it is damaged here" in run.stdout
    assert bench.here() == {"2/video/left-0001.ximg": bytes(data)}
    nothing_lost(bench, before)
    assert not (bench.to / "2" / "video" / "left-0001.ximz").exists()
    assert json.loads((bench.to / "2" / "storage.json").read_text())["copied"]["whole"] is False
    assert json.loads((bench.to / "1" / "storage.json").read_text())["copied"]["whole"] is True
    target.write_bytes(data[:-10])
    run = bench.copy()
    assert run.returncode == 1 and "not the" in run.stdout and target.is_file()


def test_an_original_that_is_misread_once_is_no_copys_measure(bench):
    """One bit comes wrong from the drive, the first time. Where a sum was recorded, that says so; where none was, a second reading."""
    before = bench.here()
    for name, says in (("2/video/left-0001.ximg", "it is damaged here"), ("1/video/left-0002.ximg", "read twice, it was not the same")):
        one = name[0]
        run = bench.copy("--keep", from_=bench.pc / one, to=bench.to / one, tool="xgaze_copy_tool", XGAZE_DO="misread", XGAZE_ONE=(bench.pc / name).resolve())
        assert run.returncode == 1 and f"KEPT {name[2:]}: {says}" in run.stdout, run.stdout
    assert bench.here() == before
    assert bench.copy().returncode == 0
    all_there(bench, before)


def test_a_copy_that_is_gone_is_not_called_there(bench):
    """Copied, checked, removed here, and then lost there: the next run says so."""
    bench.copy()
    (bench.to / "2" / "video" / "right-0001.ximz").unlink()
    run = bench.copy()
    assert run.returncode == 1 and "KEPT 2/video/right-0001.ximg: it is not here, and no checked copy" in run.stdout
    assert any("right" in line for line in bench.session(2, "lab").check())


def test_the_reader_names_what_is_wrong_with_a_copy(bench):
    """On the lab's storage: a copy that is damaged, one that has no description, one that was never checked."""
    bench.copy()
    video = bench.to / "2" / "video"
    data = bytearray((video / "left-0001.ximz").read_bytes())
    data[len(data) // 2] ^= 1
    (video / "left-0001.ximz").write_bytes(data)
    (video / "right-0001.json").unlink()
    (video / "right-0002.ximz.0123abcd.part").write_bytes(b"")
    wrong = bench.session(2, "lab").check()
    assert any(re.match("left-0001.ximz: damaged: ", line) for line in wrong)
    assert "right-0001.ximz: a copy without its description: the copying was stopped. Run `xgaze-copy` again" in wrong
    assert "right-0002.ximz.0123abcd.part: never finished, or a copy that was never checked. Not used" in wrong
    (video / "left-0002.ximz").write_bytes((video / "left-0001.ximz").read_bytes()[:40])
    with pytest.raises(packed.Damaged):
        list(packed.blocks(video / "left-0002.ximz"))


@pytest.mark.parametrize("block, why", [
    (packed._HEAD.pack(b"XIMZ", 0, 0, 0, 0, 100) + bytes(10), "cut short"),
    (packed._HEAD.pack(b"XIMZ", 0, 1, 4, 3, 60) + bytes(48 + 12 + 11), "cut short"),
    (packed._HEAD.pack(b"XIMZ", 0, 1, 4, 3, 61) + bytes(48 + 12 + 12), "does not add up"),
    (packed._HEAD.pack(b"XIMZ", 2, 0, 0, 0, 10) + bytes(10), "no packed video of version 0"),
    (packed._HEAD.pack(b"XIMZ", 1, 0, 0, 0, 10) + bytes(10), "does not add up"),  # bytes as they were are of version 0
    (packed._HEAD.pack(b"XIMZ", 1, 2, 4, 3, 2 * (72 + 5) + 1) + bytes(2 * 72 + 3 * 5), "does not add up"),
    (packed._HEAD.pack(b"XIMZ", 1, 2, 4, 3, 2 * (72 + 5)) + bytes(2 * 72 + 2 * 5), "cut short"),
    (packed._HEAD.pack(b"XIMG", 0, 0, 0, 0, 10) + bytes(10), "no packed video of version 0"),
    (b"XIMZ", "cut short"),
])
def test_a_sound_frame_with_a_wrong_block_is_damaged(tmp_path, block, why):
    (tmp_path / "a.ximz").write_bytes(packed.zstd.compress(block))
    with pytest.raises(packed.Damaged, match=why):
        list(packed.blocks(tmp_path / "a.ximz"))


def test_a_bad_copy_from_before_is_not_believed(bench):
    """Every file there already from a run that kept the originals, and one bit of one copy turned over since."""
    before = bench.here()
    bench.copy("--keep")
    copy = bench.to / "2" / "video" / "right-0001.ximz"
    data = bytearray(copy.read_bytes())
    data[len(data) // 2] ^= 1
    copy.write_bytes(data)
    run = bench.copy()
    assert run.returncode == 0 and "2/video/right-0001.ximg: the copy that is there is not what was recorded" in run.stdout
    all_there(bench, before)


def test_no_link_is_followed(bench):
    """A video file, the video folder, or the copy's folder that is a link: what it points at stays as it is."""
    outside = bench.at / "outside"
    outside.mkdir()
    real = bench.pc / "2" / "video" / "left-0001.ximg"
    (outside / "left-0001.ximg").write_bytes(real.read_bytes())
    real.unlink()
    real.symlink_to(outside / "left-0001.ximg")
    run = bench.copy()
    assert run.returncode == 1 and "KEPT 2/video/left-0001.ximg: it is a link" in run.stdout, run.stdout
    assert (outside / "left-0001.ximg").is_file() and real.is_symlink()
    video = bench.pc / "2" / "video"
    video.rename(outside / "video")
    video.symlink_to(outside / "video")
    left_alone(bench, "2/video cannot be looked at, so nothing says of which version it is: it is a link, and those are not followed")
    assert (outside / "video" / "left-0001.ximg").is_symlink()


def test_a_link_on_the_lab_s_storage_is_not_followed(bench):
    before = bench.here()
    (bench.at / "outside").mkdir()
    (bench.lab / "animal").symlink_to(bench.at / "outside")
    left_alone(bench, "it is a link, and those are not followed")
    assert bench.here() == before and not list((bench.at / "outside").iterdir())


def test_what_is_no_recordings_is_left(bench):
    before = bench.here()
    for name in ("notes.txt", "2/video/left-0001.mp4", "2/video/more.ximg", "old/left-0001.ximg"):
        (bench.pc / name).parent.mkdir(exist_ok=True)
        (bench.pc / name).write_text("mine")
    run = bench.copy()
    assert run.returncode == 0
    for name in ("notes.txt", "2/video/left-0001.mp4", "2/video/more.ximg", "old/left-0001.ximg"):
        assert (bench.pc / name).read_text() == "mine"
    assert "2/video/more.ximg" in run.stdout and stored(bench.to) == before


def test_another_recordings_place_is_not_taken(bench):
    """On the lab's storage another recording, or anything at all, has the place: that recording stays, the other one goes."""
    before = bench.here()
    (bench.to / "2").mkdir(parents=True)
    other = {"format": "xeyes-storage", "version": 1, "recording": "another", "copied": {"whole": True}}
    (bench.to / "2" / "storage.json").write_text(json.dumps(other))
    run = bench.copy()
    assert run.returncode == 1 and "another recording has this place" in run.stdout
    assert json.loads((bench.to / "2" / "storage.json").read_text()) == other
    assert set(bench.here()) == {name for name in before if name.startswith("2/")}
    (bench.to / "2" / "storage.json").rename(bench.to / "2" / "something")
    run = bench.copy()
    assert run.returncode == 1 and "something else has this place" in run.stdout
    assert set(bench.here()) == {name for name in before if name.startswith("2/")}


def test_the_wrong_way_round_is_refused(bench):
    """From the lab's storage nothing is ever taken; nor into itself."""
    before = bench.here()
    assert bench.copy("--keep").returncode == 0
    marked(bench.at / "two")
    there = stored(bench.to)
    for from_, to in ((bench.to, bench.at / "two" / "one"), (bench.pc, bench.lab)):
        run = bench.copy(from_=from_, to=to)
        assert run.returncode == 1 and "nothing removed" in run.stderr, run.stdout
    marked(bench.pc / "lab")
    run = bench.copy(to=bench.pc / "lab" / "one")
    assert run.returncode == 1 and "lies in the folder that is to be copied" in run.stderr, run.stderr
    shutil.rmtree(bench.pc / "lab")
    subprocess.run([program("xgaze-copy"), "--mark", bench.at], check=True, capture_output=True)
    run = bench.copy(to=bench.at / "pc" / "one" / "copy")
    assert run.returncode == 1 and "marked as the lab's storage" in run.stderr, run.stderr
    assert bench.here() == before and stored(bench.to) == there


# While a session runs -----------------------------------------------------------------------------------------------


@contextmanager
def recording(bench: Bench, number: int):
    """A real recorder with its session open."""
    run = subprocess.Popen(feed(bench.at, number, [], 60), stdin=subprocess.PIPE, text=True, stdout=subprocess.DEVNULL)
    try:
        run.stdin.write("0 g g\nsettled\n")
        run.stdin.flush()
        # What the copier reads of it: storage.json, which says what the recording is and that it was never closed. The lock that refuses a
        # copy meanwhile is taken before any file is made. live.json as well, the last thing the recorder writes before it begins.
        until(lambda: (bench.pc / str(number) / "storage.json").is_file() and (bench.at / "session" / "xeyes" / str(number) / "live.json").is_file())
        yield run
    finally:
        run.kill()
        run.wait()
        run.stdin.close()


def test_never_during_a_session(bench):
    """Refused while a recorder is at the same session, or at another on that drive. Killed, it is no longer in the way."""
    before = bench.here()
    with recording(bench, 3):
        for from_, to in ((bench.pc, bench.to), (bench.pc / "2", bench.to / "2"), (bench.pc / "3", bench.to / "3")):
            run = bench.copy(from_=from_, to=to)
            assert run.returncode == 1 and "a session is being recorded on this drive" in run.stderr, run.stdout + run.stderr
        assert bench.here().items() >= before.items() and not bench.to.exists()
    with open_folder(bench.pc / "3") as beside:  # and if it has only its own folder's
        fcntl.flock(beside, fcntl.LOCK_SH)
        for from_, to in ((bench.pc, bench.to), (bench.pc / "2", bench.to / "2")):
            assert "a session is being recorded on this drive" in bench.copy(from_=from_, to=to).stderr
    run = bench.copy()
    assert run.returncode == 0, run.stdout + run.stderr
    nothing_lost(bench, before)
    assert bench.here() == {} and "3 was never closed" in run.stdout


def test_a_session_that_begins_stops_the_copying(small, steps, tmp_path):
    """Before each call in turn. No original goes after it, but the one whose removing was the next call."""

    def one(at, call, path):
        bench = fresh(small, tmp_path / str(at))
        before = bench.here()
        trace = bench.at / "trace"
        run = bench.copy(tool="xgaze_copy_tool", XGAZE_AT=at, XGAZE_DO="lock", XGAZE_ONE=bench.at / "pc", XGAZE_TRACE=trace)
        nothing_lost(bench, before)
        after = [line.split(" ", 2)[1:] for line in trace.read_text().splitlines()][at - 1:]
        assert not [1 for call, path in after[1:] if call == "unlinkat" and "/pc/" in path], (at, after)
        if bench.here():
            assert run.returncode == 1 and "a session has begun on this drive" in run.stdout, run.stdout

    each(one, [(at, *step) for at, step in enumerate(steps, 1)])


def test_two_copies_at_once_do_not_meet(bench):
    """The second is refused while the first has the recording; and all that was recorded is there at the end."""
    before = bench.here()
    for _ in range(5):
        runs = [subprocess.Popen([program("xgaze-copy"), "--from", bench.pc, "--to", bench.to], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
                for _ in range(2)]
        try:
            said = [run.communicate(timeout=60)[0] for run in runs]
        finally:
            for run in runs:
                run.kill()
        nothing_lost(bench, before)
        assert all(run.returncode == 0 or "another copy is running" in text for run, text in zip(runs, said, strict=True)), said
    if bench.here():
        assert bench.copy().returncode == 0
    all_there(bench, before)
    with open_folder(bench.pc / "1") as folder:
        fcntl.flock(folder, fcntl.LOCK_EX)
        assert "another copy is running" in bench.copy().stderr


@contextmanager
def open_folder(path: Path):
    fd = os.open(path, os.O_RDONLY)
    try:
        yield fd
    finally:
        os.close(fd)


# The session's DONE -------------------------------------------------------------------------------------------------


@pytest.fixture
def over(ended, tmp_path) -> Bench:
    return fresh(ended, tmp_path)


def session_of(bench: Bench) -> Path:
    return bench.at / "session" / "xeyes"


def test_recordings_json_holds_the_record(over):
    """What the first DONE held, now in its own file: each number, the session and storage fields, and the sums of the patches and packed video as
    they lie on the lab's storage, taken again by Python's own BLAKE3."""
    before = over.here()
    run = over.copy("--session", session_of(over))
    assert run.returncode == 0, run.stdout + run.stderr
    assert "DONE written" in run.stdout
    all_there(over, before)
    said = files.recordings_json(session_of(over))
    assert (said["format"], said["version"], said["sums"].split(",")[0]) == ("xeyes-recordings", 1, "BLAKE3")
    assert said["storage"]["root"] == str(over.lab.resolve()) and said["session_folder"] == str(session_of(over).resolve())
    one, two = said["recordings"]
    assert (one["state"], one["closed"], two["state"], two["closed"]) == ("whole", False, "whole", True)
    assert one["stored"]["path"] == "animal/one/1"
    assert set(two["session_files"]) == {p.name for p in (session_of(over) / "2").iterdir()}
    assert set(two["stored"]["files"]) == {"patches.bin", *(f"video/{p.name}" for p in (over.to / "2" / "video").glob("*.ximz"))}
    for name, sum_ in two["stored"]["files"].items():
        assert sum_["bytes"] == (over.to / "2" / name).stat().st_size
    assert files.check_done(session_of(over), over.lab) == []
    # Each of them is looked at: one bit of one packed file turned over, and it shows.
    video = sorted((over.to / "2" / "video").glob("*.ximz"))[0]
    data = bytearray(video.read_bytes())
    data[-3] ^= 1
    video.write_bytes(data)
    assert files.check_done(session_of(over), over.lab) == [f"animal/one/2/video/{video.name}: not the bytes DONE was written for"]


def test_done_is_a_donemarker(over):
    """wl-xpreproc's shape, read as YAML: four keys in order, a time with its zone, and every file of the folder but DONE with its bytes and BLAKE3."""
    import yaml
    from wl_xgaze import blake3

    assert over.copy("--session", session_of(over)).returncode == 0
    folder = session_of(over)
    text = (folder / "DONE").read_text(encoding="utf-8")
    said = yaml.safe_load(text)
    assert list(said) == ["schema_version", "system", "transfer_finished_at", "files"]
    assert said["schema_version"] == 1 and said["system"] == "xeyes"
    assert text.startswith("schema_version: 1\nsystem: xeyes\n")
    assert isinstance(said["transfer_finished_at"], datetime) and said["transfer_finished_at"].utcoffset() is not None
    assert abs((datetime.now(timezone.utc) - said["transfer_finished_at"]).total_seconds()) < 3600
    on_disk = {p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file() and p.name != "DONE"}
    assert {one["path"] for one in said["files"]} == on_disk and len(said["files"]) == len(on_disk) and "recordings.json" in on_disk
    for one in said["files"]:
        assert list(one) == ["path", "bytes", "blake3"]
        assert not one["path"].startswith("/") and ".." not in PurePosixPath(one["path"]).parts
        path = folder / one["path"]
        assert one["bytes"] == path.stat().st_size and one["blake3"] == blake3.of_file(path) and re.fullmatch(r"[0-9a-f]{64}", one["blake3"])
    # recordings.json was in place first, and is not written again once DONE is there.
    assert (folder / "recordings.json").stat().st_mtime_ns <= (folder / "DONE").stat().st_mtime_ns
    assert files.check_done(folder, over.lab) == []


def test_done_lists_an_unlisted_file_as_a_failure(over):
    assert over.copy("--session", session_of(over)).returncode == 0
    (session_of(over) / "2" / "late.txt").write_text("came after DONE\n")
    assert files.check_done(session_of(over), over.lab) == ["2/late.txt: there, and DONE does not list it"]


def test_done_names_a_missing_file(over):
    assert over.copy("--session", session_of(over)).returncode == 0
    (session_of(over) / "2" / "events.jsonl").unlink()
    assert files.check_done(session_of(over), over.lab) == ["2/events.jsonl: not there"]


def test_done_waits_for_the_session_to_be_over(bench):
    """Every recording whole on the lab's storage, and no word from wl-xcon yet: no DONE. Then it comes, and the next run writes it."""
    run = bench.copy("--session", session_of(bench))
    assert run.returncode == 1 and "wl-xcon has not said that the session is over: recording 2 has no session_over" in run.stdout, run.stdout
    assert not (session_of(bench) / "DONE").exists() and not (session_of(bench) / "recordings.json").exists() and bench.here() == {}
    assert not list(session_of(bench).glob("DONE*"))
    with (session_of(bench) / "2" / "events.jsonl").open("a") as events:
        events.write('{"event":"session_over","who":"console"}\n')
    run = bench.copy("--session", session_of(bench))
    assert run.returncode == 0 and "DONE written" in run.stdout, run.stdout
    assert files.check_done(session_of(bench), bench.lab) == []


def test_done_waits_for_every_recording_to_be_whole_there(over, tmp_path):
    """A file that cannot be read stays here, and so DONE is not written; nor while a recording is not among those copied."""
    video = sorted((over.pc / "2" / "video").glob("*.ximg"))[0]
    video.chmod(0)
    try:
        run = over.copy("--session", session_of(over))
    finally:
        video.chmod(0o644)
    assert run.returncode == 1 and "DONE is not written: not every file is on the lab's storage, checked" in run.stdout, run.stdout
    assert not list(session_of(over).glob("DONE*"))
    run = over.copy("--session", session_of(over), from_=over.pc / "2", to=over.to / "2")
    assert run.returncode == 1 and "DONE is not written: recording 1 " in run.stdout and "is not among those copied here" in run.stdout, run.stdout
    assert not list(session_of(over).glob("DONE*"))
    run = over.copy("--session", session_of(over))
    assert run.returncode == 0 and "DONE written" in run.stdout, run.stdout


def test_done_is_never_written_again(over):
    assert over.copy("--session", session_of(over)).returncode == 0
    done = session_of(over) / "DONE"
    was, inode = done.read_bytes(), done.stat().st_ino
    record = (session_of(over) / "recordings.json").stat()
    run = over.copy("--session", session_of(over))
    assert run.returncode == 0 and "DONE is there already, and is never written again" in run.stdout, run.stdout
    assert (done.read_bytes(), done.stat().st_ino) == (was, inode)
    assert (session_of(over) / "recordings.json").stat().st_ino == record.st_ino
    # Nor one that somebody else put there, whatever it holds.
    done.write_text("not ours\n")
    assert over.copy("--session", session_of(over)).returncode == 0
    assert done.read_text() == "not ours\n" and not list(session_of(over).glob("DONE.*"))


def test_what_a_killed_copy_left_unfinished_is_never_in_done(over):
    """Its unfinished files are taken away before the sums, and one left beside its DONE, the same file, after it."""
    folder = session_of(over)
    for name in ("DONE.1a2b3c4d.part", "recordings.json.0badcafe.part", "session_over.json.12345678.part",
                 "lamp_dim_band.1765900000123456789.json.89abcdef.part"):  # the tracker's, killed while writing it (XY-072)
        (folder / name).write_text("left by a run that was killed\n")
    (folder / "notes.part").write_text("not the copy's\n")
    assert over.copy("--session", folder).returncode == 0
    assert sorted(p.name for p in folder.glob("*.part")) == ["notes.part"]
    assert files.check_done(folder, over.lab) == []
    assert "lamp_dim_band" not in (folder / "DONE").read_text(encoding="utf-8")
    # Killed between DONE's second name and taking the first away: the first is taken away by the next run, and only that.
    os.link(folder / "DONE", folder / "DONE.feedf00d.part")
    (folder / "DONE.0000beef.part").write_text("another file\n")
    run = over.copy("--session", folder)
    assert run.returncode == 0 and "DONE is there already" in run.stdout, run.stdout
    assert not (folder / "DONE.feedf00d.part").exists() and (folder / "DONE.0000beef.part").exists()


def test_done_lists_each_number_and_says_why_one_holds_nothing(over):
    """Numbers 1 to the highest: one with no folder at all, and one whose folder holds no recording."""
    (session_of(over) / "4").mkdir()
    shutil.copytree(session_of(over) / "2", session_of(over) / "2-moved")  # not a number: no recording, but its files are the session's, and DONE lists them
    run = over.copy("--session", session_of(over))
    assert run.returncode == 0, run.stdout + run.stderr
    said = files.recordings_json(session_of(over))
    assert [(one["number"], one["state"]) for one in said["recordings"]] == [(1, "whole"), (2, "whole"), (3, "missing"), (4, "empty")]
    assert said["recordings"][2]["why"].startswith("no folder of this number in the session")
    assert said["recordings"][3]["why"].startswith("its folder holds no live.json")
    assert files.check_done(session_of(over), over.lab) == []


# A session of another version of the files ------------------------------------------------------------------------


def everything(bench: Bench) -> dict[str, tuple | None]:
    """Every file and folder there is, here, in the session and on the lab's storage, with its bytes and when it was last written."""
    return {str(p.relative_to(bench.at)): (p.stat().st_mtime_ns, p.stat().st_ino, p.read_bytes()) if p.is_file() else None for p in sorted(bench.at.rglob("*"))}


def left_alone(bench: Bench, says: str, *more, **how) -> None:
    was = everything(bench)
    run = bench.copy(*more, **how)
    assert run.returncode == 1 and "nothing was copied and nothing removed" in run.stderr and says in run.stderr, run.stdout + run.stderr
    assert everything(bench) == was and not list(bench.at.rglob("DONE"))


#: What the reason says it found, for each of the three ways.
FOUND = {"version": "{old} version 2", "format": "{new} version 1", "both": "{new} version 2"}


def found(how: str, file: str) -> str:
    kind = {"live.json": "files", "storage.json": "storage"}[file]
    return f"{file} is {FOUND[how].format(old=f'xeyes-{kind}', new=f'xgaze-{kind}')}, and this program knows xeyes-{kind} version 1 only"


@pytest.mark.parametrize("how", sessions.OTHER_VERSIONS)
@pytest.mark.parametrize("file", ["live.json", "storage.json"])
def test_copy_leaves_another_versions_session_alone(tmp_path, file, how):
    """A golden recording. Version 2 has rules of its own for what may go and for `DONE`, and this program knows version 1's only."""
    golden, bench = pictures.ROOT / "tests" / "golden" / "files-v1", Bench(tmp_path)
    shutil.copytree(golden / "1000" / "xeyes", session_of(bench))
    shutil.copytree(golden / "storage" / "1000", bench.pc)
    marked(bench.lab)
    path = {"live.json": session_of(bench), "storage.json": bench.pc}[file] / "1" / file
    was = path.read_bytes()
    sessions.of_another_version(path, how)
    left_alone(bench, f"1/{found(how, file)}", "--session", session_of(bench))
    path.write_bytes(was)
    before = bench.here()
    bench.copy("--session", session_of(bench))  # it was the version, and nothing else
    all_there(bench, before)


@pytest.mark.parametrize("file", ["live.json", "storage.json"])
def test_one_recording_of_another_version_stops_the_session(over, file):
    """The first is good, the second is not: the first is not copied either, not even when it is asked for by its own folder."""
    folder = {"live.json": session_of(over), "storage.json": over.pc}[file]
    sessions.of_another_version(folder / "2" / file, "both")
    left_alone(over, f"2/{found('both', file)}", "--session", session_of(over))
    left_alone(over, f"2/{found('both', file)}", "--session", session_of(over), from_=over.pc / "1", to=over.to / "1")
    if file == "storage.json":  # which is looked at without --session too
        left_alone(over, f"2/{found('both', file)}")
        (over.pc / "2").rename(over.pc / "second")  # and in a folder with no number
        left_alone(over, f"second/{found('both', file)}", from_=over.pc / "second")


@pytest.mark.parametrize("text", ["", "{", "[]", "{}", '{"format": "xeyes-files", "version": 1.5}', '{"format": "xeyes-storage", "version": true}', '{"format": "xeyes-files", "version": "1"}', '{"format": "xeyes-storage", "version": null}'])
@pytest.mark.parametrize("file", ["live.json", "storage.json"])
def test_a_file_that_does_not_say_its_version_stops_the_session(over, file, text):
    """Damaged, or without a version: nobody knows by which rules it may go."""
    folder = {"live.json": session_of(over), "storage.json": over.pc}[file]
    (folder / "2" / file).write_text(text)
    left_alone(over, f"2/{file} is damaged", "--session", session_of(over))  # no newer program would know it either


def test_the_tenth_recording_is_looked_at_too(over):
    shutil.copytree(session_of(over) / "2", session_of(over) / "10")
    sessions.of_another_version(session_of(over) / "10" / "live.json", "both")
    left_alone(over, f"10/{found('both', 'live.json')}", "--session", session_of(over))


@contextmanager
def no_way_in(path: Path, how: str):
    """A folder or a file that cannot be looked at, and afterward is as it was."""
    away = path.parent.parent / f"{path.name}-away"  # not beside it, where a file more would be seen
    if how == "mode 000":
        if os.geteuid() == 0:
            pytest.skip("root may read everything")
        was = path.stat().st_mode
        path.chmod(0)
    else:
        path.rename(away)
        if how == "a link":
            path.symlink_to(away)
        elif how == "a plain file":
            path.write_text("")
        else:
            path.mkdir()
    try:
        yield
    finally:
        if how == "mode 000":
            path.chmod(was)
        else:
            path.rmdir() if how == "a folder" else path.unlink()
            away.rename(path)


def not_looked_at(bench: Bench, path: Path, how: str, says: str, *more, **where) -> None:
    """**Only what is not there may be passed over.** Whatever else keeps the program from looking stops it before the first byte, and it
    says why and what to do."""
    was = everything(bench)
    with no_way_in(path, how):
        run = bench.copy(*more, **where)
    assert run.returncode == 1 and "nothing was copied and nothing removed" in run.stderr and says in run.stderr, run.stdout + run.stderr
    assert "Make it so and run this again" in run.stderr and "damaged" not in run.stderr, run.stderr
    assert everything(bench) == was and not list(bench.at.rglob("DONE"))


@pytest.mark.parametrize("how", ["a link", "mode 000", "a plain file"])
@pytest.mark.parametrize("where", ["session", "beside"])
def test_a_folder_that_cannot_be_looked_at_stops_the_session(over, how, where):
    """It may hold another version, as here, and nobody would know."""
    folder = {"session": session_of(over), "beside": over.pc}[where] / "2"
    sessions.of_another_version(folder / {"session": "live.json", "beside": "storage.json"}[where], "both")
    not_looked_at(over, folder, how, f"{folder.resolve()} cannot be looked at", *(("--session", session_of(over)) if where == "session" else ()),
                  from_=over.pc / "1", to=over.to / "1")


@pytest.mark.parametrize("how", ["a link", "mode 000", "a plain file"])
@pytest.mark.parametrize("where", ["2/video here", "2 on the lab's", "2/video on the lab's", "above it on the lab's"])
def test_a_folder_of_the_second_recording_that_cannot_be_looked_at_stops_the_first(over, how, where):
    """Before, the first one's originals went first."""
    if "lab" in where:
        assert over.copy("--keep").returncode == 0
    folder = {"2/video here": over.pc / "2" / "video", "2 on the lab's": over.to / "2", "2/video on the lab's": over.to / "2" / "video",
              "above it on the lab's": over.to}[where]
    says = "2/video cannot be looked at" if "here" in where else f"on the lab's storage, {folder} cannot be looked at"
    not_looked_at(over, folder, how, says, "--session", session_of(over))


@pytest.mark.parametrize("how", ["a link", "mode 000", "a folder"])
@pytest.mark.parametrize("where", ["live.json", "storage.json", "description", "storage.json on the lab's", "description on the lab's"])
def test_a_file_that_cannot_be_read_is_not_called_damaged(over, how, where):
    """It is whole, and only cannot be read: to set it aside on the lab's storage could mean that `DONE` is never written."""
    if "lab" in where:
        assert over.copy("--keep").returncode == 0
    description = sorted((over.pc / "2" / "video").glob("*.json"))[0].name
    path = {"live.json": session_of(over) / "2" / "live.json", "storage.json": over.pc / "2" / "storage.json", "description": over.pc / "2" / "video" / description,
            "storage.json on the lab's": over.to / "2" / "storage.json", "description on the lab's": over.to / "2" / "video" / description}[where]
    says = f"2/{'video/' if 'description' in where else ''}{path.name} could not be read: "
    not_looked_at(over, path, how, ("on the lab's storage, " if "lab" in where else "") + says, "--session", session_of(over))


def test_a_storage_that_cannot_be_read_for_a_moment_is_not_called_damaged(over):
    assert over.copy("--keep").returncode == 0
    was, path = everything(over), (over.to / "2" / "storage.json").resolve()
    run = over.copy(tool="xgaze_copy_tool", XGAZE_DO="unread", XGAZE_ONE=path)
    assert run.returncode == 1 and "2/storage.json could not be read: it cannot be read: Input/output error" in run.stderr, run.stdout + run.stderr
    assert "damaged" not in run.stderr and "run this again" in run.stderr and everything(over) == was


def test_a_damaged_description_keeps_only_its_own_file(over):
    path = sorted((over.pc / "2" / "video").glob("*.json"))[0]
    path.write_text("{")
    run = over.copy("--session", session_of(over))
    assert run.returncode == 1 and f"KEPT 2/video/{path.stem}.ximg: its description is damaged" in run.stdout and not list(over.at.rglob("DONE"))
    assert list(over.here()) == [f"2/video/{path.stem}.ximg"]


@pytest.mark.parametrize("alone", [False, True])
def test_no_done_while_a_recording_is_set_aside(over, alone):
    """Its folder in the session holds no live.json, so nothing there says that a recording is missing."""
    (session_of(over) / "1" / "live.json").unlink()
    (over.pc / "1" / "storage.json").write_text("{")
    (over.pc / "1").rename(over.pc / "1-damaged")
    where = {"from_": over.pc / "2", "to": over.to / "2"} if alone else {}
    run = over.copy("--session", session_of(over), **where)
    assert run.returncode == 1 and "1-damaged was set aside" in run.stdout and not list(over.at.rglob("DONE")), run.stdout + run.stderr


@pytest.mark.parametrize("which", ["other recordings", "only the second is another", "no number to go by", "another session's name"])
def test_another_sessions_folder_stops_the_copy(over, which):
    """`--session` of another day: it would vouch for a version it knows nothing of. Its own live.json here is of version 2."""
    other, where = over.at / "another" / "xeyes", {}
    shutil.copytree(session_of(over), other)

    def change(number: str, **more) -> None:
        path = other / number / "live.json"
        path.write_text(json.dumps(json.loads(path.read_text()) | more))

    if which == "another session's name":
        shutil.rmtree(other / "2")
        for number in "12":
            path = over.pc / number / "storage.json"
            path.write_text(json.dumps(json.loads(path.read_text()) | {"session": "this one"}))
        change("1", session="that one")
    elif which == "no number to go by":
        (over.pc / "2").rename(over.pc / "second")
        where = {"from_": over.pc / "second", "to": over.to / "second"}
        change("1", recording="another-1")
        change("2", recording="another-2")
    else:
        change("2", recording="another-2")
        if which == "other recordings":
            change("1", recording="another-1")
    sessions.of_another_version(session_of(over) / "2" / "live.json", "both")
    left_alone(over, f"{other} is another session's folder", "--session", other, **where)


def test_a_session_folder_that_is_not_one_stops_the_copy(over):
    """Mistyped, or the folder above it: before, all the video went, and only then was it said."""
    left_alone(over, "cannot be opened", "--session", session_of(over).parent / "xeye")
    left_alone(over, "no recording in it, so it is not the session's folder", "--session", session_of(over).parent)


def test_without_session_it_says_what_nobody_looked_at(bench):
    said = "without --session nobody looked at the session's own files"
    assert said in bench.copy("--keep").stdout
    assert said not in bench.copy("--keep", "--session", session_of(bench)).stdout


def test_what_it_says_to_do_about_a_damaged_storage_json_works(over):
    """Set aside, the other recording goes, nothing of this one is touched, and there is no `DONE`."""
    (over.pc / "2" / "storage.json").write_text('{"format": "xeyes-sto')
    run = over.copy("--session", session_of(over))
    assert run.returncode == 1 and "2/storage.json is damaged" in run.stderr and "newer" not in run.stderr
    for part in (f"Nothing is lost while {(over.pc / '2').resolve()} stays", "2-damaged", "DONE is then not written"):
        assert part in run.stderr, run.stderr
    was = recorded(over.pc / "2")
    (over.pc / "2").rename(over.pc / "2-damaged")
    run = over.copy("--session", session_of(over))
    assert run.returncode == 1 and "2-damaged was set aside" in run.stdout and not list(over.at.rglob("DONE")), run.stdout + run.stderr
    assert recorded(over.pc / "2-damaged") == was and set(name.split("/")[0] for name in over.here()) == {"2-damaged"}


def test_what_it_says_to_do_about_a_damaged_live_json_works(over):
    before = over.here()
    (session_of(over) / "2" / "live.json").write_text("{")
    run = over.copy("--session", session_of(over))
    assert run.returncode == 1 and "2/live.json is damaged" in run.stderr and "Without --session the video can be sent all the same" in run.stderr
    run = over.copy()
    assert run.returncode == 0 and not list(over.at.rglob("DONE")), run.stdout + run.stderr
    all_there(over, before)


def test_another_version_is_for_the_newer_program(over):
    sessions.of_another_version(over.pc / "2" / "storage.json", "both")
    said = over.copy().stderr
    assert "with the newer xgaze-copy" in said and "damaged" not in said


@pytest.mark.parametrize("text, says", [(None, "2/storage.json is xgaze-storage version 2"), ("{", "2/storage.json is damaged")])
def test_a_copy_of_another_version_on_the_labs_storage_stops_it(over, text, says):
    """Half copied by a newer program, say: it is not written over, and nothing goes by this version's rules."""
    assert over.copy("--keep").returncode == 0
    if text is None:
        sessions.of_another_version(over.to / "2" / "storage.json", "both")
    else:
        (over.to / "2" / "storage.json").write_text(text)
    left_alone(over, f"on the lab's storage, {says}", "--session", session_of(over))


@pytest.mark.parametrize("where", ["here", "on the lab's storage"])
@pytest.mark.parametrize("change, says", [({"version": 2}, "xeyes-video version 2"), ({"format": "xgaze-video"}, "xgaze-video version 1")])
def test_a_video_description_of_another_version_stops_it(over, change, says, where):
    """On the lab's storage too, under a storage.json of version 1: before, it was written over."""
    assert where == "here" or over.copy("--keep").returncode == 0
    path = sorted(({"here": over.pc}.get(where, over.to) / "2" / "video").glob("*.json"))[0]
    path.write_text(json.dumps(json.loads(path.read_text()) | change))
    left_alone(over, f"{'' if where == 'here' else where + ', '}2/video/{path.name} is {says}", "--session", session_of(over))


@pytest.mark.parametrize("place", ["storage", "video", "lab", "lab video", "live"])
def test_one_that_changes_after_the_first_look_stops_it(ended, place, tmp_path):
    """The second recording's file becomes another version's just after the first original went. Nothing of the second goes, and there is no `DONE`.
    It is changed at a call of the system that is counted beforehand, so nothing here is a race."""
    def begun(at: Path) -> Bench:
        bench = fresh(ended, at)
        assert not place.startswith("lab") or bench.copy("--keep").returncode == 0
        return bench

    trace, first = tmp_path / "trace", begun(tmp_path / "first")
    assert first.copy("--session", session_of(first), tool="xgaze_copy_tool", XGAZE_TRACE=trace).returncode == 0
    removed = [k for k, line in enumerate(trace.read_text().splitlines(), 1) if line.split(" ")[1] == "unlinkat" and "/pc/one/1/" in line]
    bench = begun(tmp_path / "second")
    description = sorted((bench.pc / "2" / "video").glob("*.json"))[0].name
    path = {"storage": bench.pc / "2" / "storage.json", "lab": bench.to / "2" / "storage.json", "live": session_of(bench) / "2" / "live.json",
            "video": bench.pc / "2" / "video" / description, "lab video": bench.to / "2" / "video" / description}[place]
    was, other = recorded(bench.pc / "2"), tmp_path / "other.json"
    other.write_text(json.dumps(json.loads(path.read_text()) | {"version": 2}))
    run = bench.copy("--session", session_of(bench), tool="xgaze_copy_tool", XGAZE_AT=removed[0] + 1, XGAZE_DO="swap", XGAZE_ONE=path, XGAZE_OTHER=other)
    assert not other.exists() and "1/" in run.stdout and "removed here" in run.stdout, "too early or too late to test it"
    assert run.returncode == 1 and "STOPPED: " in run.stdout and "version 2, and this program knows" in run.stdout, run.stdout + run.stderr
    assert not list(bench.at.rglob("DONE")) and json.loads(path.read_text())["version"] == 2
    left = recorded(bench.pc / "2")
    assert place == "live" or f"video/{description[:-5]}.ximg" in left and (place == "lab video" or left == was)


@pytest.mark.parametrize("file", ["live.json", "storage.json"])
def test_a_missing_one_stops_nothing_else(over, file):
    """The other recording goes, and only it. **Where a recording's video is still here without its storage.json, that is said, and it is no 0.**"""
    folder = {"live.json": session_of(over), "storage.json": over.pc}[file]
    (folder / "2" / file).unlink()
    run = over.copy("--session", session_of(over))
    assert "checked" in run.stdout and "version" not in run.stdout + run.stderr, run.stdout + run.stderr
    assert not [name for name in over.here() if name.startswith("1/")]
    if file == "storage.json":
        left = [name for name in over.here() if name.startswith("2/")]
        for again in (run, over.copy()):
            assert again.returncode == 1 and f"KEPT 2/storage.json: it is gone, so nothing says what this recording is. Its {len(left)} files" in again.stdout, again.stdout


def test_a_recording_that_never_began_is_no_fault(over):
    """What a program leaves that ended before its storage.json: nothing in it was recorded."""
    (over.pc / "3" / "video").mkdir(parents=True)
    (over.pc / "3" / "patches.bin").write_bytes(b"")
    run = over.copy()
    assert run.returncode == 0 and "3: no recording was begun in it" in run.stdout, run.stdout


# Real small drives ---------------------------------------------------------------------------------------------------


@contextmanager
def small_drive(folder: Path, megabytes: int):
    """A drive of its own in a file, gone afterward. On Linux that takes root."""
    image, at = folder / "drive.img", folder / "drive"
    at.mkdir()
    if sys.platform == "darwin":
        image = folder / "drive.dmg"
        ready = [["hdiutil", "create", "-quiet", "-size", f"{megabytes}m", "-fs", "HFS+", "-volname", "xgaze-test", image],
                 ["hdiutil", "attach", "-quiet", "-nobrowse", "-mountpoint", at, image]]
        away = ["hdiutil", "detach", "-quiet", "-force", at]
    else:
        root = [] if os.geteuid() == 0 else ["sudo", "-n"]
        image.write_bytes(b"")
        os.truncate(image, megabytes << 20)
        ready = [["mkfs.ext4", "-q", "-m", "0", image], [*root, "mount", "-o", "loop", image, at], [*root, "chmod", "777", at]]
        away = [*root, "umount", at]
    try:
        for command in ready:
            made = subprocess.run(command, capture_output=True, text=True)
            if made.returncode != 0:
                assert not os.environ.get("CI"), made.stderr
                pytest.skip(f"no small drive can be made here: {made.stderr.strip()}")
        yield at
    finally:
        if os.path.ismount(at):
            subprocess.run(away, check=True, capture_output=True)
        assert not os.path.ismount(at)


def test_the_disk_filling(tmp_path):
    """Each step at its threshold and in its order on a real drive, and the measurements go on until it has no room for one more."""
    with small_drive(tmp_path, 120) as drive:
        (drive / "storage").mkdir()
        run = subprocess.run([program("xgaze_record_tool"), "fill", drive / "session" / "xeyes", "eyes", drive / "storage", "one"],
                             capture_output=True, text=True, timeout=60)
        assert run.returncode == 1, run.stdout + run.stderr  # it did not end in order: there was no room for that
        block = os.statvfs(drive).f_frsize
        session = files.open(drive / "session" / "xeyes" / "1", drive / "storage")
        rows, events = np.array(session.rows), session.events
        videos = {eye: np.concatenate([f.looked.headers["pulse"] for f in session.video_files(eye)]) for eye in Eye}
        del session  # it has the drive's files open
    steps = [e for e in events if e["event"] in ("space_low", "condensed", "video_stopped", "patches_stopped")]
    assert [e["event"] for e in steps] == ["space_low", "condensed", "video_stopped", "patches_stopped"]
    assert [e["who"] for e in steps] == ["automatic"] * 4
    low, condensed, video, patches = steps
    # Hours of video left as each was decided. A look comes a little after its moment, never before.
    assert 2 < low["value"] * 3600 < 4 and 1 < condensed["value"] * 3600 < 2 and video["value"] == 0
    pulses, room = map(int, re.match(r"pulses (\d+), room (\d+)", run.stdout).groups())
    one_write = -(-rows.dtype.itemsize * 64 // block) * block  # 64 rows of 440 bytes, and a drive gives whole blocks
    # ext4 also keeps a block or two to itself: in 13 runs it refused this write four times with room for it, 7 or 8 blocks for 7.
    assert patches["from_row"] < len(rows) < pulses and room <= one_write + 2 * block
    assert rows["pulse"].tolist() == list(range(len(rows))), "every row up to the last that had room"
    for eye, side in ((Eye.LEFT, "left"), (Eye.RIGHT, "right")):
        assert videos[eye].max() < video[f"{side}_from"] < patches["from_row"]


def test_the_program_says_how_many_hours_fit(tmp_path):
    """Before the start, and again as it gives something up. A drive that has room for a million hours is nobody's."""
    for eye in Eye:
        sessions.draw(tmp_path / f"{eye.name.lower()}.ximg", eye, 3)
    for text, says in (("", "xgaze-track: Room for "), ("space_warn_hours = 1e6\n", "xgaze-track: WARNING: the drive is nearly full. Room for "),
                       ("space_condense_minutes = 1e6\n", "xgaze-track: WARNING: the drive is nearly full: only condensed video is kept. Room for ")):
        if text:
            text += "".join(f"space_{name} = 0\n" for name in ("condense_minutes", "patches_hours", "rows_hours") if name not in text)
        sessions.settings_file(tmp_path, sessions.camera_file(tmp_path), text)
        _, said = sessions.record(tmp_path, f"one{len(text)}")
        assert re.search(re.escape(says) + r"[\d.]+ h of full video, or [\d.]+ h of condensed", said), said
        assert said.index(says) < said.index("recorded rows")


def test_a_real_drive_that_is_full(bench, tmp_path):
    """The lab's storage has room for the first files only: those go, and the rest stays, until there is room."""
    before = bench.here()
    with small_drive(tmp_path, 20) as drive:
        subprocess.run([program("xgaze-copy"), "--mark", drive], check=True, capture_output=True)
        ballast = drive / "ballast"
        with ballast.open("wb", buffering=0) as file:
            left = shutil.disk_usage(drive).free - 250_000
            file.write(bytes(left))
        run = bench.copy(to=drive / "one")
        assert run.returncode == 1 and "the lab's storage is full" in run.stdout, run.stdout
        assert bench.here() and not list(drive.rglob("*.part"))
        nothing_lost(bench, before, drive / "one")
        ballast.unlink()
        assert bench.copy(to=drive / "one").returncode == 0
        assert bench.here() == {} and stored(drive / "one") == before


# At full rate --------------------------------------------------------------------------------------------------------


def write_at(folder: Path, rate: float, seconds: float, file_seconds: float, reuse: str, size=None, **run) -> dict:
    """Two whole-size cameras, or smaller ones, into a session; what `xgaze-measure write` counted, and what it called it."""
    facts = cameras.load(pictures.ROOT / "cameras" / "example.toml")
    wide, high = size or (facts.width_px, facts.height_px)
    noise = np.random.default_rng(1)
    for eye in Eye:
        rawvideo.write(folder / f"{eye.name}.ximg", (
            rawvideo.Record(eye, live.Barcode.LOW, k, k, 1 + k * 1_000_000, 950_000, wide, high, 1 + k * 1_000_000,
                            noise.integers(50, 70, wide * high, np.uint8).tobytes()) for k in range(4)))
    settings = sessions.settings_file(folder, sessions.camera_file(folder, wide, high, rate))
    (folder / "storage").mkdir()
    done = subprocess.run([program("xgaze-measure"), "write", "--seconds", str(seconds), "--settings", settings, "--left", folder / "LEFT.ximg",
                           "--right", folder / "RIGHT.ximg", "--session", folder / "one" / "xeyes", "--storage", folder / "storage",
                           "--file-seconds", str(file_seconds), "--reuse", reuse], capture_output=True, text=True, timeout=300, **run)
    says = done.stderr.strip().splitlines()[-1]
    assert done.returncode == 0 and says.endswith("the count is true"), done.stderr
    return {name.strip(): int(number) for name, number in re.findall(r"([a-z ]+?) (\d+),", says)}


def test_full_rate_for_one_minute(tmp_path):
    """A tenth of the rate for 10 s at whole size. How fast this machine is is nobody's business: what was lost is, to the image."""
    said = write_at(tmp_path, 100, 10, 60, "no")
    assert said["given"] == 2000 == said["written"] + said["lost"]
    session = files.open(tmp_path / "one" / "xeyes" / "1", tmp_path / "storage")
    there = [set(f.looked.headers["pulse"].tolist()) for eye in Eye for f in session.video_files(eye)]
    assert sum(map(len, there)) == said["written"]
    assert [w for w in session.check() if not re.search("images are not in it", w)] == []
    shutil.rmtree(tmp_path / "storage")


@pytest.mark.long
def test_full_rate_for_one_whole_minute(tmp_path):
    """The design's rate, 0.99 GB/s. Each second's files are looked through and emptied, so a few GB are enough."""
    if shutil.disk_usage(tmp_path).free < 15e9:
        pytest.skip("less than 15 GB free")
    said = write_at(tmp_path, 1000, 60, 1, "yes")
    assert said["given"] == 120_000 == said["written"] + said["lost"]
    shutil.rmtree(tmp_path / "storage")


@pytest.mark.long
def test_the_count_is_true_when_images_are_lost(tmp_path):
    """Files that may not grow past a tenth of what comes: most images have no place, and each of those is counted."""

    def limit():
        resource.setrlimit(resource.RLIMIT_FSIZE, (200_000, resource.RLIM_INFINITY))

    said = write_at(tmp_path, 1000, 0.5, 60, "no", size=(64, 64), preexec_fn=limit, restore_signals=False)
    assert said["given"] == 1000 == said["written"] + said["lost"] and said["lost"] > 500
