# CHECKPOINT — wl-xgaze

Rewritten in place at the end of every session, one page; what moved is in `git log`. Last: 2026-12-25, branch `eye-box-build`.

## Now: the eye box, on `eye-box-build`

**Built by [its plan](superpowers/plans/2026-12-25-eye-box.md)**, which names the two designs. `main` is merged in (383f8bf), so the shared code is in `xcore/`. Nothing of
it is on `main`, and nothing is ordered.
- **Task 1 is built and reviewed:** `firmware/`, a Rust workspace at 1.100.0 with one crate, `eyebox-proto`; the markers `kicad` and `ngspice`; the design of 2026-12-12 amended; the asks written.
- **Task 11 is built and reviewed (welfare item 2); the PI approved the levels as built on 2026-12-25.** The eye lamp's levels are 0, 2, 3, 4, 6, 8, 10, 12, 15, 20, then steps of 5 to 70 W/m²
  (`include/xgaze/lamp.hpp`). A console offers 2 first, and nothing asks for it by itself before Task 15. After a restart a level that is gone or not known becomes 0; why, and that a lamp
  refused, is said until a person sets a level. No real lamp is driven.
- **Task 2 is built and was reviewed six times, the last time with nothing that holds the merge; what that look asked for is in. The PI approved the lamps' behavior as built that day; his last answer, that the behavior lamps come back after our own silence too, is built since and was in the sixth look (branch `eye-box-contract`):** [the control contract](contracts/eye-box.md), its reference `wl_xgaze/eyebox.py` and `tests/golden/box-v1/`. The PI decided on
  2026-12-25 what a restart of the box does: "Back on by itself, with memory", but "only after a restart" of its own program, not at the third in 10 minutes, and that the behavior lamps come back alone after every restart in an open session, "at any time", and after our own programs' silence (part 6; Call 21). `traces.json` and `restarts.json` are what the firmware, `eyebox-sim` and the tracker are held to. He has answered on the cable alone (the same rule) and on sessions that nobody closed (no limit). For his next review: the choices marked [dark]. New with wl-xcon: `order` (Call 42; the ask's 7.8).
- **Task 18a is built and reviewed, its review's fixes made:** `pulse_mark`, whether each eye's pulse is certain, is in the live sample (`docs/contracts/live-sample.md`), in both languages, with three golden files. The
  format is still version 1, and what the tracker sends has not changed by a byte: it writes 0, not stated, until Task 18.
- **Task 3 is built and reviewed, no defect found in the format:** `eyebox-proto`, the wire format in Rust, `no_std`, held to `tests/golden/box-v1/` from Rust and from Python (`examples/echo.rs`). It decides nothing; what
  it gives the later tasks is in the plan's Task 3, as built. The reference names one fault otherwise than the contract (XY-153).
- **Settling is built and reviewed** (`docs/contracts/joining.md`): after a saccade the joined gaze goes by the coarse signal until the fine one has settled, and holds go on counting on it, past 10° too (the PI,
  2026-12-25). wl-xcon builds the live half (its XC-978) against it; how long settling lasts waits for a real eye (XY-152).
- **The PI's order (2026-12-25): version 2 of the files comes first**, by its plan (below), then the rest of this box.
- **Then, for the box: Tasks 4 and 8**; 5, 6 and 7; 6a, the box's note in its flash; 9; 10. Tasks 12 and 13 can start now too, since `xcore/` is on `main`. Every welfare task goes to the PI as built before it goes to `main`.
- **The cameras are tentative:** a Basler pair (the PI, 2026-12-23). It replaces nothing for good yet: 12 February 2027 is the last date to order the Blackfly pair of 2026-12-19. No real camera has run.
- **The neighbors** (`docs/asks/`): wl-xcon agreed to all of its part 7 in writing on 2026-12-25 (4181c49). New from it: `without_eyes`, and `pulse_mark`, a mark for each eye in the live sample, agreed with every reader; wl-xcon can build against it. What we owe
  it is in Tasks 15 and 16. wl-sync, wl-xspectator and wl-xsavefile have not been sent their parts of that day; nor have wl-xsavefile's items 13 to 15 and wl-stack's.

## Version 2 of the files (2026-12-25): what is built next

**Designed, reviewed and planned; Tasks 1 and 2 are on `main`** (4e6dcef): `xgaze-copy` refuses a session of another version whole, before it writes or
removes anything, as the reader and `xgaze-retrack` do (XY-120), and whatever it cannot look at stops it too (pitfall P59): `docs/superpowers/specs/2026-12-23-files-v2-design.md`. wl-xsavefile agreed to sections 1 to 12 on
2026-12-23 and reviewed Part 2 on 2026-12-25; §26 lists what that changed. It holds every 4th image, small lossy copies made after the session, measurements first under
`DONE` and video later under `VIDEO_DONE`, 30 s held in memory, the pupil's outline, the setting `eye_video`, and the eye box's record of every pulse.
**The plan:** `docs/superpowers/plans/2026-12-25-files-v2.md`, changed after an independent review (the design's §27). **Tasks 9, 11 and 16c wait for nothing.** Task 2's tool, `tools/measure_after.py`, decides which PC is bought:
**it has not run on one yet**; its column with every 4th image packed is held against the 14 hours. Its one record (`docs/measurements/dev-mac-container/`) is a trial on 3 cores of a loaded laptop, where that column never came under 20 hours; quality 20 gave 15 to 18 kB an image and 28 about 1, so the 5 to 10 kB of the design lie between. SVT-AV1 4.3.0 keeps sizes and time stamps, and takes at most 240 images a second as the stated rate.
Task 16c decides how the 30 s are held. Comparing the two barcodes is put off (XY-151). Tasks 17 and 18 touch welfare item 1. wl-xsavefile agrees to all of it (2026-12-25). Full-quality sessions keep every 4th image: `original`, or a hold set in time.
No program clears the session's folder at the rig: a person does, by wl-xsavefile's list. Open: the shape of wl-xsavefile's removal record.
**Open elsewhere:** wl-xsavefile's own reader needs the PI's yes on how two eyes are lined up. No real session with the planned cameras before version 2.

## What is on `main`

- **Everything that needs no hardware**, by the plan of 2026-12-12 (Tasks 1 to 13): the live sample, simulated eyes, the finder and the judge (numpy and C++), `xgaze-track`, the files, the rig's time,
  the copy to the lab's storage, the joining, the console's commands, the restart (`xgaze-run`), reading again (`xgaze-retrack`), the comparison, the stage 0 gate (4 lines pass, 2 wait for PCs). Each has its contract in
  `docs/contracts/` and its numbers in `docs/measurements/`. All of it on simulated eyes.
- **Version 1 of the files is frozen** (2026-12-21) and keeps the name `xeyes`; version 2 is planned. No real session with the Basler pair is recorded before version 2.
- **The name is wl-xgaze** since 2026-12-23. `wl_xeyes` still imports, with a warning, until wl-xcon's tests have switched.
- **`xcore/`**, shared with wl-xspectator ([how](xcore.md)): a change to it is made and reviewed here. **`camera-way-in` is merged:** a back end from outside this repository is built in by name
  (`WL_CAMERA_BACKENDS`), tried with dummies only. No release may have one. Next for it: the first real back end (XY-002).
- **The finder's known holes**, all made-up hard cases: XY-111 to XY-119, XY-123 to XY-125, XY-131 to XY-134 (`docs/backlog.md`).
- **The console's eye pages are mock-ups**, `docs/mockups/`, made by `tools/make_mockups.py`. wl-xcon builds the real ones after the PI has judged them.

## How to work here

- **Clean room:** read `CLEANROOM.md` before any web search. Builders' limits differ: read the plan's Global Constraints. Whoever built Task 5 of the first plan has read wl-xcon's `eye.py` and changes nothing of its
  Tasks 2, 3 and 12.
- **pytest needs the C++ built first**, in `build/` or where `XGAZE_BUILD` says. **In a worktree, put it first on `PYTHONPATH`**: the venv's `wl_xgaze` is the main checkout's.
- **`cargo test --manifest-path firmware/Cargo.toml`** needs `rustup`'s `cargo` on the `PATH`. A push runs it, and the pytest tests marked `cargo`, only when it changed the firmware; the full check always does.
- **What a missing tool skips, a variable makes fail:** `WLXE_REQUIRE_TOOLS=1` (KiCad, ngspice, cargo; set it before a commit), `WLXE_REQUIRE_BROWSER=1` (the mock-ups), `WLXE_REQUIRE_XCON=1` (the sessions, which need a checkout
  of wl-xcon inside or beside this repository, or at `WLXE_XCON`).
- **`pytest -q` leaves out tests marked `long`**; the full check adds them (`-m "long or not long"`).
- **Tests that fail at times on a very busy machine and pass alone:** `test_every_command_has_a_golden_pair`, `test_the_room_on_the_drive_is_told`, `test_the_pictures_show_what_was_found` (all `test_control.py`; in the last the first
  picture came after a gap of 10 ms, and one value alone is not believed then), `AtOnePulse.two_threads_agree_on_every_pulse` and `Tracker.one_wrong_count_does_not_cost_the_other_eye_for_good` (XY-051).
- **Races:** `cmake -S . -B build-threads -G Ninja -DXGAZE_SANITIZE_THREADS=ON`, then `xgaze_tests`. Three timing tests fail there on a development Mac (XY-057); no race is reported.
- **By hand:** `python tools/try_session.py --xcon PATH` plays 20 trials. `build/xgaze-track --left sim:L --right sim:R --settings FILE --to HOST:PORT` runs the program alone (`include/xgaze/setup.hpp`).
- **GitHub's runner** has a stock kernel's UDP buffer and a synchronized clock (pitfalls P53, P54); its `test` job takes about 15 minutes. Every new module in `wl_xgaze/` gets a line in `tools/mutation_gate.py`.

## Open with the PI

1. **Welfare, as built, before any animal:** item 2, the lamp (`lamp.hpp`, `lamp.cpp`, its use in `src/control.cpp`, the warning's dead band in `src/lamp_dim.hpp`, and what a restart asks of the lamp); item 4,
   the motors (`motors.hpp`, `motors.cpp`); item 1, the pause and the restart (`xcore/include/xcore/restarter.hpp`, `src/xgaze_run.cpp`, `docs/contracts/faults.md`), wl-xcon's half with it, and XY-076 beside it. One
   part was approved on 2026-12-16 for its merge only: a session open but not recorded since a restart holds the lamp, the speed and the slides. Item 3, the blink wait, is approved as built on our side (2026-12-23); wl-xcon's half still goes to the PI.
2. **Where the camera and the lamp stand:** by a ray trace (`docs/measurements/simulation/2026-12-12-lamp-reach.md`) P1 is safe over about 76% of the screen, not 83%, and with a small pupil P4 over 44% of the gaze within
   10°, not 87%. Camera and lamp side by side, both 25° below, gave 89% and 90% in a scratch run.
3. **Which lab PCs** the 8-hour writing test (XY-028) and the two-PC delay test (XY-023) may use, and when.
4. **Where full video lives** on the lab's storage (`docs/asks/wl-xpreproc.md`). It holds up the first real session and nothing before.
6. **The mock-ups of the console's eye pages:** a yes, or changes.
7. **How strict four points of the comparison are**, before any result is seen (`docs/contracts/comparing.md`): a usable sample of OpenIris's; "no more noise" as at most 1.00 times to two decimals; the 1 arcmin at each dot after a
   difference in scale is removed; and "inside a blink" as the pupil's middle covered.
