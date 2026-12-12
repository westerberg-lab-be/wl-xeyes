# CHECKPOINT — wl-xeyes

Rewritten in place at the end of every session; what moved is in `git log`.

## Where the build is (2026-12-12)

**The skeleton, and the live sample's format (the plan's Task 1).** What goes to wl-xcon is fixed byte by
byte: `docs/contracts/live-sample.md`, packed and unpacked in C++ (`include/xeyes/live.hpp`) and Python
(`wl_xeyes/live.py`), with golden files both read (`tests/golden/live-v1/`) and the reader wl-xcon's is
judged by.

**The cameras (the plan's Task 4).** One interface, `include/xeyes/camera.hpp`, with three back ends that
need no hardware: simulated with faults on request, played from a file, and pushed image by image through
a socket. `docs/contracts/raw-video.md` is the record all of them share, read and written in Python by
`wl_xeyes/rawvideo.py`. A camera's numbers come from its toml file (`load_camera`), and none has a default.

Nothing finds an eye yet. **No camera is chosen, nothing is ordered, nothing has been measured.**

- **The design:** `docs/superpowers/specs/2026-12-12-wl-xeyes-design.md`. The PI's decisions:
  `docs/decisions.md`. The four studies behind it: `docs/research/`.
- **The clean room:** `CLEANROOM.md`. Read it before any web search.
- **pytest needs the C++ built first**, in `build/` or where `XEYES_BUILD` says: it runs C++'s reading of
  each message and each video beside Python's (`xeyes_live_echo`, `xeyes_raw_echo`).
- **What we ask of the neighbors:** `docs/asks/`. Nothing has been sent yet.

## What is next

The plan for the work that needs no hardware:
`docs/superpowers/plans/2026-12-12-wl-xeyes-no-hardware.md`, 13 tasks, on branch `build-1`. **Task 1 is
done, and Task 4 (cameras). Task 2 (simulated eyes) needs nothing from them.** Task 3 (finder) follows 2, and
Task 5 gives the first full simulated session read by wl-xcon. Its builders' clean-room limits differ by
task: read the plan's Global Constraints first.

## Open with the PI

1. **Which lab PCs may the 8-hour writing test and the two-PC delay test use, and when?** The plan's
   last section has the choices. It holds up nothing before Tasks 7 and 8.
2. Two dates from the design: **29 January 2027** to order a fast camera pair, **12 February** to order
   the Blackfly pair as the 500/s fallback. Both are the PI's purchases.
