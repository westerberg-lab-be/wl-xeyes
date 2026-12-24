#!/usr/bin/env python3
"""The stage 0 gate (design §9): run what can be run without hardware, and write down each line as pass, fail or waiting.

    python tools/stage0.py [--machine dev-mac] [--xcon PATH] [--date YYYY-MM-DD] [--only 1,2,...]

Build first (README), with `XGAZE_BUILD` pointing at the build folder if it is not `build`. The six lines:

1. a whole session through images, 20 trials, at 500 and at 1000 a second (`tools/try_session.py`; needs a checkout of wl-xcon, `--xcon`
   or `WLXE_XCON`, and is waiting without one: it is never guessed at);
2. the finder at P4 over noise 24, 45 and 90, held to the best any fit could do (`tests/test_finder.py`, the plan's full sizes);
3. every fault of Task 11 (`tests/test_faults.py`);
4. 8 hours at full rate on a lab Linux PC: waiting until there is one (`tools/measure_write.py`);
5. a file compressed, copied, checked and restored bit for bit (`tests/test_copy.py`);
6. the records between two PCs: waiting until there are two (`tools/measure_clock.py`, `measure_path.py`, `measure_transport.py`).

A line is a pass only if what it ran ended well AND ran as many checks as were asked for: no test skipped, none left out. Writes
`docs/measurements/simulation/<date>-stage-0.md`, and exits 0 unless a line failed. **Everything here is simulation, on the machine that ran it.**
"""

from __future__ import annotations

import argparse
import datetime
import os
import platform
import re
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PASS, FAIL, WAITING = "pass", "fail", "waiting"
#: The plan's: a session of this many trials, at each of these rates, every trial ending as wl-xcon's own simulation ends it.
TRIALS = 20
RATES_HZ = (500, 1000)
#: Task 3's finder tests: three brightnesses, two finders, the full size.
FINDER_SELECT = ["tests/test_finder.py", "-k", "test_p4_is_as_good_as_a_fit_can_be and full", "-m", "long or not long"]
FINDER_EXPECTED = 6
#: Task 11's: ten faults, and the restarter, without the one test that needs wl-xcon (line 1 is where wl-xcon is asked for).
FAULT_SELECT = ["tests/test_faults.py", "-k", "not wl_xcon"]
FAULT_EXPECTED = 10 + 11  # `test_one_fault_each` for each of the ten, and the eleven others
#: Task 8's: a recording packed, copied, checked, unpacked, and every way a copy can be wrong being caught.
COPY_SELECT = ["tests/test_copy.py::test_a_round_trip_is_bit_for_bit", "tests/test_copy.py::test_a_copy_damaged_on_the_way_is_caught",
               "tests/test_copy.py::test_an_original_that_is_damaged_stays_and_is_said", "tests/test_copy.py::test_a_copy_that_somebody_replaces_is_noticed"]


@dataclass
class Line:
    number: int
    what: str
    status: str = WAITING
    why: str = ""
    seconds: float = 0.0
    detail: str = ""


def pytest_counts(text: str) -> dict[str, int]:
    """`{'passed': 6, 'skipped': 0, ...}` from pytest's last line, however it is worded."""
    last = [line for line in text.strip().splitlines() if re.search(r"\b(passed|failed|error|errors|skipped|deselected)\b", line)]
    found = {"passed": 0, "failed": 0, "error": 0, "skipped": 0}
    if last:
        for number, word in re.findall(r"(\d+) (passed|failed|errors?|skipped)", last[-1]):
            found["error" if word.startswith("error") else word] = int(number)
    return found


def judge_pytest(code: int, text: str, expected: int) -> tuple[str, str]:
    """Pass only when pytest ended well and ran exactly the number of tests asked for, none skipped."""
    counts = pytest_counts(text)
    summary = ", ".join(f"{n} {word}" for word, n in counts.items() if n)
    if code != 0 or counts["failed"] or counts["error"]:
        return FAIL, f"pytest ended with {code}: {summary or 'no summary'}"
    if counts["skipped"]:
        return FAIL, f"{counts['skipped']} skipped: {summary}"
    if counts["passed"] != expected:
        return FAIL, f"{counts['passed']} passed where {expected} were asked for"
    return PASS, summary


def judge_session(code: int, text: str, trials: int) -> tuple[str, str]:
    """Pass only when every trial ended as wl-xcon's own simulation ended it, through pictures."""
    if code != 0:
        return FAIL, f"try_session ended with {code}: {text.strip().splitlines()[-1] if text.strip() else 'nothing said'}"
    match = re.search(r"the same outcome in (\d+) of (\d+) trials", text)
    if match is None:
        return FAIL, "no outcome line in what it said"
    same, of = int(match.group(1)), int(match.group(2))
    if of != trials:
        return FAIL, f"{of} trials where {trials} were asked for"
    if same != of:
        return FAIL, f"the same outcome in {same} of {of} trials"
    return PASS, f"the same outcome in {same} of {of} trials"


def run(command: list[str | Path], env: dict[str, str]) -> tuple[int, str]:
    done = subprocess.run([str(c) for c in command], cwd=ROOT, env=env, capture_output=True, text=True)
    return done.returncode, done.stdout + done.stderr


def pytest_line(line: Line, select: list[str], expected: int, env: dict[str, str]) -> None:
    code, text = run([sys.executable, "-m", "pytest", "-q", "-p", "no:cacheprovider", *select], env)
    line.status, line.why = judge_pytest(code, text, expected)
    line.detail = text.strip().splitlines()[-1] if text.strip() else ""


def session_line(line: Line, xcon: Path | None, env: dict[str, str]) -> None:
    if xcon is None:
        line.status, line.why = WAITING, "no checkout of wl-xcon was given (`--xcon PATH` or `WLXE_XCON`): not run, not guessed"
        return
    example = (ROOT / "cameras" / "example.toml").read_text(encoding="utf-8")
    results = []
    with tempfile.TemporaryDirectory() as folder:
        for rate in RATES_HZ:
            text = "\n".join(f"rate_hz = {rate}.0" if row.split(" ")[0] == "rate_hz" else row for row in example.split("\n"))
            camera = Path(folder) / f"camera-{rate}.toml"
            camera.write_text(text, encoding="utf-8")
            code, said = run([sys.executable, "tools/try_session.py", "--xcon", xcon, "--trials", TRIALS, "--camera", camera], env)
            status, why = judge_session(code, said, TRIALS)
            results.append((rate, status, why))
    bad = [f"{rate}/s: {why}" for rate, status, why in results if status != PASS]
    line.status = FAIL if bad else PASS
    line.why = "; ".join(bad) if bad else "; ".join(f"{rate}/s: {why}" for rate, _, why in results)


def lines(args, env) -> list[Line]:
    wanted = {int(n) for n in args.only.split(",")}
    done = [
        Line(1, f"A whole session through images, {TRIALS} trials, at {RATES_HZ[0]} and at {RATES_HZ[1]} a second"),
        Line(2, "The finder at P4 over noise 24, 45 and 90, beside the best possible fit"),
        Line(3, "Every fault of Task 11"),
        Line(4, "8 hours at full rate on a lab Linux PC",
             why="there is no lab Linux PC yet, and the PI has not answered the plan's question about the lab's PCs"),
        Line(5, "A file compressed, copied, checked and restored bit for bit"),
        Line(6, "The records between two PCs", why="there are no two Linux PCs joined by a cable yet; the plan's question to the PI is not answered"),
    ]
    for line in done:
        if line.number not in wanted:
            line.why = "not asked for in this run (`--only`)"
            continue
        started = time.monotonic()
        if line.number == 1:
            session_line(line, args.xcon, env)
        elif line.number == 2:
            pytest_line(line, FINDER_SELECT, FINDER_EXPECTED, env)
        elif line.number == 3:
            pytest_line(line, FAULT_SELECT, FAULT_EXPECTED, env)
        elif line.number == 5:
            pytest_line(line, COPY_SELECT, 4, env)
        line.seconds = time.monotonic() - started
    return done


def _read(*command: str) -> str:
    return subprocess.run(command, capture_output=True, text=True, cwd=ROOT).stdout.strip()


def xcon_commit(xcon: Path | None, stated: str | None) -> str:
    """Which wl-xcon line 1 ran against: as the person running it said, or its checkout's own; an export has none to read."""
    if stated:
        return f"{stated} (as stated by whoever ran this)"
    if xcon is None:
        return "none given"
    said = subprocess.run(["git", "-C", str(xcon), "rev-parse", "--show-toplevel", "--short", "HEAD"], capture_output=True, text=True).stdout.split()
    # Only its own: an export inside some other checkout would otherwise be given that one's commit.
    if len(said) == 2 and Path(said[0]).resolve() == xcon.resolve():
        return said[1]
    return "not known: the copy given is no git checkout of its own, and `--xcon-commit` was not given"


def record(done: list[Line], machine: str, date: str, against: str = "none given") -> str:
    load = os.getloadavg()[0]
    rows = "\n".join(f"| {line.number} | {line.what} | **{line.status}** | {line.why or '-'} |" for line in done)
    counts = {s: sum(line.status == s for line in done) for s in (PASS, FAIL, WAITING)}
    commit = _read("git", "rev-parse", "--short", "HEAD")
    dirty = " and the changes committed with this record" if _read("git", "status", "--porcelain") else ""
    machine_says = f"{platform.processor() or platform.machine()}, {os.cpu_count()} cores, {platform.system()} {platform.release()} {platform.machine()}"
    return f"""# Stage 0: what runs without hardware ({date}, {machine})

**Everything here ran in simulation on a development machine ({platform.system()}), with nothing done to keep it quiet. It says nothing
of a rig, of a camera, or of the tracker PC.** A pass means the simulated parts agree as the plan asked; no speed or precision here is
a claim for hardware.

{counts[PASS]} pass, {counts[FAIL]} fail, {counts[WAITING]} waiting.

| Line | What | Result | Why, or what it saw |
|---|---|---|---|
{rows}

- **Waiting** is not a pass: lines 4 and 6 stay open until the lab has a Linux PC with two fast drives, and two Linux PCs joined by a cable.
  Their tools are ready (`tools/measure_write.py`, `measure_clock.py`, `measure_path.py`, `measure_transport.py`; `docs/measurements/README.md`).
  The plan's question to the PI about which lab PCs may be used is not answered.
- **A pass** needs what ran to end well and to have run as many checks as were asked for, none skipped. This script breaks nothing itself:
  that a line can fail is shown by its tests' own breaks, in the build's reports, and not by this record.
- **wl-xcon, for line 1:** {against}.
- **Time each line took:** {", ".join(f"{line.number}: {line.seconds:.0f} s" for line in done)}.
- **Machine:** {machine_says}. Load over the last minute at the end: {load:.1f}. **Commit:** {commit}{dirty}. **Script:** `tools/stage0.py`.
"""


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.partition("\n\n")[0])
    parser.add_argument("--machine", default="dev-mac", help="the kind of machine, never its name: dev-mac")
    parser.add_argument("--xcon", type=Path, default=os.environ.get("WLXE_XCON"), help="a checkout of wl-xcon, for line 1")
    parser.add_argument("--xcon-commit", default=None, help="wl-xcon's commit, for a copy that is no git checkout (an export)")
    parser.add_argument("--date", default=datetime.date.today().isoformat())
    parser.add_argument("--only", default="1,2,3,4,5,6", help="which lines to run, for a quick look; the record then says the rest were not asked for")
    parser.add_argument("--out", type=Path, default=None, help="where the record goes, if not docs/measurements/simulation/<date>-stage-0.md")
    args = parser.parse_args(argv)
    env = {**os.environ, "PYTHONPATH": str(ROOT)}
    done = lines(args, env)
    out = args.out or ROOT / "docs" / "measurements" / "simulation" / f"{args.date}-stage-0.md"
    out.parent.mkdir(parents=True, exist_ok=True)
    against = xcon_commit(args.xcon, args.xcon_commit) if any(line.number == 1 and line.status != WAITING for line in done) else "line 1 did not run"
    out.write_text(record(done, args.machine, args.date, against), encoding="utf-8")
    for line in done:
        print(f"{line.number}. {line.status:8} {line.what}: {line.why or '-'}")
    print(f"written: {out}")
    return 1 if any(line.status == FAIL for line in done) else 0


if __name__ == "__main__":
    raise SystemExit(main())
