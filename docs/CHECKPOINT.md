# CHECKPOINT — wl-xgaze

Rewritten in place at the end of every session; what moved is in `git log`.

## The name (2026-12-24, branch `rename-xgaze`)

**wl-xeyes is wl-xgaze** (the PI, 2026-12-23): the package `wl_xgaze`, the C++ (`include/xgaze/`, `xgaze::`, `XGAZE_*`), the programs `xgaze-track`,
`-run`, `-copy`, `-find`, `-retrack` and `-measure`, and `XGAZE_BUILD`. `wl_xeyes` still imports, with a warning, until wl-xcon's tests have switched.
**What is stored or sent stays `xeyes` in version 1 of the files**: the folder, the formats `xeyes-…`, `system: xeyes`, the program's name in the JSON
(`wl-xeyes`), the words the recorder writes. It becomes `xgaze` with version 2 (branch `files-v2`). `docs/contracts/xeyes-files.md` is frozen with version 1,
so it still names the programs and modules by their old names. The dated design, plan, studies and measurements stay as written.

## Version 2 of the files (2026-12-25, branch `files-v2`)

**Designed, reviewed and planned; Tasks 1 and 2 are built** (branch `files-v2-first`): `xgaze-copy` refuses a session of another version whole, before it writes or
removes anything, as the reader and `xgaze-retrack` do (XY-120), and whatever it cannot look at stops it too (pitfall P59): `docs/superpowers/specs/2026-12-23-files-v2-design.md`. wl-xsavefile agreed to sections 1 to 12 on
2026-12-23 and reviewed Part 2 on 2026-12-25; §26 lists what that changed. It holds every 4th image, small lossy copies made after the session, measurements first under
`DONE` and video later under `VIDEO_DONE`, 30 s held in memory, the pupil's outline, the setting `eye_video`, and the eye box's record of every pulse.
**The plan:** `docs/superpowers/plans/2026-12-25-files-v2.md`, changed after an independent review (the design's §27). **Tasks 9, 11 and 16c wait for nothing.** Task 2's tool, `tools/measure_after.py`, decides which PC is bought:
**it has not run on one yet**; its column with every 4th image packed is held against the 14 hours. Its one record (`docs/measurements/dev-mac-container/`) is a trial on 3 cores of a loaded laptop, where that column never came under 20 hours; quality 20 gave 15 to 18 kB an image and 28 about 1, so the 5 to 10 kB of the design lie between. SVT-AV1 4.3.0 keeps sizes and time stamps, and takes at most 240 images a second as the stated rate.
Task 16c decides how the 30 s are held. Comparing the two barcodes is put off (XY-151). Tasks 17 and 18 touch welfare item 1. wl-xsavefile agrees to all of it (2026-12-25). Full-quality sessions keep every 4th image: `original`, or a hold set in time.
No program clears the session's folder at the rig: a person does, by wl-xsavefile's list. Open: the shape of wl-xsavefile's removal record.
**Open elsewhere:** wl-xsavefile's own reader needs the PI's yes on how two eyes are lined up. No real session with the planned cameras before version 2.

## Images that came incomplete (2026-12-24, branch `broken-images`)

**A camera back end can say that an image came incomplete, and that its camera gives no time** (XY-095; `Broken`, `kCameraTimeUnknown` and
`knows_time` in `xcore/include/xcore/camera.hpp`). Nothing is found on such an image, its pulse is a row without that eye's image, and it is counted
apart (`images_incomplete`). `Next` has a fifth answer: visit it with `Answers`. Simulated cameras break images when asked (`Faults::broken_every`);
no real back end does yet (XY-002). The files cannot tell it from a lost image before version 2 (XY-138). Merged 2026-12-24.
**Next for the cameras:** the way in for back ends from outside this repository, below.

## The way in for cameras from elsewhere (2026-12-24, branch `camera-way-in`, cut from `xcore-1`, not merged)

**A camera back end that lives outside this repository can be built in by name** (`WL_CAMERA_BACKENDS`, `xcore/include/xcore/backends.hpp`; how, and what is
promised: `docs/xcore.md`), and `xgaze-track --left NAME:SERIAL` takes its camera. None is built in by default; a name that is not there refuses to start.
**Only a `CameraError` leaves a back end**, whatever it throws, so the other eye goes on after a restart; each one's commit is found at every build. Tried with
dummies only (`tests/backends/`, `tests/test_backends.py`; the tests that build it are `long`). **No release may have one:** `xcore/cmake/no_back_ends.cmake` checks.
**Next:** the first real back end, outside this repository.

## The shared layer (2026-12-24, branch `xcore-1`)

**What wl-xspectator needs too is in `xcore/`**, a CMake project and a namespace of its own: cameras, clocks, the drive's room, the restarter, the console's
link (`docs/xcore.md`). Moved, not changed, in dc8ec4c: `tools/xcore_moved.py` shows it; changed since where the way in needed it. The old paths lead there. A change to it is made and reviewed here.
The PI, 2026-12-24: "Merge now", before XY-076, which stays open with welfare item 1's review.

## Where the build is (2026-12-23)

**What needs no hardware is built and merged into `main`** (176af7c, 2026-12-16), by the plan
`docs/superpowers/plans/2026-12-12-wl-xeyes-no-hardware.md`: Tasks 1 to 13, with 12a, 12b and 12c, the whole-build review's fixes, and the
Linux build (g++ on Ubuntu 24.04; GitHub's `test` job runs there). **The camera is chosen (2026-12-19), nothing is ordered, nothing has been measured.**
The merge carries the PI's approval of one welfare change only (below, Open 5); every welfare item still goes to the PI as built before any animal.

**The behavioral comparison's first five fixes are built** (2026-12-23, branch `comparison-fixes`): a hot pixel is no P4 (XY-090), the pupil is looked
for where it last was first (XY-091), a camera that missed its first triggers is said to be apart (XY-092), a sharp full P1 is fitted as a square
(XY-037, still open for the sharpest), and fine under a resting lid (XY-020). Their numbers: `docs/measurements/simulation/2026-12-21-comparison-fixes.md`.

**So are its eight weaknesses, A1 to A8** (2026-12-23, the same branch and record; simulated eyes only). In the finder and the judge: P1 and P4 as streaks when the
eye turns during the exposure; a P1 that fills no pixel; two spots that could each be P1: no signal while P4 does not tell them apart; a P4 of two peaks refused
(`p4_longest_mm`, a new limit); no P4 on a lid (XY-110); the first value after a gap waits for the next to agree, so
images that keep coming 10 ms or more apart give no signal (the PI, 2026-12-24). On the console, in words only
(`src/watch.hpp`): P1 dim, two spots alike, or a P1 refused as too dim, the image getting softer, the eye moved in the image. The joining reference takes the pupil's size out of
coarse, once wl-xcon tells it (XY-118). What they left: XY-111 to XY-119. **Streaks, two spots and P4's stretch are
`Found` fields that no file holds**: version 1 is frozen.

**Two independent reviews found wrong samples called good, and those of the branch's own making are fixed, but for XY-131 and XY-132** (2026-12-23, the same branch and record). The guess between two spots is gone, by the PI's
choice, "give no signal": only P4, or P1's place in the image just before if it was believed, says which is P1. A streak needs a P1 that moved; a dim spot must be about as bright as
P1 was; a patch of full pixels that is no one spot counts as a spot, and there is no P1 if it is chosen. In simulation, 0 of 144,000 images of eyes that look about beside a second spot are good and wrong.
**Made-up hard cases still are:** where P1 is hidden, dim, at a lid or run together with a long tear, any other full spot is taken for it (XY-123, older than the branch), and a dim glint near a dim P1 that is hidden (XY-132). Left too: XY-124 (now said on the console), XY-125, XY-131, XY-133, and XY-134: many glints on a wet lid end the signal.

- **Task 1 is built: the live sample's format.** What goes to wl-xcon is fixed byte by byte:
  `docs/contracts/live-sample.md`, packed and unpacked in C++ (`include/xgaze/live.hpp`) and Python
  (`wl_xgaze/live.py`), with golden files both read (`tests/golden/live-v1/`).
- **Task 2 is built: simulated eyes with known truth.** `wl_xgaze/simeyes.py` draws pictures,
  `simmotion.py` moves the eye, `cameras.py` reads `cameras/example.toml`, `reach.py` works out how far one
  lamp reaches.
- **Task 3 is built: the finder, and good or not good**, twice: in numpy (`wl_xgaze/finder.py`, `validity.py`), slow and
  the judge, and in C++ (`include/xgaze/finder.hpp`, `validity.hpp`), which runs. **A fix in one is made in the other.**
  `xgaze-find` runs the C++ on a file of pictures; `fitbound.py` is the best any fit can do. Nothing runs it on a camera
  yet. Every setting was set on simulated eyes and is re-set on the bench (XY-008). Its time on a development machine:
  `docs/measurements/dev-mac/`.
- **Task 4 is built: the cameras.** One interface, `xcore/include/xcore/camera.hpp`, with three back ends that need
  no hardware: simulated with faults on request, played from a file, and pushed image by image through a
  socket. `docs/contracts/raw-video.md` is the record they share, read and written in Python by
  `wl_xgaze/rawvideo.py`. A camera's numbers come from its toml file, and none has a default.
- **Task 5 is built: the program, `xgaze-track`.** Pictures from two cameras in, one sample a pulse out
  (`include/xgaze/track.hpp`: five threads; `pair.hpp`, `send.hpp`, `setup.hpp`). wl-xcon's simulated session has run
  through it: its simulated animal's gaze is drawn as pictures, found, sent, and read by wl-xcon through a bridge
  (`wl_xgaze/xconsim.py`, `bridge.py`, test tools both), with the outcomes wl-xcon's own simulation gives.
- **Task 6 is built: the files a session leaves.** `docs/contracts/xeyes-files.md`, written by `include/xgaze/record.hpp` on
  threads of its own and read by `wl_xgaze/files.py`, whose `check()` names what is missing, cut or damaged. Two places: the
  session's `xeyes/` folder, and a storage root for video and patches that a person must name. Golden sessions at 1000/s and
  500/s, and one killed and started again: `tests/golden/files-v1/`. **Each recording has a folder of its own**, `xeyes/1/`, `xeyes/2/`, always. **The format is version 1, frozen on 2026-12-21** (XY-087): a change to its bytes is
  version 2. No real session may name `xeyes` in a DONE until wl-xsavefile's reader (its branch `feat/xeyes-reader`) is merged. (`DONE` is now wl-xsavefile's DoneMarker: Task 12c.)
- **Task 7 is built: the rig's time on every sample, and its error.** `xcore/include/xcore/clock.hpp`; the rules, and when a time is a
  promise, are `docs/contracts/time-messages.md`. `xgaze-track --time HOST:PORT` asks the rig; `python -m wl_xgaze.timepeer` stands in for it. Two
  things must be there before a sample says "trusted": the rig's answers, and the camera's `image_delay_ms` in its file, which only
  a bench can give (XY-024). Tried on simulated clocks. The three cable tools have run on loopback only; how to run them
  between two PCs is in `docs/measurements/README.md` (XY-023).
  The files hold each sample's times as they were sent, this PC's own beside them, and every exchange of times with the rig.
- **Task 8 is built: the drives.** `xgaze-copy --from FOLDER --to FOLDER` takes a recording's video and patches, or a session's numbered recordings, to the lab's
  storage: packed without loss (`src/packed.hpp`, `wl_xgaze/packed.py`), read back from there, compared with the sum taken while recording, and only
  then removed here. **The lab's storage needs its mark first, once: `xgaze-copy --mark FOLDER`, while it is mounted.** The order of the steps is the head of
  `src/copy.cpp`; `tests/test_copy.py` kills it, damages the copy, swaps the storage and begins a session at every one of them. The recorder says how many hours fit and keeps less as the drive
  fills (`xcore/include/xcore/space.hpp`). Written at full rate for a minute on a development machine only; the 8 hours wait for a PC (XY-028).
  The console sees it all in `state`: the hours left, what was given up and why, and how many files wait to be copied; `check` says before a start
  whether the planned hours fit. `src/storage_watch.hpp` looks at the drive on a thread of its own, so one that stands still keeps no answer.
- **Task 9 is built: how fine and coarse gaze join, and the fast saccade rule**, for wl-xcon to build.
  `docs/contracts/joining.md`, the reference `wl_xgaze/join.py`, golden traces in `tests/golden/join-v1/`, and what
  simulated gaze gave in `docs/measurements/simulation/2026-12-12-joining.md`. On simulated eyes only. Its 50 ms wait
  before scoring is welfare item 3: wl-xcon builds it, and the PI reviews it before any animal.
- **Task 10 is built: the console's side.** `xgaze-track --control HOST:PORT` answers commands (`docs/contracts/control.md`, golden pairs in
  `tests/golden/control-v1/`) and sends small pictures. Settings change between trials only, at one pulse for both eyes. `suggest` gives
  better settings with their reasons, and a person accepts them. **Two small welfare files, not yet reviewed:** the lamp's levels
  (`include/xgaze/lamp.hpp`, `src/lamp.cpp`: 88 W/m² is the highest there is; no real lamp is driven) and the motors' confirmation
  (`motors.hpp`, `motors.cpp`: no motors yet). The build now fetches ZeroMQ, a shared library of its own.
- **Task 11 is built: what happens when something fails.** `xgaze-run [options] -- WHAT XGAZE-TRACK TAKES` starts the tracker, watches its samples, and starts it
  again when it stopped or stands still: 3 times in 10 minutes, then it stays down until a person says `restart`. The next tracker has the settings, the session (in
  the next numbered recording) and the lamp's level that the one before had, or 0 if that is not known. `docs/contracts/faults.md` has every fault, what is sent
  meanwhile and what is true after; `tests/test_faults.py` makes each happen to the running programs. The rules are `xcore/include/xcore/restarter.hpp`, tried on a
  stepped clock; what outlives a tracker is `src/kept.hpp`. **Welfare item 1, not yet reviewed: the PI reviews this and wl-xcon's pause, as built, before any animal.**
  No camera has been unplugged: all of it is on simulated ones.
- **Task 12 is built: reading a recording again, and the report against OpenIris.** `xgaze-retrack SESSION STORAGE [--settings FILE]` takes one recording's two
  numbered folders and writes `improved/<n>/` beside the video: from the video where there is one, from the kept pixels elsewhere, and each row says which
  (`docs/contracts/improved.md`, read by `wl_xgaze/improved.py`). Nothing recorded is touched. `python -m wl_xgaze.compare` is the design's §8: four tests, each pass, fail
  or not enough, as a page and as JSON. What each does, what the two labelers do and what OpenIris's operator hands over: `docs/contracts/comparing.md`. **It has seen
  simulated pairs only**, and nobody can label yet (XY-033). Whoever works on it keeps the strictest clean-room limits: they judge the two programs.
- **Task 12a is built: what only a running session can write down**, before version 1 (the completeness review of 2026-12-13; the PI: every
  lost-forever gap goes in). `live.json` now says what each camera said of itself (`camera_read`), the program's commit, build and libraries, each eye's
  optics and the lamp as the settings' file states them, the **`optical_setup` id** (also in every live sample, at byte 36), which eyes see the screen
  (`viewing`), and the eye box; a row is 440 bytes, with the eye box's pulse and how far apart the two exposures began; `lab_error_ns` is filled; the
  events add temperatures, the eye box's counts, slides moved and `session_over` (`close` with `over`). All of it is the simulation's or nothing until
  real hardware is there: `include/xgaze/hardware.hpp`, `eye_box.hpp`. The goldens were made again, and their middles, 0.475 ms after their arrivals
  before (pitfall P46), are right. The words that meant two things are settled in `xeyes-files.md`. What it left: XY-039 to XY-051.
- **Task 12b is built: deeper pixels, condensed video's own images, and `DONE`** (the PI's decisions of 2026-12-13). **Raw video is version 2**
  (`raw-video.md`): 72 bytes of header with each image's `bits`, `pixel_format` (mono8, 10 and 12 bits packed, 16) and the camera's lines, trigger
  count and gain, not known until a real back end fills them (XY-002); version 1 still reads. Each camera chooses its depth (`pixel_format` in its
  toml, 8 if left out); the finder sees the top 8 bits, `patches.bin` keeps all of them as `u16`. **Condensed keeps one image each 100 ms** in
  `left-every-*` files and **2 s of each minute of the lab's clock** (`audit` lines), whatever the eye does, for both eyes; three settings.
  **`xgaze-copy --session <session>/xeyes` writes `DONE`** once `session_over` is there and every recording is whole on the lab's storage, with
  BLAKE3 sums (the reference C code, CC0; `wl_xgaze/blake3.py` checks them in Python), once and never again. Goldens made again, and a new one,
  `tests/golden/deeper-v1/`: 10 bits, condensed, copied, with its `DONE`. Told to wl-xsavefile in its asks, items 8 to 12. What it left: XY-052 to XY-058.
- **Task 12c is built: `DONE` in wl-xsavefile's shape, and the PI's video rule.** wl-xsavefile answered A13 (XY-056 closed): the folder and `DONE` travel,
  and `DONE` is its DoneMarker v1 (YAML: `schema_version`, `system`, `transfer_finished_at`, `files` of `{path, bytes, blake3}` for every file of
  `xeyes/` but itself). The record 12b put in `DONE` is `recordings.json`, written first and listed in `DONE`; `files.check_done` checks both, failing
  a listed file that is gone and a file `DONE` does not list. **Real sessions record condensed video; full is for short bursts in testing and development,
  chosen on the console (PI, 2026-12-13):** `open` without `video` and `xgaze-track` without `--video` are condensed now, and the design's storage numbers for
  full video are for bursts only (the drives are 4 TB per eye).
- **Task 13 is built: the stage 0 gate**, `tools/stage0.py`, whose record is `docs/measurements/simulation/2026-12-13-stage-0.md`:
  **4 lines pass and 2 wait.** Line 1, a whole session through images (20 trials at 500 and at 1000 a second), ran against an export of
  wl-xcon `main` at 293a66e1; lines 2, 3 and 5 pass; lines 4 (8 hours on a lab Linux PC) and 6 (two PCs joined by a cable) wait for the PCs
  the PI chooses. The script now records which wl-xcon line 1 ran against (`--xcon-commit` for an export).
- **The whole-build review's fixes** (2026-12-13): sample times never repeat when arrivals give way to exposure
  middles (pitfall P49); wl-xcon's `close` with `over` is never lost, written as `session_over.json` beside the recordings when no recording
  can take it (no tracker running, or the session not recorded again after a restart); the lamp, the speed and the slides wait for a session
  that is open but not recorded since a restart (**welfare items 2 and 4, stricter only; the PI's review of them is still to come**); the
  drive is judged by condensed video before a session; `DONE` never lists a copy's unfinished file. What they left: XY-061 to XY-063.
- **XY-087, version 1 of the files (2026-12-21, branch `xy087-v1`)**, with wl-xsavefile's question (b) answered case by case in its asks.
  On the PI's rulings that day: **each image's `pulse` is its trigger, placed by the steps of its camera's own clock** (`src/trigger_match.hpp`,
  in `Tracker::Path::receive`), so a trigger one camera missed is a row with `came` 0 in that eye and the eyes stay aligned; where the clock
  cannot say, the back end's count is taken and `trigger_unsure` says so, one line for a run of such images; where `CameraClock` drops what it knew, `camera_clock_set` says why.
  A clock set forward is caught by how soon the camera's images come after their exposures, with nothing measured (`camera_clock_set`), and
  each `why` of both events is a closed list in the contract. The review's fixes (1 critical, 3 important, 9 minor) the re-review's (1 important,
  2 minor: after a long pause both eyes are placed by this PC's arrivals, which they share) and the second re-review's (an eye whose image
  at a pause came late; what still splits the eyes is said, and the contract gives the reader a check) are the three commits before the
  bump, each test seen to fail with its fix broken by hand. New goldens for wl-xsavefile's reader: `files-v1/pieces`, `absent`, `missed` (`docs/asks/wl-xpreproc.md`, "Version 1, frozen"). A pushed or
  drawn camera in a test must now expose on its trigger period (pitfall P58; `tests/test_timepeer.py`'s cameras run at 200/s for it).
- **The console's eye pages are mock-ups**, `docs/mockups/` (open `always.html`): simulated eyes, really drawn and found, and made-up
  counts. Made by `tools/make_mockups.py`. wl-xcon builds the real ones after the PI has judged these (`docs/asks/wl-xcon.md`, part 4).
- **The design:** `docs/superpowers/specs/2026-12-12-wl-xeyes-design.md`. The PI's decisions:
  `docs/decisions.md`. The four studies behind it: `docs/research/`.
- **The clean room:** `CLEANROOM.md`. Read it before any web search.
- **pytest needs the C++ built first**, in `build/` or where `XGAZE_BUILD` says: it runs C++'s reading of
  each message and each video beside Python's (`xgaze_live_echo`, `xgaze_raw_echo`), and the finder's tests
  run `xgaze-find`, the sessions run `xgaze-track`, and the files' tests that and `xgaze_record_tool`.
- **The sessions also need a checkout of wl-xcon**, inside or beside this repository or where `WLXE_XCON` points; without one
  they are skipped, and with `WLXE_REQUIRE_XCON=1` (CI) that fails. It is read, never changed.
- **To play a session by hand:** `python tools/try_session.py --xcon PATH`, 20 trials. To run the
  program alone on two videos: `build/xgaze-track --left file:L --right file:R --settings FILE --to HOST:PORT`, or
  `sim:` to go round and round, and `--record DIR/xeyes --storage NAME=ROOT --under PATH` to keep it; a settings file needs one line, `camera = "PATH"` (`include/xgaze/setup.hpp`).
- **Races:** `cmake -S . -B build-threads -G Ninja -DXGAZE_SANITIZE_THREADS=ON`, then `xgaze_tests`. The full check does it. On a development
  Mac three timing tests fail there every time, before Task 12b as after, and pass in the plain build (XY-057); no race is reported.
- **`pytest -q` leaves out tests marked `long`**: the finder's and the joining's whole statistical runs. The full
  check adds them: `pytest -q -m "long or not long"`. Three tests fail at times on a very busy machine and pass alone:
  `test_every_command_has_a_golden_pair`, `test_the_room_on_the_drive_is_told` (both `test_control.py`) and `AtOnePulse.two_threads_agree_on_every_pulse`;
  and `Tracker.one_wrong_count_does_not_cost_the_other_eye_for_good` in the full ctest beside another build (XY-051).
- **In a worktree, put it first on `PYTHONPATH`**: the venv's `wl_xgaze` is the main checkout's, and the tools that tests run in a process of their
  own would import that one.
- **The mock-ups' test opens them in a browser**: `python -m playwright install chromium`, or an installed Chrome; without one it is skipped, and with
  `WLXE_REQUIRE_BROWSER=1` (CI) that fails.
- **What we ask of the neighbors, and what they answered:** `docs/asks/`. wl-sync and wl-xsavefile have answered. **wl-xsavefile was told on
  2026-12-13** what was added before version 1 (its file's items 8 to 12); the parts marked "not yet sent" there, among them items 13 to 15 of
  the whole-build review (`session_over.json`, no unfinished file in `DONE`, `packed.version`), are still to go. wl-xcon's six parts and
  wl-stack's have not been sent yet.

## What is next

1. **Merge `xy087-v1`**, on the coordinator's word, after its review: the file format's version 1, frozen. wl-xsavefile's reader
   (`feat/xeyes-reader`) merges only after it, against the goldens its asks name. Its two loose ends are XY-088 (goldens not the same
   bytes each run) and XY-089 (`CLEANROOM.md`, for a person cleared to open it).
2. **XY-076, the split wait**, with welfare item 1's review (`docs/contracts/faults.md`).
3. Then the backlog's lines that wait on nothing.

GitHub's runner differs from the Docker job in two ways that broke tests: its UDP buffer is a stock kernel's 208 KiB and its clock is
synchronized (pitfalls P53, P54). The `test` job takes about 15 minutes there; its limit is 25.

The builders' clean-room limits differ: read the plan's Global Constraints first. Whoever built Task 5 has read wl-xcon's `eye.py` and changes
nothing of Tasks 2, 3 and 12.

Every new module in `wl_xgaze/` gets a line in `tools/mutation_gate.py` (`RETURNS`), or the full check fails.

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
5. **The lamp's and the motors' code** (welfare items 2 and 4) needs the PI's review before a real lamp or motor is connected. Since 2026-12-16 it
   includes the lamp warning's dead band (XY-072, branch `xy072-lamp-band`, `src/lamp_dim.hpp` and its use in `src/control.cpp`). **Approved
   2026-12-16, for the merge only:** the hold below (a session open but not recorded since a restart holds the lamp, the speed and the slides);
   the review of the items as built is still to come. New in it since Task 11: after a
   restart the program itself asks the lamp for the level a person had set, or for 0; and since the whole-build review, a session open but not
   recorded since a restart holds the lamp's level, the speed and the slides as a recorded one does (`src/control.cpp`; `lamp.cpp` and `motors.cpp` unchanged).
6. **Welfare item 1, the pause and the restart**: the PI reviews both halves, as built, before any animal. Ours is built (`xcore/include/xcore/restarter.hpp`, `xcore/src/restarter.cpp`, `src/xgaze_run.cpp`,
   `docs/contracts/faults.md`); wl-xcon's is asked for (`docs/asks/wl-xcon.md`, part 5), with one question in it: does a session that has waited for long end by itself?
7. **How strict four points of the comparison are**, before any result is seen (`docs/contracts/comparing.md`): what counts as a usable sample of OpenIris's;
   "no more noise" read as at most 1.00 times to two decimals; the 1 arcmin at each dot taken after a difference in scale is removed; and "inside a blink"
   read as the pupil's middle covered.
8. **Welfare item 3, the blink wait**: a lid at rest over part of the pupil no longer ends the fine signal while P1 and P4 are clearly seen (his
   ruling of 2026-12-21; XY-020; `src/validity.cpp`, `wl_xgaze/validity.py`). **Reviewed and approved as built, 2026-12-23** (`docs/decisions.md`).
   **With it, and approved the same day, the weaknesses' fixes that change when a sample is good**: A1, A2, A3, A7, A8 and XY-110; and A2 for item 2, since the lamp's warning now also sees a
   dim P1.
9. One date from the design: **12 February 2027** to order the Blackfly pair, chosen on 2026-12-19 (design §3.1). The purchase is the PI's.
