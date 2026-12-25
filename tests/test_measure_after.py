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
          "write": 8000.0, "pack": 1000.0}


def test_the_sum_for_a_day():
    """The design's §23: 8 hours of two eyes at 1000 a second are 57.6 million images."""
    assert LOST == (0.21, 0.35) and DAY_H == 8
    steps = Steps(1000.0, SPEEDS, {0.21: 1.5, 0.35: 2.0})
    a, b = day(steps, 8, 0.21), day(steps, 8, 0.35)
    assert a.fourth == b.fourth == 14_400_000
    assert a.originals / 57.6e6 == pytest.approx(0.236, abs=5e-4) and b.originals / 57.6e6 == pytest.approx(0.3717, abs=5e-4)
    # What a drive takes in the table there: 42.7 and 52.9 %.
    assert [one.kept / 57.6e6 for one in (a, b)] == pytest.approx([0.427, 0.529], abs=5e-4)
    # One after another: the images of each step by its own speed. 57,600 whole images, one a second of each eye, are looked at twice and packed.
    assert a.steps == pytest.approx({"sums": 1.0, "encode small": 10.0, "encode very small": 0.4, "decode small": 2.0, "decode very small": 0.1,
                                     "find": 0.32, "write": 0.5, "pack": (57.6e6 * (0.21 + 0.79 / 30) + 57_600) / 3.6e6})
    assert a.apart == pytest.approx(sum(a.steps.values())) and a.slowest == "encode small"
    assert b.steps["pack"] > a.steps["pack"] and {k: v for k, v in b.steps.items() if k != "pack"} == {k: v for k, v in a.steps.items() if k != "pack"}
    # Until the one-time test has passed, the 4th images are packed too: all that is kept, and nothing twice.
    assert a.apart_with_fourth - a.apart == pytest.approx((a.kept - a.originals) / 3.6e6)
    # Together it was measured, for just that share: 1.5 hours of work for each hour recorded.
    assert (a.together, b.together, day(steps, 8, 0.5).together) == (12.0, 16.0, None)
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
    return measure_after.Trial(preset=10, quality=30, threads=0, steps=Steps(1000.0, SPEEDS, {lost: 1.5 for lost in LOST}), kb_small=6.0,
                               kb_tiny=1.0, packed=0.4, looked=20, both=18, other=1, within=17, differs=looks, **more)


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
    assert "**encode small**" in text and f"{DAY_H}-hour day" in text and "12.0 h" in text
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


def test_a_step_that_was_not_measured_together_is_not_made_up():
    text = measure_after.table([replace(a_trial(), steps=Steps(1000.0, SPEEDS, {}))])
    assert "12.0 h" not in text and "not measured" in text


# What is drawn ---------------------------------------------------------------------------------------------------------


@pytest.fixture(scope="module", params=[8, 10])
def drawn(request, tmp_path_factory) -> measure_after.Drawn:
    camera = measure_after.camera_of(measure_after.arguments(
        ["--machine", "m", "--here", "a", "--there", "b", "--width", "200", "--height", "98", "--rate", "400", "--bits", str(request.param)]))
    return measure_after.draw(camera, 1.5, 60.0, tmp_path_factory.mktemp("drawn") / "here")


def test_what_is_drawn_is_a_sessions_share(drawn):
    """1.5 s of 400 a second: 150 4th images an eye, and as originals the share that §23 has, none of them twice."""
    pulses = {}
    for path in [*drawn.fourth, *drawn.originals]:
        pulses[path] = [r.pulse for r in rawvideo.read(path)]
        assert all((r.width, r.height, r.bits) == (200, 98, drawn.camera.bits) for r in rawvideo.read(path))
        said = json.loads(path.with_suffix(".json").read_text())
        assert said["bytes"] == path.stat().st_size and said["crc32"] == f"0x{measure_after.zlib.crc32(path.read_bytes()):08x}"
    assert [pulses[p] for p in drawn.fourth] == [list(range(0, 600, 4))] * 2
    for eye in ("left", "right"):
        less, more = (sum(len(pulses[p]) for p in drawn.originals if p.parent.parent.name == str(n + 1) and p.name.startswith(eye)) for n in range(2))
        assert not [k for p in drawn.originals if p.name.startswith(eye) for k in pulses[p] if k % 4 == 0]
        assert (less, more) == tuple(round(600 * measure_after.share_of_originals(lost)) for lost in LOST)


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
    took, stored = measure_after.pack(drawn, 1, tmp_path / "there")
    images = [p for p in drawn.originals if p.parent.parent.name == "1"]
    assert took > 0 and 0 < stored < sum(p.stat().st_size for p in images)
    assert all(p.exists() for p in images) and len(list((tmp_path / "there").rglob("*.ximz"))) == len(images)


def test_a_file_that_changed_is_no_time(drawn, tmp_path):
    """On its way to its copies, or on the way there."""
    shutil.copy(drawn.fourth[0], tmp_path)
    shutil.copy(drawn.fourth[0].with_suffix(".json"), tmp_path)
    path = tmp_path / drawn.fourth[0].name
    measure_after.sums(path)
    with open(path, "r+b") as file:
        file.seek(1000)
        file.write(b"\xff\x00\xff")
    with pytest.raises(SystemExit, match="not the bytes that were drawn"):
        measure_after.sums(path)
    measure_after.write([path], tmp_path / "there")
    assert (tmp_path / "there" / path.name).read_bytes() == path.read_bytes()


# All of it ----------------------------------------------------------------------------------------------------------------


@pytest.mark.skipif(not THERE, reason="no SvtAv1EncApp, or no dav1d")
@pytest.mark.parametrize("bits", [8, 10])
def test_a_few_seconds_of_all_of_it(tmp_path, monkeypatch, bits):
    program("xgaze-copy")
    monkeypatch.setattr(cable, "RECORDS", tmp_path / "records")
    monkeypatch.setattr(cable, "_build", lambda: "any build")  # the sanitizers' too: its speed goes nowhere
    here, there = tmp_path / "here", tmp_path / "there"
    measure_after.main(["--machine", "here", "--date", "2026-12-25", "--here", str(here), "--there", str(there), "--minutes", "0.05", "--width", "400",
                        "--height", "318", "--rate", "400", "--bits", str(bits), "--presets", "10", "12", "--qualities", "20", "--threads", "1", "--workers", "2"])
    text = (tmp_path / "records" / "here" / "2026-12-25-after-a-session.md").read_text(encoding="utf-8")
    assert not here.exists() and not there.exists()
    assert f"400 x 318 pixels, {bits} bits" in text and "The images are simulated" in text and str(tmp_path) not in text
    rows = json.loads((tmp_path / "records" / "here" / "2026-12-25-after-a-session.json").read_text())
    assert [(r["preset"], r["quality"], r["threads"]) for r in rows] == [(10, 20, 1), (12, 20, 1)]
    for row in rows:
        assert set(row["steps"]["alone"]) == set(measure_after.STEPS) and all(v > 0 for v in row["steps"]["alone"].values())
        assert set(map(float, row["steps"]["together"])) == set(LOST) and row["looked"] >= 40 and row["both"] > 0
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
