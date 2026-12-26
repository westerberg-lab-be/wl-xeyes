"""`tools/measure_after.py`, which times the work after a session: the sum for a day, that all steps together are timed as one, and what its
record says it was not measured on. What it measured is nobody's business here: no test asserts a time."""

from __future__ import annotations

import json
import os
import platform
import re
import shutil
import sys
import threading
import time
from dataclasses import replace

import numpy as np
import pytest
from pictures import ROOT, program

from wl_xgaze import rawvideo

sys.path.insert(0, str(ROOT / "tools"))
import cable  # noqa: E402
import measure_after  # noqa: E402
from measure_after import DAY_H, LOST, Steps, day  # noqa: E402

THERE = shutil.which(measure_after.ENCODER) and shutil.which(measure_after.DECODER)
#: Images a second, each step's own images.
SPEEDS = {"sums": 4000.0, "encode small": 400.0, "encode very small": 1000.0, "decode small": 2000.0, "decode very small": 4000.0, "find": 100.0,
          "write": 8000.0, "read again": 5000.0, "pack": 1000.0}


def test_the_sum_for_a_day():
    """The design's §23: 8 hours of two eyes at 1000 a second are 57.6 million images."""
    assert LOST == (0.21, 0.35) and DAY_H == 8
    steps = Steps(1000.0, SPEEDS, {0.21: 1.5, 0.35: 2.0}, {0.21: 1.75})
    a, b = day(steps, 8, 0.21), day(steps, 8, 0.35)
    assert a.fourth == b.fourth == 14_400_000
    assert a.originals / 57.6e6 == pytest.approx(0.236, abs=5e-4) and b.originals / 57.6e6 == pytest.approx(0.3717, abs=5e-4)
    # What a drive takes in the table there: 42.7 and 52.9 %.
    assert [one.kept / 57.6e6 for one in (a, b)] == pytest.approx([0.427, 0.529], abs=5e-4)
    # One after another: the images of each step by its own speed. 57,600 whole images, one a second of each eye, are looked at twice and packed.
    assert a.steps == pytest.approx({"sums": 1.0, "encode small": 10.0, "encode very small": 0.4, "decode small": 2.0, "decode very small": 0.1,
                                     "find": 0.32, "write": 0.5, "read again": 0.8, "pack": (57.6e6 * (0.21 + 0.79 / 30) + 57_600) / 3.6e6})
    assert a.apart == pytest.approx(sum(a.steps.values())) and a.slowest == "encode small"
    assert b.steps["pack"] > a.steps["pack"] and {k: v for k, v in b.steps.items() if k != "pack"} == {k: v for k, v in a.steps.items() if k != "pack"}
    # A quarter of the 23.6 % lies in 4th files: it is copied out of them, and packed as an original (the design's §14).
    assert [one.stretches / 57.6e6 for one in (a, b)] == pytest.approx([0.0591, 0.0929], abs=5e-4)
    assert a.originals - a.stretches + a.fourth == pytest.approx(a.kept, abs=2)  # what the recorder left, and every 4th image: nothing twice
    # Together it was measured, for just that share: 1.5 hours of work for each hour recorded, and 1.75 with every 4th image packed.
    assert (a.together, b.together, day(steps, 8, 0.5).together) == (12.0, 16.0, None) and (a.with_fourth, b.with_fourth) == (14.0, None)
    # Half the day is half the work. So is half the rate, but for the images that are looked at: they are one a second.
    assert day(steps, 4, 0.21).apart == pytest.approx(a.apart / 2)
    slower = day(replace(steps, rate_hz=500.0), 8, 0.21).steps
    assert slower["encode small"] == pytest.approx(5.0) and slower["find"] == pytest.approx(0.32)
    assert day(replace(steps, alone=SPEEDS | {"pack": 10.0}), 8, 0.21).slowest == "pack"


def test_steps_together_are_timed_together():
    """All of them have begun before any has ended, and the time runs from the first's beginning to the last's end."""
    all_here, spans = threading.Barrier(3, timeout=60), {}

    def lane(name: str, s: float):
        def work() -> None:
            began = time.perf_counter()
            all_here.wait()  # one after another, the first would wait here for ever
            time.sleep(s)
            spans[name] = (began, time.perf_counter())
        return work

    before = time.perf_counter()
    took = measure_after.together([lane("a", 0.05), lane("b", 0.3), lane("c", 0.05)])
    most = time.perf_counter() - before
    first, last = min(b for b, _ in spans.values()), max(e for _, e in spans.values())
    assert last - first <= took <= most

    def fails() -> None:
        raise RuntimeError("the encoder ended with 1")

    with pytest.raises(RuntimeError, match="the encoder ended with 1"):  # a lane that ended early is no time
        measure_after.together([lambda: None, fails])


@pytest.mark.parametrize("gone, package", [("SvtAv1EncApp", "SVT-AV1"), ("dav1d", "dav1d")])
def test_a_missing_encoder_says_which_program_to_install(tmp_path, monkeypatch, gone, package):
    for name in {"SvtAv1EncApp", "dav1d"} - {gone}:
        (tmp_path / name).write_text("#!/bin/sh\n")
        (tmp_path / name).chmod(0o755)
    monkeypatch.setenv("PATH", str(tmp_path))
    monkeypatch.setattr(measure_after, "draw", lambda *_: pytest.fail("nothing is drawn before that is known"))
    with pytest.raises(SystemExit) as said:
        measure_after.main(["--machine", "here", "--here", str(tmp_path / "a"), "--there", str(tmp_path / "b")])
    assert gone in str(said.value) and f"install {package}" in str(said.value) and "docs/dependencies.md" in str(said.value)
    assert not (tmp_path / "a").exists()


def a_trial(**more) -> measure_after.Trial:
    looks = {name: (1.0, 0.5) for name in measure_after.LIMITS}
    return measure_after.Trial(**{
        "preset": 10, "quality": 30, "level": 0, "runs": [Steps(1000.0, SPEEDS, {lost: a for lost in LOST}, {lost: b for lost in LOST}) for a, b in ((1.5, 2.5), (1.25, 2.75))],
        "kb_small": 6.0, "kb_tiny": 1.0, "packed": 0.4, "looked": 20, "both": 18, "other": 1, "within": 17, "differs": looks} | more)


def test_the_record_says_simulated_and_names_no_machine(monkeypatch):
    monkeypatch.setattr(cable, "_build", lambda: "Release")
    monkeypatch.setattr(platform, "node", lambda: "rig-7.example.org")
    args = measure_after.arguments(["--machine", "dev-mac", "--here", "/somewhere/here", "--there", "/somewhere/there", "--note", "In a container."])
    text = measure_after.report([a_trial()], args, 170.0, "SVT-AV1 v1", "2")
    assert "The images are simulated" in text and "sizes and packing on real eyes will differ" in text
    assert "a development machine's time is not the tracker PC's" in text and "A trial of the tool" in text.split("\n## ")[0]
    assert "170.0 before" in text and "In a container." in text
    for lost in LOST:
        assert f"{lost:.0%} lost" in text
    assert "| encode small, 10.0 h |" in text and f"{DAY_H}-hour day" in text and "10.0 to 12.0 h" in text
    for name in ("rig-7", str(ROOT), os.path.expanduser("~"), "/somewhere"):
        assert name not in text
    # Only whoever says so has the tracker PC under it, and its images are simulated all the same.
    real = measure_after.report([a_trial()], measure_after.arguments(["--machine", "tracker-pc", "--here", "a", "--there", "b", "--tracker-pc"]), 0.1, "v1", "2")
    assert "A trial of the tool" not in real and "The images are simulated" in real


def test_a_machines_own_name_is_refused(monkeypatch, capsys):
    monkeypatch.setattr(platform, "node", lambda: "Rig-7.example.org")
    for name in ("rig-7", "Rig-7.example.org"):
        with pytest.raises(SystemExit):
            measure_after.arguments(["--machine", name, "--here", "a", "--there", "b"])
        assert "never its name" in capsys.readouterr().err


def test_the_record_says_which_figure_decides(monkeypatch):
    """The hours with every 4th image packed, as a range, against the 14; the rate that takes; and which rows a buyer looks at."""
    monkeypatch.setattr(cable, "_build", lambda: "Release")

    def text(*more: str, **trial) -> str:
        return measure_after.report([a_trial(**trial)], measure_after.arguments(["--machine", "m", "--here", "a", "--there", "b", *more]), 0.1, "v1", "2")

    said, one = text("--pack-threads", "3"), text("--pack-threads", "1")
    assert "**20.0 to 22.0 h**" in said and 'Held against the 14 hours is the column "Together, every 4th image packed too"' in said
    assert "about 286 a second" in said and "about 229 a second" in text("--rate", "800")
    assert "packing with 3 threads," in said and "packing with 1 thread," in one and "Encoder level" in said and "| Preset, quality, threads" not in said
    assert "23.6% (13.6 million)" in said and "42.7% (24.6 million)" in said and "5.9% (3.4 million)" in said  # the sum of what is packed
    assert "at least 5 kB an image" in said and "(too few) |" not in said and "4.9 (too few) |" in text(kb_small=4.9)
    monkeypatch.setattr(measure_after.os, "posix_fadvise", lambda *_: None, raising=False)
    assert "let go of from memory" in text()
    monkeypatch.delattr(measure_after.os, "posix_fadvise")
    assert "no figure here has the drive in it" in text()


def test_a_step_that_was_not_measured_together_is_not_made_up():
    text = measure_after.table([a_trial(runs=[Steps(1000.0, SPEEDS, {})])])
    assert text.count("not measured") == 4


def test_the_tracker_pcs_record_is_not_made_in_a_hurry(tmp_path, monkeypatch, capsys):
    """A build that is not optimized, less than two minutes, one time alone: refused before anything is drawn. A busy PC: said there and in the record."""
    monkeypatch.setattr(measure_after.shutil, "which", lambda name: name)
    monkeypatch.setattr(measure_after, "version_of", lambda name: "1")
    asked = ["--machine", "tracker-pc", "--here", str(tmp_path / "a"), "--there", str(tmp_path / "b")]
    for more, says in ((["--tracker-pc", "--minutes", "1.9"], "2 minutes at least"), (["--repeat", "1"], "--repeat is 2 at least")):
        with pytest.raises(SystemExit):
            measure_after.arguments([*asked, *more])
        assert says in capsys.readouterr().err

    class Drawing(Exception):
        pass

    def draw(*_):
        raise Drawing

    monkeypatch.setattr(measure_after, "draw", draw)
    monkeypatch.setattr(cable, "_build", lambda: "Debug")
    with pytest.raises(SystemExit, match="Debug, not Release"):
        measure_after.main([*asked, "--tracker-pc"])
    with pytest.raises(Drawing):  # a trial may have any build
        measure_after.main(asked)
    monkeypatch.setattr(cable, "_build", lambda: "Release")
    for load, warned in ((0.4, False), (7.0, True)):
        monkeypatch.setattr(measure_after.os, "getloadavg", lambda load=load: (load, load, load))
        capsys.readouterr()
        with pytest.raises(Drawing):
            measure_after.main([*asked, "--tracker-pc"])
        assert ("something else runs" in capsys.readouterr().err) is warned
        text = measure_after.report([a_trial()], measure_after.arguments([*asked, "--tracker-pc"]), load, "v1", "2")
        assert ("Something else ran on this PC" in text) is warned


# What is drawn ---------------------------------------------------------------------------------------------------------


@pytest.fixture(scope="module", params=[8, 10])
def drawn(request, tmp_path_factory) -> measure_after.Drawn:
    camera = measure_after.camera_of(measure_after.arguments(
        ["--machine", "m", "--here", "a", "--there", "b", "--width", "200", "--height", "98", "--rate", "400", "--bits", str(request.param)]))
    return measure_after.draw(camera, 1.5, 60.0, tmp_path_factory.mktemp("drawn") / "here")


def gapless(stretch: set[int], n: int) -> None:
    """In kept stretches no 4th image stands alone, and none is missing between two others."""
    for k in range(0, n, 4):
        beside = [b in stretch for b in (k - 1, k + 1) if 0 <= b < n]
        assert any(beside) if k in stretch else not all(beside), k


def test_what_is_drawn_is_a_sessions_share(drawn):
    """1.5 s of 400 a second: 150 4th images an eye, and the share that §23 has as originals, gapless with the 4th images of their stretches."""
    records = {}
    for path in [*drawn.fourth, *(p for pack in drawn.packs for p in drawn.packed(*pack))]:
        records[path] = {r.pulse: r.values().tobytes() for r in rawvideo.read(path)}
        assert all((r.width, r.height, r.bits) == (200, 98, drawn.camera.bits) for r in rawvideo.read(path))
        said = json.loads(path.with_suffix(".json").read_text())
        assert said["bytes"] == path.stat().st_size and said["crc32"] == f"0x{measure_after.zlib.crc32(path.read_bytes()):08x}"
    assert [list(records[p]) for p in drawn.fourth] == [list(range(0, 600, 4))] * 2
    assert list(drawn.packs) == [(0.21, False), (0.21, True), (0.35, False), (0.35, True)]
    for eye, whole in zip(("left", "right"), drawn.fourth, strict=True):
        for lost in LOST:
            after, before = ([p for p in drawn.packed(lost, fourth) if p.name.startswith(eye)] for fourth in (False, True))
            for files in (after, before):  # none twice
                assert sum(len(records[p]) for p in files) == len(set().union(*(records[p] for p in files)))
            stretch = set().union(*(records[p] for p in after))
            assert len(stretch) == round(600 * measure_after.share_of_originals(lost))
            gapless(stretch, 600)
            assert set().union(*(records[p] for p in before)) == stretch | set(range(0, 600, 4))
            for path in after:  # the 4th images among them are the very same, and in files of their own
                assert ("kept" in path.name) == all(k % 4 == 0 for k in records[path]) == any(k % 4 == 0 for k in records[path])
                assert all(records[whole][k] == image for k, image in records[path].items() if k % 4 == 0)


def test_4th_images_are_found_in_files_of_any_length(tmp_path):
    """A piece that no 4 images fill evenly: the copied ones are still the right ones."""
    camera = measure_after.camera_of(measure_after.arguments(["--machine", "m", "--here", "a", "--there", "b", "--width", "60", "--height", "50", "--rate", "400"]))
    drawn = measure_after.draw(camera, 0.5, 0.1275, tmp_path / "here")  # 51 images
    assert len(drawn.fourth) == 8
    for eye in ("left", "right"):
        there = [r.pulse for p in drawn.packed(0.35, False) if p.name.startswith(eye) for r in rawvideo.read(p)]
        assert len(there) == len(set(there)) == round(200 * measure_after.share_of_originals(0.35))
        gapless(set(there), 200)


def test_the_picture_sways_by_parts_of_a_pixel():
    """A texture that stood still to the pixel would cost the encoder nothing."""
    light = np.zeros((9, 9))
    light[4, 4] = 1
    moved = measure_after.swayed(light, 1.25, -0.5)
    assert moved.sum() == pytest.approx(1) and moved[[3, 4], :][:, [5, 6]] == pytest.approx(np.array([[0.375, 0.125]] * 2))


def test_the_images_given_to_the_encoder_are_those_drawn_in_8_bits(drawn):
    """A deeper image's 8 highest bits, as the finder sees it, with both color planes at 128; a very small one is the mean of 2 x 2."""
    path = drawn.fourth[0]
    images = [r.values() >> (drawn.camera.bits - 8) for r in rawvideo.read(path)]
    head, *frames = b"".join(map(bytes, measure_after.y4m(drawn.camera, path, tiny=False))).split(b"FRAME\n")
    assert head.startswith(b"YUV4MPEG2 W200 H98 F") and int(re.search(rb" F(\d+):1", head)[1]) <= 240  # SVT-AV1 takes no more
    assert len(frames) == len(images) == 150
    assert all(f == i.astype(np.uint8).tobytes() + b"\x80" * 2 * 100 * 49 for f, i in zip(frames, images, strict=True))
    head, *frames = b"".join(map(bytes, measure_after.y4m(drawn.camera, path, tiny=True))).split(b"FRAME\n")
    assert head.startswith(b"YUV4MPEG2 W100 H49 ") and len(frames) == 15  # every 10th, and half of 98 is odd
    small = images[10].astype(float).reshape(49, 2, 100, 2).mean((1, 3))
    got = np.frombuffer(frames[1], np.uint8, 4900).reshape(49, 100)
    assert np.abs(got - small).max() <= 0.5 and len(frames[1]) == 4900 + 2 * 50 * 25


def test_what_the_finder_makes_of_two_images_is_compared_in_um():
    """Fine is P1 less P4, coarse the pupil less P1; an image on which only one of the two finds something counts as another answer."""
    assert list(measure_after.LIMITS.values()) == [1.0, 12.2, 9.8, 7.6, 6.1]  # the design's §16
    names = ("pupil_x", "pupil_y", "long_px", "p1_x", "p1_y", "p4_x", "p4_y")
    a = {n: np.array([100.0, 100.0, 100.0, np.nan]) for n in names}
    b = {n: v.copy() for n, v in a.items()}
    b["p4_x"][0] += 0.4  # 12 µm of 30 each: just inside
    b["p1_y"][1] += 0.3  # 9 µm up and down, on both: too much for coarse
    b["p4_x"][2] = b["p4_y"][2] = np.nan
    b["long_px"][0] += 0.5
    said = measure_after.compare(a, b, 30.0)
    assert (said.looked, said.both, said.other, said.within) == (4, 2, 1, 2)
    assert said.differs["fine sideways, µm"] == pytest.approx((12.0, 6.0)) and said.differs["fine up and down, µm"] == pytest.approx((9.0, 4.5))
    assert said.differs["coarse sideways, µm"] == (0, 0) and said.differs["coarse up and down, µm"] == pytest.approx((9.0, 0.0))
    assert said.differs["pupil, %"] == pytest.approx((0.5, 0.0))  # of the three with a pupil, two with fine


def test_packing_is_xgaze_copys_own(drawn, tmp_path):
    """Without an encoder: the folders that are drawn are recordings that `xgaze-copy` takes, whole."""
    program("xgaze-copy")
    for number, (lost, with_fourth) in enumerate(drawn.packs):
        there, images = tmp_path / str(number), drawn.packed(lost, with_fourth)
        took, stored = measure_after.pack(drawn, lost, with_fourth, there, 1)
        assert took > 0 and 0 < stored < sum(p.stat().st_size for p in images)
        assert all(p.exists() for p in images) and len(list(there.rglob("*.ximz"))) == len(images)


def test_a_file_that_changed_is_no_time(drawn, tmp_path):
    """On its way to its copies, or on the way there."""
    shutil.copy(drawn.fourth[0], tmp_path)
    shutil.copy(drawn.fourth[0].with_suffix(".json"), tmp_path)
    path = tmp_path / drawn.fourth[0].name
    measure_after.sums(path)
    measure_after.read_again(path)
    with open(path, "r+b") as file:
        file.seek(1000)
        file.write(b"\xff\x00\xff")
    for step in (measure_after.sums, measure_after.read_again):
        with pytest.raises(SystemExit, match="not the bytes that were drawn"):
            step(path)
    measure_after.write([path], tmp_path / "there")
    assert (tmp_path / "there" / path.name).read_bytes() == path.read_bytes()


def test_what_was_read_is_let_go_of(tmp_path, monkeypatch):
    """Every file, after the drive has it. Without it the runs after the first would read from memory."""
    (tmp_path / "in").mkdir()
    for name in ("a", "in/b"):
        (tmp_path / name).write_text("x")
    done = []
    monkeypatch.setattr(measure_after.os, "sync", lambda: done.append("sync"))
    monkeypatch.setattr(measure_after.os, "POSIX_FADV_DONTNEED", 4, raising=False)
    monkeypatch.setattr(measure_after.os, "posix_fadvise", lambda file, at, count, how: done.append((os.fstat(file).st_ino, at, count, how)), raising=False)
    assert measure_after.let_go(tmp_path)
    assert done[0] == "sync" and set(done[1:]) == {((tmp_path / name).stat().st_ino, 0, 0, 4) for name in ("a", "in/b")}
    monkeypatch.delattr(measure_after.os, "posix_fadvise")
    assert not measure_after.let_go(tmp_path)


# All of it ----------------------------------------------------------------------------------------------------------------

STAND_IN = """#!{python}
import struct, sys, time
from pathlib import Path
began, name, args = time.perf_counter(), Path(sys.argv[0]).name, sys.argv[1:]
def after(option): return args[args.index(option) + 1]
what = name
if name == "SvtAv1EncApp":
    wide, high = (int(word[1:]) for word in sys.stdin.buffer.readline().split()[1:3])
    size, frames, video = wide * high * 3 // 2, 0, Path(after("-b"))
    while sys.stdin.buffer.readline():
        sys.stdin.buffer.read(wide * high + 2 * ((wide + 1) // 2) * ((high + 1) // 2))
        frames += 1
    video.write_bytes(struct.pack("<4sHH4sHHIIII", b"DKIF", 0, 32, b"AV01", wide, high, 60, 1, frames, 0) + b"".join(struct.pack("<IQ", 1, k) + b"x" for k in range(frames)))
    what = f"encode {{video.name}}"
elif name == "dav1d":
    data = Path(after("-i")).read_bytes()
    wide, high = struct.unpack_from("<HH", data, 12)
    for _ in range((len(data) - 32) // 13):
        sys.stdout.buffer.write(bytes(wide * high + 2 * ((wide + 1) // 2) * ((high + 1) // 2)))
    what = f"decode {{Path(after('-i')).name}}"
elif name == "xgaze-find":
    images = len(sys.stdin.buffer.read()) // (int(after("--width")) * int(after("--height")))
    print("pupil_x,pupil_y,long_px,p1_x,p1_y,p4_x,p4_y")
    for _ in range(images):
        print("1,1,1,1,1,1,1")
elif "--mark" in args:
    what = "mark"
else:
    what = f"pack {{Path(after('--from')).name}} {{after('--threads')}}"
    time.sleep(0.05)
with open({log!r}, "a") as log:
    log.write(f"{{began}}|{{time.perf_counter()}}|{{what}}\\n")
"""


def test_every_step_lies_inside_the_run_together(tmp_path, monkeypatch):
    """With stand-in programs that write down when they ran: what was timed as one had every step of every 4th file in it, and the packing."""
    camera = measure_after.camera_of(measure_after.arguments(["--machine", "m", "--here", "a", "--there", "b", "--width", "60", "--height", "50", "--rate", "400"]))
    drawn = measure_after.draw(camera, 1.0, 0.5, tmp_path / "here")
    log, programs = tmp_path / "log", tmp_path / "programs"
    programs.mkdir()
    for name in ("SvtAv1EncApp", "dav1d", "xgaze-copy", "xgaze-find"):
        (programs / name).write_text(STAND_IN.format(python=sys.executable, log=str(log)))
        (programs / name).chmod(0o755)
    monkeypatch.setenv("PATH", str(programs), prepend=os.pathsep)
    monkeypatch.setattr(cable, "_program", lambda name: programs / name)
    calls, runs, real = [], [], measure_after.together

    def logged(name: str, step):
        def work(*args):
            began = time.perf_counter()
            step(*args)
            what = args[0].name if hasattr(args[0], "name") else " ".join(p.name for p in args[0])
            calls.append((began, time.perf_counter(), f"{name} {what}"))
        return work

    def together(lanes):
        began = time.perf_counter()
        took = real(lanes)
        runs.append((began, time.perf_counter(), took))
        packed = [line for line in log.read_text().splitlines() if "|pack " in line]
        # Which folder was packed, as if it had taken so many seconds for each one recorded: so it can be told which figure is whose.
        return int(packed[-1].split("|pack ")[1].split()[0]) * drawn.seconds if len(lanes) == 3 else took

    for name in ("sums", "write", "read_again"):
        monkeypatch.setattr(measure_after, name, logged(name, getattr(measure_after, name)))
    monkeypatch.setattr(measure_after, "together", together)
    forgot = []
    monkeypatch.setattr(measure_after, "let_go", lambda *folders: forgot.append((time.perf_counter(), folders)))
    choices = [measure_after.Choice(8, 20, 0), measure_after.Choice(12, 35, 1)]
    trials = measure_after.try_all(drawn, choices, 2, tmp_path / "there", 2, 3, lambda _: None)
    assert [(t.preset, t.quality, t.level, len(t.runs)) for t in trials] == [(8, 20, 0, 2), (12, 35, 1, 2)]

    for line in log.read_text().splitlines():
        began, ended, what = line.split("|")
        calls.append((float(began), float(ended), what))
    pieces = [f"{eye}-{{}}-000{k}" for eye in ("left", "right") for k in (1, 2)]
    steps = sorted(what for piece in pieces for what in (
        f"sums {piece.format('fourth')}.ximg", f"encode {piece.format('small')}.ivf", f"encode {piece.format('tiny')}.ivf", f"decode {piece.format('small')}.ivf",
        f"decode {piece.format('tiny')}.ivf", "xgaze-find", "xgaze-find", f"write {piece.format('small')}.ivf {piece.format('tiny')}.ivf"))
    again = [f"read_again {piece.format('fourth')}.ximg" for piece in pieces]
    seen = []
    for began, ended, took in runs:
        inside = sorted(what for a, b, what in calls if began <= a and b <= ended)
        packs = [what for what in inside if what.startswith("pack")]
        if packs:
            number = int(packs[0].split()[1])
            seen.append(number)
            assert inside == sorted([*steps, *([] if number in (2, 4) else again), "mark", f"pack {number} 3"])
            # Nothing of it ran before the clock did, or after.
            of_it = [(a, b) for a, b, _ in calls if a < ended and b > began]
            assert len(of_it) == len(inside) and max(b for _, b in of_it) - min(a for a, _ in of_it) <= took
        assert any(at < began and drawn.folder in folders for at, folders in forgot)
    assert seen == [1, 2, 3, 4] * 4  # each share after the test and before it, for each choice, twice
    # Before each run that was timed, what was read before was let go of.
    for (_, ended, _), (began, _, _) in zip(runs, runs[1:], strict=False):
        assert any(ended <= at <= began for at, _ in forgot)
    assert all(run.together == {0.21: 1, 0.35: 3} and run.with_fourth == {0.21: 2, 0.35: 4} for t in trials for run in t.runs)



@pytest.mark.skipif(not THERE, reason="no SvtAv1EncApp, or no dav1d")
@pytest.mark.parametrize("bits", [8, 10])
def test_a_few_seconds_of_all_of_it(tmp_path, monkeypatch, bits):
    program("xgaze-copy")
    monkeypatch.setattr(cable, "RECORDS", tmp_path / "records")
    monkeypatch.setattr(cable, "_build", lambda: "any build")  # the sanitizers' too: its speed goes nowhere
    here, there = tmp_path / "here", tmp_path / "there"
    measure_after.main(["--machine", "here", "--date", "2026-12-25", "--here", str(here), "--there", str(there), "--minutes", "0.05", "--width", "400",
                        "--height", "318", "--rate", "400", "--bits", str(bits), "--presets", "10", "12", "--qualities", "20", "--levels", "1", "--workers", "2"])
    text = (tmp_path / "records" / "here" / "2026-12-25-after-a-session.md").read_text(encoding="utf-8")
    assert not here.exists() and not there.exists()
    assert f"400 x 318 pixels, {bits} bits" in text and "The images are simulated" in text and str(tmp_path) not in text
    rows = json.loads((tmp_path / "records" / "here" / "2026-12-25-after-a-session.json").read_text())
    assert [(r["preset"], r["quality"], r["level"]) for r in rows] == [(10, 20, 1), (12, 20, 1)]
    for row in rows:
        assert len(row["runs"]) == 2 and row["looked"] >= 40 and row["both"] > 0
        for run in row["runs"]:
            assert set(run["alone"]) == set(measure_after.STEPS) and all(v > 0 for v in run["alone"].values())
            assert set(map(float, run["together"])) == set(map(float, run["with_fourth"])) == set(LOST)
        assert 0 < row["kb_tiny"] < row["kb_small"] < 400 * 318 / 1000


@pytest.mark.skipif(not THERE, reason="no SvtAv1EncApp, or no dav1d")
def test_a_copy_with_a_frame_too_few_is_no_time(drawn, tmp_path):
    video, tiny = tmp_path / "small.ivf", tmp_path / "tiny.ivf"
    measure_after.encode(drawn.camera, drawn.fourth[0], video, measure_after.Choice(10, 30, 1), tiny=False)
    measure_after.encode(drawn.camera, drawn.fourth[0], tiny, measure_after.Choice(10, 30, 1), tiny=True)
    assert measure_after.decode(drawn.camera, video, 150).shape == (150, 98, 200)  # whole: the size went through as it was
    assert measure_after.decode(drawn.camera, tiny, 15, tiny=True).shape == (15, 49, 100)
    with pytest.raises(SystemExit, match="150 frames, not 151"):
        measure_after.decode(drawn.camera, video, 151)
