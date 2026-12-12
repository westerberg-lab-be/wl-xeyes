# CHECKPOINT — wl-xeyes

Rewritten in place at the end of every session; what moved is in `git log`.

## Where the build is (2026-12-12)

**The repository exists and holds its skeleton.** The PI approved the design that day ("Approve it").
A C++20 library with one function (`xeyes::version`), a Python package that imports, and their tests.
Nothing finds an eye yet. **No camera is chosen, nothing is ordered, nothing has been measured.**

- **The design:** `docs/superpowers/specs/2026-12-12-wl-xeyes-design.md`. The PI's decisions:
  `docs/decisions.md`. The four studies behind it: `docs/research/`.
- **The clean room:** `CLEANROOM.md`. Read it before any web search.
- **Built and tested by hand** on a development Mac (Apple clang 21, Python 3.13) and in an Ubuntu
  24.04 container (arm64) with CI's own steps: g++, g++ with the sanitizers, clang++, and pytest. GitHub
  has not run the workflows yet.

## What is next

The plan for the work that needs no hardware:
`docs/superpowers/plans/2026-12-12-wl-xeyes-no-hardware.md`.

## Open with the PI

Nothing from this session. Two dates from the design: **29 January 2027** to order a fast camera
pair, **12 February** to order the Blackfly pair as the 500/s fallback. Both are the PI's purchases.
