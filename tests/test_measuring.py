"""The tools that measure run through, and their records say what they were not measured on: the cable's on loopback, the drives'
and the compressors' on a development machine. What they measured is nobody's business here: no test asserts a time."""

from __future__ import annotations

import sys

import numpy as np
import pytest
from pictures import ROOT, program

sys.path.insert(0, str(ROOT / "tools"))
import cable  # noqa: E402
import measure_clock  # noqa: E402
import measure_copy  # noqa: E402
import measure_path  # noqa: E402
import measure_transport  # noqa: E402
import measure_write  # noqa: E402
import try_compress  # noqa: E402


@pytest.mark.parametrize("tool, what, amount, says", [
    (measure_clock, "clock", ("--seconds", "2"), "The true error was inside the stated one in"),
    (measure_path, "path", ("--seconds", "2"), "Image in memory until there"),
    (measure_transport, "transport", ("--messages", "50"), "| ZeroMQ: five samples, 728 bytes |"),
])
def test_a_record_on_loopback_says_so_and_what_two_pcs_need(tmp_path, monkeypatch, tool, what, amount, says):
    program("xgaze-measure")
    monkeypatch.setattr(cable, "RECORDS", tmp_path)
    monkeypatch.setattr(cable, "_build", lambda: "any build")  # the sanitizers' too: its speed goes nowhere
    monkeypatch.setattr(measure_path, "PICTURES", 4)
    tool.main(["--machine", "here", "--date", "2026-12-12", *amount])
    record = (tmp_path / "here" / f"2026-12-12-{what}.md").read_text(encoding="utf-8")
    assert cable.LOOPBACK in record and cable.TWO_PCS not in record
    assert says in record and "xgaze-measure rig --at 0.0.0.0:9200" in record and f"measure_{what}.py --machine linux-pair --cable HOST:9200" in record
    assert len((tmp_path / "here" / f"2026-12-12-{what}.csv").read_text(encoding="utf-8").splitlines()) > 1


def test_a_stated_time_that_the_next_answer_disproves_is_counted():
    """Sent at 0, answered from 600 to 610 on a clock 500 ahead, back at 200: at 200 that clock is between 610 and 800."""
    said = [(700, 50, 1), (610, 0, 1), (800, 0, 1), (609, 0, 1), (801, 0, 1), (609, 0, 0), (560, 50, 1), (850, 49, 1)]
    rows = np.array([(0, 600, 610, 200, *one) for one in said])
    assert [measure_clock.broken(rows[k:k + 1]) for k in range(len(said))] == [0, 0, 0, 1, 1, 0, 0, 1]


def test_times_are_counted_in_steps():
    assert cable.counted(np.array([0, 4_999, 5_000]), np.array([12_000])).tolist() == [[0, 2, 0], [5, 1, 0], [10, 0, 1]]


def test_the_compressors_are_tried_and_the_record_says_the_pictures_are_simulated(tmp_path, monkeypatch):
    rng = np.random.default_rng(1)
    monkeypatch.setattr(cable, "RECORDS", tmp_path)
    monkeypatch.setattr(cable, "_build", lambda: "any build")  # the sanitizers' too: its speed goes nowhere
    monkeypatch.setattr(try_compress, "pictures", lambda: {"looking": rng.normal(60, 3, (64, 20, 30)).astype(np.uint8)})
    try_compress.main(["--machine", "here", "--date", "2026-12-12"])
    record = (tmp_path / "here" / "2026-12-12-compress.md").read_text(encoding="utf-8")
    assert "**The pictures are simulated" in record and "Real images may pack better or worse" in record
    assert "**zstd 1** | **less the mean of 32**" in record and "20" in record


def test_a_packer_that_loses_a_pixel_is_no_candidate():
    images = np.arange(2 * 32 * 4 * 5, dtype=np.uint8).reshape(64, 4, 5)
    try_compress.tried(images, try_compress.as_they_are, bytes, bytes, each=False)
    with pytest.raises(SystemExit, match="not what went in"):
        try_compress.tried(images, try_compress.as_they_are, bytes, lambda b: b"\1" + b[1:], each=False)


@pytest.mark.long
@pytest.mark.parametrize("machine", ["dev-mac", "linux-two-drives"])
def test_the_drives_records_say_what_they_were_measured_on(tmp_path, monkeypatch, machine):
    """1 s at full rate, 1 GB, removed at the end."""
    program("xgaze-measure")
    monkeypatch.setattr(cable, "RECORDS", tmp_path / "records")
    monkeypatch.setattr(cable, "_build", lambda: "any build")
    monkeypatch.setattr(measure_path, "PICTURES", 4)
    named = ["--machine", machine, "--date", "2026-12-12", "--seconds", "1"]
    measure_write.main([*named, "--file-seconds", "0.5", "--session", str(tmp_path / "a" / "one" / "xeyes"), "--storage", str(tmp_path / "b")])
    measure_copy.main([*named, "--here", str(tmp_path / "c"), "--there", str(tmp_path / "d")])
    for what, says in (("write", "never quoted for it"), ("copy", "never quoted for\nthem")):
        record = (tmp_path / "records" / machine / f"2026-12-12-{what}.md").read_text(encoding="utf-8")
        assert (says in record) == (machine == "dev-mac") and "simulated" in record
    assert len((tmp_path / "records" / machine / "2026-12-12-write.csv").read_text(encoding="utf-8").splitlines()) > 1
    assert not any(tmp_path.rglob("*.xim*")), "what it wrote was not removed"
