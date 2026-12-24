#!/usr/bin/env python3
"""What it costs when images go missing or come too late to be measured: weakness A8's wait, on an eye that never moves.

    python tools/measure_gaps.py [--program build/xgaze-find]

After 10 ms or more without a good value the first one waits for the next image to agree with it, and that one must come less than 10 ms
later. So while images keep coming 10 ms or more apart there is no signal: "Give no eye position" (the PI, 2026-12-24; docs/decisions.md).
The judge alone (`xgaze-find --judge`) is given the same finding again and again, at the pulses of the images that arrive. **No time here
was measured: each is the count of missing images times the time between two.** The record is
`docs/measurements/simulation/2026-12-21-comparison-fixes.md`.
"""

from __future__ import annotations

import argparse
import csv
import io
import random
import subprocess
from itertools import pairwise
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
#: An eye with nothing wrong, 30 um a pixel, as `xgaze-find --judge` reads it after the pulse (tests/test_validity.py, `WELL`).
WELL = "200,170,167,137,0,64,194.6,197.5,7200,1.33,1.1,218.9,156.5,90,1.07,1.0,2.0,3.6,-4.0,0,0,0,0,0"


def marks(program: str, rate_hz: int, pulses: list[int]) -> list[int]:
    """The fine signal's mark at each pulse; the coarse one's is the same, or this ends."""
    command = [program, "--judge", "--um-per-px", "30.0", "--rate-hz", str(float(rate_hz))]
    run = subprocess.run(command, input="".join(f"{p},{WELL}\n" for p in pulses), capture_output=True, text=True, check=True)
    rows = list(csv.DictReader(io.StringIO(run.stdout)))
    assert len(rows) == len(pulses) and all(row["fine_mark"] == row["coarse_mark"] for row in rows)
    return [int(row["fine_mark"]) for row in rows]


def tell(program: str, rate_hz: int, pulses: list[int]) -> str:
    """The first five images are the eye's in full, and counted in no number but as the start of the first stretch."""
    said = marks(program, rate_hz, pulses)
    ms = 1000 / rate_hz
    good = [p for p, mark in zip(pulses, said, strict=True) if mark == 0]
    longest = max((b - a for a, b in pairwise([*good, pulses[-1]])), default=0) * ms
    losses = sum((b - a) * ms >= 10 and b - a > 1 for a, b in pairwise(pulses[4:]))
    return (f"{len(said) - 5} measured, {losses} losses of 10 ms or more: {said[5:].count(0)} good, {said[5:].count(6)} not believable, "
            f"longest without a good one {longest:.0f} ms")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--program", default=str(ROOT / "build" / "xgaze-find"))
    program = parser.parse_args().program
    print("120 images, 1000 images a second: after each gap this many, 2 ms apart")
    for gap in (9, 10, 12, 20, 50):
        for group in (1, 2, 3, 5):
            pulses = list(range(5))
            for k in range(120):
                pulses.append(pulses[-1] + (2 if k % group else gap))
            print(f"  gap {gap} ms, {group}: {tell(program, 1000, pulses)}")
    print("5000 images, 500 a second, of which this part arrives, at random")
    for part in (0.5, 0.3, 0.2, 0.1, 0.05):
        dice = random.Random(7)
        pulses = [*range(5), *(5 + k for k in range(5000) if dice.random() < part)]
        print(f"  {part:.0%}: {tell(program, 500, pulses)}")


if __name__ == "__main__":
    main()
