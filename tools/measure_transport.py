#!/usr/bin/env python3
"""How long a message takes to the rig's PC and back by plain UDP, and the record of it.

    python tools/measure_transport.py --machine dev-mac [--cable HOST:PORT] [--messages 60000]

`tools/cable.py` says how to run it between two PCs. A thousand a second, one at a time, in two sizes: a time message, and a live
sample with four older ones behind it. **The comparison with ZeroMQ, which wl-xcon's record of the choice waits for, is not here
yet:** ZeroMQ comes into this repository with the plan's Task 10, which adds its column.
"""

from __future__ import annotations

import cable

SIZES = {32: "A time message, 32 bytes", 728: "Five samples, 728 bytes"}


def main(argv: list[str] | None = None) -> None:
    with cable.run("transport", __doc__, argv, messages=60_000) as (run, args):
        taken = {size: run.measure("udp", "--rig", run.rig, "--messages", args.messages, "--bytes", size) for size in SIZES}
    spreads = [cable.spread(rows[:, 0]) for rows, _ in taken.values()]
    table = ["| There and back | " + " | ".join(SIZES.values()) + " |", "|---" * (len(SIZES) + 1) + "|"]
    for lines in zip(*spreads, strict=True):
        table.append(f"| {lines[0][0]} | " + " | ".join(line[1] for line in lines) + " |")
    run.write("How long a message takes there and back", f"""
{chr(10).join(table)}

- **What:** plain UDP, from the program on one side to the program on the other and back, one at a time, 1000 a second.
- **Counted:** {"; ".join(f"{size} bytes: {lost}" for size, (_, lost) in taken.items())}.
- **ZeroMQ is not measured yet** (the plan's Task 10 brings it). Until then there is no comparison here to choose by.
""", "from_us," + ",".join(f"{size}_bytes" for size in SIZES), cable.counted(*(rows[:, 0] for rows, _ in taken.values())),
              "python tools/measure_transport.py --machine linux-pair --cable HOST:9200")


if __name__ == "__main__":
    main()
