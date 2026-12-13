# CHECKPOINT — wl-xeyes

Rewritten in place at the end of every session; what moved is in `git log`.

## Where the build is (2026-12-13)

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
- **Task 4 is built: the cameras.** One interface, `include/xeyes/camera.hpp`, with three back ends that need
  no hardware: simulated with faults on request, played from a file, and pushed image by image through a
  socket. `docs/contracts/raw-video.md` is the record they share, read and written in Python by
  `wl_xeyes/rawvideo.py`. A camera's numbers come from its toml file, and none has a default.
- **Task 5 is built: the program, `xeyes-track`.** Pictures from two cameras in, one sample a pulse out
  (`include/xeyes/track.hpp`: five threads; `pair.hpp`, `send.hpp`, `setup.hpp`). wl-xcon's simulated session has run
  through it: its simulated animal's gaze is drawn as pictures, found, sent, and read by wl-xcon through a bridge
  (`wl_xeyes/xconsim.py`, `bridge.py`, test tools both), with the outcomes wl-xcon's own simulation gives.
- **Task 6 is built: the files a session leaves.** `docs/contracts/xeyes-files.md`, written by `include/xeyes/record.hpp` on
  threads of its own and read by `wl_xeyes/files.py`, whose `check()` names what is missing, cut or damaged. Two places: the
  session's `xeyes/` folder, and a storage root for video and patches that a person must name. Golden sessions at 1000/s and
  500/s: `tests/golden/files-v1/`. **The format is version 0 until wl-xpreproc agrees**, and no real session may name `xeyes`
  in a DONE until its reader is merged. A restarted program cannot go on in the
  same folder yet (Task 11).
- **Task 7 is built: the rig's time on every sample, and its error.** `include/xeyes/clock.hpp`; the rules, and when a time is a
  promise, are `docs/contracts/time-messages.md`. `xeyes-track --time HOST:PORT` asks the rig; `python -m wl_xeyes.timepeer` stands in for it. Two
  things must be there before a sample says "trusted": the rig's answers, and the camera's `image_delay_ms` in its file, which only
  a bench can give (XY-024). Tried on simulated clocks. The three cable tools have run on loopback only; how to run them
  between two PCs is in `docs/measurements/README.md` (XY-023).
  The files hold each sample's times as they were sent, this PC's own beside them, and every exchange of times with the rig.
- **Task 8 is built: the drives.** `xeyes-copy --from FOLDER --to FOLDER` takes a recording's video and patches, or a session's numbered recordings, to the lab's
  storage: packed without loss (`src/packed.hpp`, `wl_xeyes/packed.py`), read back from there, compared with the sum taken while recording, and only
  then removed here. **The lab's storage needs its mark first, once: `xeyes-copy --mark FOLDER`, while it is mounted.** The order of the steps is the head of
  `src/copy.cpp`; `tests/test_copy.py` kills it, damages the copy, swaps the storage and begins a session at every one of them. The recorder says how many hours fit and keeps less as the drive
  fills (`include/xeyes/space.hpp`). Written at full rate for a minute on a development machine only; the 8 hours wait for a PC (XY-028).
  The console sees it all in `state`: the hours left, what was given up and why, and how many files wait to be copied; `check` says before a start
  whether the planned hours fit. `src/storage_watch.hpp` looks at the drive on a thread of its own, so one that stands still keeps no answer.
- **Task 9 is built: how fine and coarse gaze join, and the fast saccade rule**, for wl-xcon to build.
  `docs/contracts/joining.md`, the reference `wl_xeyes/join.py`, golden traces in `tests/golden/join-v1/`, and what
  simulated gaze gave in `docs/measurements/simulation/2026-12-12-joining.md`. On simulated eyes only. Its 50 ms wait
  before scoring is welfare item 3: wl-xcon builds it, and the PI reviews it before any animal.
- **Task 10 is built: the console's side.** `xeyes-track --control HOST:PORT` answers commands (`docs/contracts/control.md`, golden pairs in
  `tests/golden/control-v1/`) and sends small pictures. Settings change between trials only, at one pulse for both eyes. `suggest` gives
  better settings with their reasons, and a person accepts them. **Two small welfare files, not yet reviewed:** the lamp's levels
  (`include/xeyes/lamp.hpp`, `src/lamp.cpp`: 88 W/m² is the highest there is; no real lamp is driven) and the motors' confirmation
  (`motors.hpp`, `motors.cpp`: no motors yet). The build now fetches ZeroMQ, a shared library of its own.
- **Task 12 is built: reading a recording again, and the report against OpenIris.** `xeyes-retrack SESSION STORAGE [--settings FILE]` takes one recording's two
  folders and writes `improved/<n>/` beside the video: from the video where there is one, from the kept pixels elsewhere, and each row says which
  (`docs/contracts/improved.md`, read by `wl_xeyes/improved.py`). Nothing recorded is touched. `python -m wl_xeyes.compare` is the design's §8: four tests, each pass, fail
  or not enough, as a page and as JSON. What each does, what the two labelers do and what OpenIris's operator hands over: `docs/contracts/comparing.md`. **It has seen
  simulated pairs only.** Whoever works on it keeps the strictest clean-room limits: they judge the two programs.
- **The console's eye pages are mock-ups**, `docs/mockups/` (open `always.html`): simulated eyes, really drawn and found, and made-up
  counts. Made by `tools/make_mockups.py`. wl-xcon builds the real ones after the PI has judged these (`docs/asks/wl-xcon.md`, part 4).
- **The design:** `docs/superpowers/specs/2026-12-12-wl-xeyes-design.md`. The PI's decisions:
  `docs/decisions.md`. The four studies behind it: `docs/research/`.
- **The clean room:** `CLEANROOM.md`. Read it before any web search.
- **pytest needs the C++ built first**, in `build/` or where `XEYES_BUILD` says: it runs C++'s reading of
  each message and each video beside Python's (`xeyes_live_echo`, `xeyes_raw_echo`), and the finder's tests
  run `xeyes-find`, the sessions run `xeyes-track`, and the files' tests that and `xeyes_record_tool`.
- **The sessions also need a checkout of wl-xcon**, inside or beside this repository or where `WLXE_XCON` points; without one
  they are skipped, and with `WLXE_REQUIRE_XCON=1` (CI) that fails. It is read, never changed.
- **To play a session by hand:** `python tools/try_session.py --xcon PATH`, 20 trials. To run the
  program alone on two videos: `build/xeyes-track --left file:L --right file:R --settings FILE --to HOST:PORT`, or
  `sim:` to go round and round, and `--record DIR/xeyes --storage NAME=ROOT --under PATH` to keep it; a settings file needs one line, `camera = "PATH"` (`include/xeyes/setup.hpp`).
- **Races:** `cmake -S . -B build-threads -G Ninja -DXEYES_SANITIZE_THREADS=ON`, then `xeyes_tests`. The full check does it.
- **`pytest -q` leaves out tests marked `long`**: the finder's and the joining's whole statistical runs. The full
  check adds them: `pytest -q -m "long or not long"`.
- **The mock-ups' test opens them in a browser**: `python -m playwright install chromium`, or an installed Chrome; without one it is skipped, and with
  `WLXE_REQUIRE_BROWSER=1` (CI) that fails.
- **What we ask of the neighbors, and what they answered:** `docs/asks/`. wl-sync and wl-xpreproc have
  answered, and wl-xpreproc is to be told what Task 6 built (the last part of its file); wl-xcon's four parts and wl-stack's
  have not been sent yet.

## What is next

**Task 11 (faults and restarts)**, which also numbers a session's recordings (XY-027), **then Task 13.** The builders' clean-room limits differ: read the plan's Global Constraints first. Whoever built Task 5 has read wl-xcon's `eye.py` and changes nothing of Tasks 2, 3 and 12.

Every new module in `wl_xeyes/` gets a line in `tools/mutation_gate.py` (`RETURNS`), or the full check fails.

## Open with the PI

1. **Where the camera and the lamp stand.** By a ray trace through a published human eye (a simulation,
   `docs/measurements/simulation/2026-12-12-lamp-reach.md`), the design's layout reaches less than it said:
   P1 safely over about 76% of the screen, not 83% (71-86% for other plausible corneas), and with a small
   pupil (3.4 mm) P4 over 44% of the gaze within 10°, not 87%. The camera's steep angle, 35° below, is the
   cause. A scratch run of the same trace gives 89% and 90% with camera and lamp side by side, both 25° below.
2. **Which lab PCs may the 8-hour writing test and the two-PC delay test use, and when?** The plan's
   last section has the choices. It holds up Task 7's two-PC records (XY-023) and Task 8's long run (XY-028), which writes 29 TB to a drive.
3. **Where full video lives** (`docs/asks/wl-xpreproc.md`): the storage root on the lab's storage. The recorder has no
   default for it, so it holds up the first real session and nothing before.
4. **The mock-ups of the console's eye pages**: five, in `docs/mockups/`. wl-xcon waits for a yes or changes before building them.
5. **The lamp's and the motors' code** (welfare items 2 and 4) needs the PI's review before a real lamp or motor is connected.
6. **How strict four points of the comparison are**, before any result is seen (`docs/contracts/comparing.md`): what counts as a usable sample of OpenIris's; "no more noise" read as at most
   1.00 times to two decimals; the 1 arcmin at each dot taken after a difference in scale is removed; and "inside a blink" read as the pupil's middle covered.
7. Two dates from the design: **29 January 2027** to order a fast camera pair, **12 February** to order
   the Blackfly pair as the 500/s fallback. Both are the PI's purchases.
