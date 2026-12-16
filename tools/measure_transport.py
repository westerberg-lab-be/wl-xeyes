#!/usr/bin/env python3
"""How long a message takes to the rig's PC and back, by plain UDP and by ZeroMQ, and the record of it.

    python tools/measure_transport.py --machine dev-mac [--cable HOST:PORT] [--messages 60000]

`tools/cable.py` says how to run it between two PCs. A thousand a second, one at a time, in two sizes: a time message, and a live
sample with four older ones behind it. ZeroMQ is what carries the commands and the small pictures here (4.3.5, over TCP); samples and
time messages go by UDP. wl-xcon's record of the choice waits for this comparison **on a cable**.
"""

from __future__ import annotations

import cable

SIZES = {32: "a time message, 32 bytes", 728: "five samples, 728 bytes"}
WAYS = {"udp": "UDP", "zmq": "ZeroMQ"}


def main(argv: list[str] | None = None) -> None:
    with cable.run("transport", __doc__, argv, messages=60_000) as (run, args):
        taken = {(way, size): run.measure(way, "--rig", run.rig, "--messages", args.messages, "--bytes", size)
                 for size in SIZES for way in WAYS}
    spreads = [cable.spread(rows[:, 0]) for rows, _ in taken.values()]
    table = ["| There and back | " + " | ".join(f"{WAYS[way]}: {SIZES[size]}" for way, size in taken) + " |", "|---" * (len(taken) + 1) + "|"]
    for lines in zip(*spreads, strict=True):
        table.append(f"| {lines[0][0]} | " + " | ".join(line[1] for line in lines) + " |")
    run.write("How long a message takes there and back", f"""
{chr(10).join(table)}

- **What:** from the program on one side to the program on the other and back, one at a time, 1000 a second. UDP is plain; ZeroMQ is
  4.3.5 over TCP, `DEALER` to `ROUTER`.
- **Counted:** {"; ".join(f"{WAYS[way]}, {size} bytes: {lost}" for (way, size), (_, lost) in taken.items())}.
""", "from_us," + ",".join(f"{way}_{size}_bytes" for way, size in taken), cable.counted(*(rows[:, 0] for rows, _ in taken.values())),
              "python tools/measure_transport.py --machine linux-pair --cable HOST:9200")


if __name__ == "__main__":
    main()
