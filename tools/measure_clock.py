#!/usr/bin/env python3
"""How well the rig's clock is known from time messages, and the record of it.

    python tools/measure_clock.py --machine dev-mac [--cable HOST:PORT] [--seconds 120]

`tools/cable.py` says how to run it between two PCs. Asks ten times a second, as `xeyes-track --time` does, and before taking in
each answer writes down what the answers so far say of the rig's clock. **On loopback both ends read one clock, so the true
difference is 0 and the true error is known.** Between two PCs it is not; there each new answer, whose own four times prove
limits for the rig's clock, is held against what was said before it came.
"""

from __future__ import annotations

import cable
import numpy as np


def broken(rows: np.ndarray) -> int:
    """Of the trusted rows, how many said a time and an error that the answer then proved impossible."""
    sent, received, answered, came, said, error, trusted = rows.T
    # At `came` the rig's clock is at least `answered`, and at most `received` plus all the time since `sent`, at the most a
    # clock may run fast (500 parts per million: docs/contracts/time-messages.md).
    most = received + (came - sent) + (came - sent) // 2000
    return int(np.sum((trusted == 1) & ((said + error < answered) | (said - error > most))))


def main(argv: list[str] | None = None) -> None:
    with cable.run("clock", __doc__, argv, seconds=120) as (run, args):
        rows, lost = run.measure("clock", "--rig", run.rig, "--seconds", args.seconds)
    trusted = rows[rows[:, 6] == 1]
    if not len(trusted):
        raise SystemExit("the rig's clock was never trusted: run it for longer")
    sent, received, answered, came, said, error, _ = trusted.T
    trip = (came - sent) - (answered - received)
    columns = [("Error stated", cable.spread(error)), ("There and back", cable.spread(trip))]
    if not run.cable:
        off = np.abs(said - came)
        columns.insert(0, ("True error", cable.spread(off)))
    table = ["| | " + " | ".join(name for name, _ in columns) + " |", "|---" * (len(columns) + 1) + "|"]
    for k, row in enumerate(columns[0][1]):
        table.append(f"| {row[0]} | " + " | ".join(values[k][1] for _, values in columns) + " |")
    known = "" if run.cable else f"""- **The true error was inside the stated one in {int(np.sum(off <= error)):,} of {len(trusted):,}.** The most of it that was used: {np.max(off / error):.0%}.
"""
    run.write("How well the rig's clock is known", f"""
{chr(10).join(table)}

{known}- **Answers that proved a time and error said just before them impossible: {broken(rows)}** of {len(trusted):,} trusted.
- **What:** ten questions a second for {args.seconds} s; {lost}. Times taken in the program, not by the network card.
""", "sent,received,answered,came,said,error,trusted", rows,
              "python tools/measure_clock.py --machine linux-pair --cable HOST:9200 --seconds 3600")


if __name__ == "__main__":
    main()
