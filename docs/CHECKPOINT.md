# CHECKPOINT — wl-xeyes

Rewritten in place at the end of every session; what moved is in `git log`.

## Where the build is (2026-12-12)

**Building what needs no hardware**, by the plan `docs/superpowers/plans/2026-12-12-wl-xeyes-no-hardware.md`,
13 tasks. Branch `build-1`, each task on a branch of its own. **No camera is chosen, nothing is ordered,
nothing has been measured.**

- **Task 2 is built: simulated eyes with known truth.** `wl_xeyes/simeyes.py` draws pictures,
  `simmotion.py` moves the eye, `cameras.py` reads `cameras/example.toml`, `reach.py` works out how far one
  lamp reaches. Nothing finds an eye yet.
- **The design:** `docs/superpowers/specs/2026-12-12-wl-xeyes-design.md`. The PI's decisions:
  `docs/decisions.md`. The four studies behind it: `docs/research/`.
- **The clean room:** `CLEANROOM.md`. Read it before any web search.

## What is next

Tasks 1 (sample format) and 4 (simulated camera) need nothing. **Task 3 (finder) can start on Task 2.**
Task 5 gives the first full simulated session read by wl-xcon. Their builders' clean-room limits differ:
read the plan's Global Constraints first.

Every new module in `wl_xeyes/` gets a line in `tools/mutation_gate.py` (`RETURNS`), or the full check fails.

## Open with the PI

1. **The lamp reaches less of the screen than the design said: about 76% safely, not 83%**, by a ray trace
   through a published human eye, and 71-86% for other plausible corneas
   (`docs/measurements/simulation/2026-12-12-lamp-reach.md`). With a small pupil (3.4 mm) the precise signal
   covers 44% of the gaze within 10°, not 87%. He has not been told yet.
2. **Which lab PCs may the 8-hour writing test and the two-PC delay test use, and when?** The plan's
   last section has the choices. It holds up nothing before Tasks 7 and 8.
3. Two dates from the design: **29 January 2027** to order a fast camera pair, **12 February** to order
   the Blackfly pair as the 500/s fallback. Both are the PI's purchases.
