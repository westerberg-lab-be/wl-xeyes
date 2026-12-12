# How long a message takes there and back (2026-12-12, dev-mac)

**Loopback on one machine: there was no cable and no second PC, so this says nothing of the rig and is never quoted for
it.** It shows that the tool and the two ends work.

| There and back | A time message, 32 bytes | Five samples, 728 bytes |
|---|---|---|
| Middle | 87.7 µs | 90.3 µs |
| 99% | 157.5 µs | 141.1 µs |
| 99.9% | 995.2 µs | 201.4 µs |
| Longest | 6,392.3 µs | 1,136.8 µs |

- **What:** plain UDP, from the program on one side to the program on the other and back, one at a time, 1000 a second.
- **Counted:** 32 bytes: messages 30000, not back within 100 ms 0; 728 bytes: messages 30000, not back within 100 ms 0.
- **ZeroMQ is not measured yet** (the plan's Task 10 brings it). Until then there is no comparison here to choose by.
- **Machine:** Apple M3 Max, 14 cores, Darwin arm64, nothing done to keep it quiet. Load over the last
  minute: 4.9 before, 4.9 after.
- **Build:** RelWithDebInfo, commit 8559c95 and the changes committed with this record. **Script:** `tools/measure_transport.py`. The numbers: `2026-12-12-transport.csv`.

## What the two-PC run needs

Two Linux PCs joined by one network cable, with nothing else on it, and this repository built on both.

1. **On the rig's PC:** `build/xeyes-measure rig --at 0.0.0.0:9200`. Stop it with Ctrl-C when all is done.
2. **On the tracker's PC:** `python tools/measure_transport.py --machine linux-pair --cable HOST:9200`,
   with the rig's PC's address on that cable for `HOST`.

It writes `2026-MM-DD-transport-cable.md` in a folder named for the kind of machine.
