"""The three tools that measure the cable run through, on loopback, and their records say that it was loopback. What they
measured is nobody's business here: no test asserts a time."""

from __future__ import annotations

import sys

import numpy as np
import pytest
from pictures import ROOT, program

sys.path.insert(0, str(ROOT / "tools"))
import cable  # noqa: E402
import measure_clock  # noqa: E402
import measure_path  # noqa: E402
import measure_transport  # noqa: E402


@pytest.mark.parametrize("tool, what, amount, says", [
    (measure_clock, "clock", ("--seconds", "2"), "The true error was inside the stated one in"),
    (measure_path, "path", ("--seconds", "2"), "Image in memory until there"),
    (measure_transport, "transport", ("--messages", "50"), "| ZeroMQ: five samples, 728 bytes |"),
])
def test_a_record_on_loopback_says_so_and_what_two_pcs_need(tmp_path, monkeypatch, tool, what, amount, says):
    program("xeyes-measure")
    monkeypatch.setattr(cable, "RECORDS", tmp_path)
    monkeypatch.setattr(cable, "_build", lambda: "any build")  # the sanitizers' too: its speed goes nowhere
    monkeypatch.setattr(measure_path, "PICTURES", 4)
    tool.main(["--machine", "here", "--date", "2026-12-12", *amount])
    record = (tmp_path / "here" / f"2026-12-12-{what}.md").read_text(encoding="utf-8")
    assert cable.LOOPBACK in record and cable.TWO_PCS not in record
    assert says in record and "xeyes-measure rig --at 0.0.0.0:9200" in record and f"measure_{what}.py --machine linux-pair --cable HOST:9200" in record
    assert len((tmp_path / "here" / f"2026-12-12-{what}.csv").read_text(encoding="utf-8").splitlines()) > 1


def test_a_stated_time_that_the_next_answer_disproves_is_counted():
    """Sent at 0, answered from 600 to 610 on a clock 500 ahead, back at 200: at 200 that clock is between 610 and 800."""
    said = [(700, 50, 1), (610, 0, 1), (800, 0, 1), (609, 0, 1), (801, 0, 1), (609, 0, 0), (560, 50, 1), (850, 49, 1)]
    rows = np.array([(0, 600, 610, 200, *one) for one in said])
    assert [measure_clock.broken(rows[k:k + 1]) for k in range(len(said))] == [0, 0, 0, 1, 1, 0, 0, 1]


def test_times_are_counted_in_steps():
    assert cable.counted(np.array([0, 4_999, 5_000]), np.array([12_000])).tolist() == [[0, 2, 0], [5, 1, 0], [10, 0, 1]]
