# How long a message takes there and back (2026-12-12, dev-mac)

**Loopback on one machine: there was no cable and no second PC, so this says nothing of the rig and is never quoted for
it.** It shows that the tool and the two ends work.

| There and back | UDP: a time message, 32 bytes | ZeroMQ: a time message, 32 bytes | UDP: five samples, 728 bytes | ZeroMQ: five samples, 728 bytes |
|---|---|---|---|---|
| Middle | 96.2 µs | 134.5 µs | 81.5 µs | 130.2 µs |
| 99% | 127.3 µs | 207.3 µs | 149.9 µs | 200.5 µs |
| 99.9% | 161.4 µs | 261.4 µs | 574.5 µs | 257.8 µs |
| Longest | 258.5 µs | 1,265.5 µs | 15,401.4 µs | 941.2 µs |

- **What:** from the program on one side to the program on the other and back, one at a time, 1000 a second. UDP is plain; ZeroMQ is
  4.3.5 over TCP, `DEALER` to `ROUTER`.
- **Counted:** UDP, 32 bytes: messages 30000, not back within 100 ms 0; ZeroMQ, 32 bytes: messages 30000, not back within 100 ms 0; UDP, 728 bytes: messages 30000, not back within 100 ms 0; ZeroMQ, 728 bytes: messages 30000, not back within 100 ms 0.
- **Machine:** Apple M3 Max, 14 cores, Darwin arm64, nothing done to keep it quiet. Load over the last
  minute: 9.2 before, 7.3 after.
- **Build:** RelWithDebInfo, commit 8ac3396 and the changes committed with this record. **Script:** `tools/measure_transport.py`. The numbers: `2026-12-12-transport.csv`.

## What the two-PC run needs

Two Linux PCs joined by one network cable, with nothing else on it, and this repository built on both.

1. **On the rig's PC:** `build/xeyes-measure rig --at 0.0.0.0:9200`. Stop it with Ctrl-C when all is done.
2. **On the tracker's PC:** `python tools/measure_transport.py --machine linux-pair --cable HOST:9200`,
   with the rig's PC's address on that cable for `HOST`.

It writes `2026-MM-DD-transport-cable.md` in a folder named for the kind of machine.
