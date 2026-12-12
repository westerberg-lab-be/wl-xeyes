# CHECKPOINT — wl-xeyes

Rewritten in place at the end of every session; what moved is in `git log`.

## Where the build is (2026-12-12)

**Building what needs no hardware**, by the plan `docs/superpowers/plans/2026-12-12-wl-xeyes-no-hardware.md`,
13 tasks. Branch `build-1`, each task on a branch of its own. **No camera is chosen, nothing is ordered,
nothing has been measured.**

- **Task 1 is built: the live sample's format.** What goes to wl-xcon is fixed byte by byte:
  `docs/contracts/live-sample.md`, packed and unpacked in C++ (`include/xeyes/live.hpp`) and Python
  (`wl_xeyes/live.py`), with golden files both read (`tests/golden/live-v1/`).
- **Task 2 is built: simulated eyes with known truth.** `wl_xeyes/simeyes.py` draws pictures,
  `simmotion.py` moves the eye, `cameras.py` reads `cameras/example.toml`, `reach.py` works out how far one
  lamp reaches.
- **Task 3 is built: the finder, and good or not good**, twice: in numpy (`wl_xeyes/finder.py`, `validity.py`), slow and
  the judge, and in C++ (`include/xeyes/finder.hpp`, `validity.hpp`), which runs. **A fix in one is made in the other.**
  `xeyes-find` runs the C++ on a file of pictures; `fitbound.py` is the best any fit can do. Nothing runs it on a camera
  yet. Every setting was set on simulated eyes and is re-set on the bench (XY-008). Its time on a development machine:
  `docs/measurements/dev-mac/`.
- **The design:** `docs/superpowers/specs/2026-12-12-wl-xeyes-design.md`. The PI's decisions:
  `docs/decisions.md`. The four studies behind it: `docs/research/`.
- **The clean room:** `CLEANROOM.md`. Read it before any web search.
- **pytest needs the C++ built first**, in `build/` or where `XEYES_BUILD` says: it runs C++'s reading of
  each message beside Python's (`xeyes_live_echo`), and the finder's tests run `xeyes-find`.
- **`pytest -q` leaves out tests marked `long`**: the finder's whole statistical runs. The full check adds them:
  `pytest -q -m "long or not long"`.
- **What we ask of the neighbors, and what they answered:** `docs/asks/`. wl-sync and wl-xpreproc have
  answered; wl-xcon's has not been sent yet.

## What is next

**Task 4 (simulated camera)**, then Task 5, the first full simulated session read by wl-xcon. Their builders'
clean-room limits differ: read the plan's Global Constraints first.

Every new module in `wl_xeyes/` gets a line in `tools/mutation_gate.py` (`RETURNS`), or the full check fails.

## Open with the PI

1. **Where the camera and the lamp stand.** By a ray trace through a published human eye (a simulation,
   `docs/measurements/simulation/2026-12-12-lamp-reach.md`), the design's layout reaches less than it said:
   P1 safely over about 76% of the screen, not 83% (71-86% for other plausible corneas), and with a small
   pupil (3.4 mm) P4 over 44% of the gaze within 10°, not 87%. The camera's steep angle, 35° below, is the
   cause. A scratch run of the same trace gives 89% and 90% with camera and lamp side by side, both 25° below.
2. **Which lab PCs may the 8-hour writing test and the two-PC delay test use, and when?** The plan's
   last section has the choices. It holds up nothing before Tasks 7 and 8.
3. **Where full video lives** (`docs/asks/wl-xpreproc.md`), before Task 6.
4. Two dates from the design: **29 January 2027** to order a fast camera pair, **12 February** to order
   the Blackfly pair as the 500/s fallback. Both are the PI's purchases.
