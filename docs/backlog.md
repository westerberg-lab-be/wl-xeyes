# Backlog

Every open idea and to-do for wl-xeyes, one line each. It holds only what is open: git history is the record of what closed. **The reasoning stays where it arose** (the design, a plan, a review) and is linked, never restated here.

**Rules.**
1. **An item goes in at the moment it is deferred**, by whoever defers it.
2. **When a plan finishes, its ledger's open deferred findings move here** before the ledger is deleted.
3. **Closing an item removes its line**, in the commit that does the work, whose message names the ID ("closes XY-007"). IDs are never reused.
4. **Not for decisions.** A question that is the PI's to decide is asked when it arises (CLAUDE.md, "Ask, do not file"), never queued here. A date or a purchase is the PI's too.
5. **Session start reads it**, after `docs/CHECKPOINT.md`, which points here.

**Adding one.** Take the next free ID below and raise it by one in the same commit. Write one line in the section of its kind:
`- **XY-NNN** <title, one sentence> — <date it arose, YYYY-MM-DD>, <link to where> — waits on: <what must happen first, or nothing>`
No ` — ` inside a field. Link a section, not a file, where one exists. `tests/test_backlog.py` enforces the shape.

**Next free ID: XY-068.**

## Brainstorms queued for the PI
- **XY-036** Decide how the fine signal is used in a saccade and the 50 to 65 ms after it, when the lens swings and P4 and the pupil lag and overshoot while P1 stays calm (Tabernero and Artal 2014, doi 10.1371/journal.pone.0095764; Nyström et al. 2025, doi 10.3758/s13428-025-02862-5). — 2026-12-13, [design §4.5](superpowers/specs/2026-12-12-wl-xeyes-design.md#45-coarse-signal-saccades-settings) — waits on: the PI

## Features not yet planned

- **XY-001** Write the setup recipe for the tracker PC, with real-time priority, reserved cores and lab time. — 2026-12-12, [design §3.5](superpowers/specs/2026-12-12-wl-xeyes-design.md#35-computer-network-model-eye) — waits on: the PC
- **XY-032** Have the tracker PC start `xeyes-run` with the system, and start it again should it end. — 2026-12-13, [the faults](contracts/faults.md#the-settings-of-xeyes-run) — waits on: the PC
- **XY-002** Build the first camera back end, Aravis, as an optional part, which fills each image's input lines, trigger count and gain as applied into its header (raw video version 2) and checks GenICam's packed layouts against ours. — 2026-12-12, [design §4.1](superpowers/specs/2026-12-12-wl-xeyes-design.md#41-pieces) — waits on: one bench camera, and the PI's yes to the library's license
- **XY-003** Write the eye box's firmware and board, with its levels last, to what wl-sync needs of it. — 2026-12-12, [what wl-sync agreed](asks/wl-sync.md) — waits on: the camera
- **XY-004** Drive the slides, with power cut while recording and a person's confirmation before a move. — 2026-12-12, [design §3.4](superpowers/specs/2026-12-12-wl-xeyes-design.md#34-motors-and-mounts) — waits on: one slide, and the PI's welfare review before any animal
- **XY-005** Measure torsion from the iris, into the sample's empty field. — 2026-12-12, [design §4.3](superpowers/specs/2026-12-12-wl-xeyes-design.md#43-the-finder) — waits on: the first working version
- **XY-006** Send the voltage copy through the ACCES box. — 2026-12-12, [design §5](superpowers/specs/2026-12-12-wl-xeyes-design.md#5-interfaces) — waits on: the tracker passing
- **XY-007** Add a second lamp above the screen, 20-30 degrees to one side. — 2026-12-12, [design §3.7](superpowers/specs/2026-12-12-wl-xeyes-design.md#37-later-a-second-lamp-above-the-screen) — waits on: one lamp working on an animal
- **XY-017** Trace the lamp's reach through a macaque's own four-surface eye, Lapuerta and Schein 1995. — 2026-12-12, [the record](measurements/simulation/2026-12-12-lamp-reach.md#how-much-that-hangs-on-the-cornea) — waits on: the paper's full text, which could not be read here
- **XY-033** Make a page on which a person labels a stretch of eye video, open, moving, closed or unclear, without seeing what any program made of it, and that picks the stretches by the clock. — 2026-12-12, [what the labelers are given](contracts/comparing.md#what-the-two-people-who-label-are-given-and-hand-back) — waits on: nothing, and wanted before the first comparison
- **XY-034** Let `xeyes-copy` take a re-read made on the recording PC along to the lab's storage; today it stays where it was made, and the copier says so. — 2026-12-12, [the re-read's contract](contracts/improved.md#where-it-lies-and-what-is-a-result) — waits on: nothing
- **XY-039** Keep the runner-up P1 in each row, its place, height and width, and how many candidates there were, so a believed glint can be found afterward (review G11, 32 B a row). — 2026-12-13, [the files](contracts/xeyes-files.md#what-livejson-says-of-the-program-and-the-rig) — waits on: nothing; a format change, before version 1 if wanted
- **XY-040** Cut a P4 patch where the per-animal model expected P4 and none was found, with a flag, so a better finder can look there (review G12). — 2026-12-13, [improved.md, mark 8](contracts/improved.md) — waits on: somebody at work on the patches
- **XY-041** Measure each lid's crossing in image pixels at the last known pupil column whatever the pupil does, so blinks keep their lids (review G13, 16 B a row). — 2026-12-13, [the files](contracts/xeyes-files.md#what-livejson-says-of-the-program-and-the-rig) — waits on: somebody at work on the finder
- **XY-042** Write `check` and `suggestion` lines, with their numbers and `who`, into the events, so the daily check has a history to compare against (review G14). — 2026-12-13, [control.md](contracts/control.md) — waits on: the daily check's history being built
- **XY-044** Give each mark its reason as bits in the eye's last reserved byte: too dim, too wide, misfit, near the pupil's edge, near P1 (review G16). — 2026-12-13, [the files](contracts/xeyes-files.md#what-livejson-says-of-the-program-and-the-rig) — waits on: XY-021's tuning, which wants them
- **XY-045** Sum `live.bin` and each video file by blocks, so damage in a killed recording, which has no sums, is found where it is (review M2). — 2026-12-13, [how it ends](contracts/xeyes-files.md#how-it-ends-and-how-it-may-not) — waits on: nothing; a format change, before version 1 if wanted
- **XY-046** Read the lamp driver's current back and write it beside `lamp_level` (review M5). — 2026-12-13, [lamp_level](contracts/xeyes-files.md#eventsjsonl-and-settingsjsonl) — waits on: a lamp driver that can say it (XY-009)
- **XY-047** Write the voltage copy's scaling and delay into `live.json` (review M7). — 2026-12-13, [the files](contracts/xeyes-files.md#what-livejson-says-of-the-program-and-the-rig) — waits on: the voltage copy (XY-006)
- **XY-048** Write the pupil ellipse's misfit beside `found_rays` (review M8, 4 B an eye). — 2026-12-13, [the rows](contracts/xeyes-files.md#livebin-440-bytes-a-row) — waits on: nothing; a format change, before version 1 if wanted
- **XY-050** Count a camera's frame number on across its wrap in the back end, 16 or 32 bits on some cameras, into the files' u64 `frame` (review M6). — 2026-12-13, [words that sound alike](contracts/xeyes-files.md#words-that-sound-alike) — waits on: the first real camera back end (XY-002)
- **XY-052** Measure condensed video's every-100-ms images again in `xeyes-again`, which reads the numbered video files only and passes over `left-every-*`. — 2026-12-13, [video/](contracts/xeyes-files.md#video) — waits on: nothing
- **XY-053** Let the finder use the bits of a deeper camera beyond its top 8, which are all it sees today; the patches and the video keep them. — 2026-12-13, [patches.bin](contracts/xeyes-files.md#patchesbin-2344-or-4648-bytes-a-record) — waits on: a camera of more than 8 bits on the bench
- **XY-037** Locate a saturated P1 without the error a round-spot fit makes on a square lamp image about 2 pixels wide, 0.1 to 1.1 arcmin by where it falls in a pixel in simulation; a round soft lamp spot or a finer pixel also cures it. — 2026-12-13, [design §3.2](superpowers/specs/2026-12-12-wl-xeyes-design.md#32-the-lamp) — waits on: a clean-room builder

## Deferred defects

- **XY-049** Use the measured µm per pixel (`optics.um_per_px`) for every mm the tracker gives, or say why not: today it is recorded and the camera file's nominal scale is used. — 2026-12-13, [the files](contracts/xeyes-files.md#what-livejson-says-of-the-program-and-the-rig) — waits on: a measured scale on the rig
- **XY-051** `Tracker.one_wrong_count_does_not_cost_the_other_eye_for_good` fails under load, its 100th message not in 10 s: 2 of 5 full ctest runs on `build-1` while another build ran. — 2026-12-13, [the test](../tests/cpp/track_test.cpp) — waits on: nothing
- **XY-057** Under the thread sanitizer on a development Mac `ChangingFast.no_sample_is_measured_with_one_and_says_the_other` (125 samples seen, not over 200) and both `Preview/PicturesStandStill.pictures_never_slow_the_path` (the tracker not done in time) fail every run, alone too, at `b1717d5` as after Task 12b; the plain build passes them. — 2026-12-13, [the preview test](../tests/cpp/preview_test.cpp) — waits on: nothing
- **XY-060** `Sessions.each_has_the_drives_locks_its_steps_and_its_events_to_itself` failed once in a full `ctest -j 8` while the machine was loaded (load average about 26), then passed in 2 more full runs and 30 alone. — 2026-12-13, [the test](../tests/cpp/sessions_test.cpp) — waits on: nothing
- **XY-063** Let a person say again that a session is over when its recorder had no room for the word and the session's folder refused `session_over.json` as well: the close is refused and says so, but the session is closed by then, so it gets no DONE until somebody writes the file by hand. — 2026-12-13, [close and over](contracts/control.md#sessions-open-close-video) — waits on: nothing
- **XY-064** Write `session_over.json` off the console thread when the recorder has no room for the word: a full notes ring most likely means the session's drive has stopped answering, so writing it on the console thread can hang `close` and every answer after it. — 2026-12-13, [src/control.cpp](../src/control.cpp) — waits on: nothing
- **XY-065** Correct `docs/contracts/control.md`, which says `close` with `over` may be asked again either way: in the recorded case the session is already closing and a second `close` is refused (see XY-063). — 2026-12-13, [control.md](contracts/control.md) — waits on: nothing
- **XY-066** Keep xeyes-run's retry of a failed `session_over.json` working when the tracker comes back first: the retry it asks wl-xcon to send then gets "no session is open" and the word is lost; faults.md overstates it. — 2026-12-13, [src/xeyes_run.cpp](../src/xeyes_run.cpp) — waits on: nothing
- **XY-067** Give xeyes-copy a person-only `--over WHO`, so a person can say a session is over when the word was lost (killed or power lost between `close`'s ok and the recorder's line, XY-063, XY-066), and it is recorded who said it. — 2026-12-13, [src/copy.cpp](../src/copy.cpp) — waits on: nothing
- **XY-054** Check that `Session.position()` counts a row's place as the recorder's condensed rules do when one eye's first image comes after the first row; `audits()` and `condensed_keeps()` rest on it, and only sessions whose eyes begin together are tried. — 2026-12-13, [video/](contracts/xeyes-files.md#video) — waits on: nothing
- **XY-019** Tell the lid from the edge of the iris: where the two are near, looking far up above all, the lid's height can be off by 0.5 mm. — 2026-12-12, [design §4.3](superpowers/specs/2026-12-12-wl-xeyes-design.md#43-the-finder) — waits on: real images, since the simulated white of the eye is drawn as skin
- **XY-020** Let a lid that rests over the top of the pupil be no blink: past a quarter of the edge it is marked one for as long as it stays. — 2026-12-12, [design §4.4](superpowers/specs/2026-12-12-wl-xeyes-design.md#44-good-not-good-and-blinks) — waits on: the first hour of an animal's video, for how low its lids rest

## Debt

- **XY-035** Give the finder a way to fit one spot in a small piece of a picture, for the re-read of patches, which now draws a picture around them for the whole finder to find. — 2026-12-12, [how patches are read](contracts/improved.md#rowsbin-448-bytes-a-row) — waits on: somebody at work on the finder
- **XY-025** Place the simulated eye's P4 from a ray trace: it comes nearest to P1 at about 5° right and 10° down only because its starting place was assumed. A trace through the published eye puts that where the eye looks halfway between lamp and camera, about 25° below straight ahead with the design's layout, off the screen. — 2026-12-12, [pitfall P20](pitfalls.md#in-the-images) — waits on: the layout of lamp and camera being settled

## Needs the rig

- **XY-021** Find how near P1 a P4 can still be trusted: 0.30 mm does no harm on simulated eyes, 0.40 is the limit now, and a real P1 has a skirt. — 2026-12-12, [pitfall P20](pitfalls.md#in-the-images) — waits on: a bench camera, the lamp and the model eye

- **XY-008** Re-set the finder's patch size and the validity limits on real images. — 2026-12-12, [design §4.3](superpowers/specs/2026-12-12-wl-xeyes-design.md#43-the-finder) — waits on: a bench camera, the lamp and the model eye
- **XY-018** Set the joining's times and the fast rule's speed and count again on real gaze, with coarse's noise measured. — 2026-12-12, [the simulated record](measurements/simulation/2026-12-12-joining.md#false-starts-in-an-hour-of-fixation) — waits on: the first recordings of an animal
- **XY-009** Redo the lamp's 0.88 sum with the real meter's certificate, and set and seal both current limits. — 2026-12-12, [design §3.2](superpowers/specs/2026-12-12-wl-xeyes-design.md#32-the-lamp) — waits on: the lamp and a calibrated meter, then the PI's welfare review
- **XY-010** Measure what lossless compression saves on real eye images. — 2026-12-12, [design §3.6](superpowers/specs/2026-12-12-wl-xeyes-design.md#36-order-list) — waits on: a bench camera
- **XY-031** Make each fault happen to real parts (a cable out, the lamp at half, the trigger off, the drive out), and set the lamp's 0.7 and the restarter's times from it. — 2026-12-13, [the faults](contracts/faults.md#each-fault) — waits on: a bench camera and the lamp
- **XY-011** Make the cardboard mock-up of the lamp between screen and camera lens, and of its beam past the stereoscope's near mirror. — 2026-12-12, [design §3.2](superpowers/specs/2026-12-12-wl-xeyes-design.md#32-the-lamp) — waits on: a person at the rig's measurements
- **XY-012** Find out whether OpenIris can read our video, or we its, from a separate session. — 2026-12-12, [design §8](superpowers/specs/2026-12-12-wl-xeyes-design.md#8-passing-ours-against-openiris) — waits on: the Blackfly pair

- **XY-023** Run the three cable measurements between two Linux PCs: the rig's clock, the path and the transport. — 2026-12-12, [how to](measurements/README.md#between-two-pcs) — waits on: two Linux PCs and a cable, which the PI chooses
- **XY-024** Measure how long an image takes from the end of its exposure to memory, at least and at most, and write it in the camera's file. Until then no time is promised. — 2026-12-12, [the contract](contracts/time-messages.md#how-the-cameras-clock-is-found) — waits on: a bench camera and a light pulse of known time
- **XY-028** Write 8 hours at full rate, 0.99 GB/s, with none lost, on a Linux PC with two fast drives. — 2026-12-12, [how to](measurements/README.md#hours-of-writing) — waits on: such a PC, which the PI chooses
- **XY-029** Decide whether video is pushed to the drive as it is written: today the system holds it as long as it likes, and may then make everybody wait. — 2026-12-12, [pitfall P38](pitfalls.md#on-the-drives) — waits on: the 8 hours of XY-028, for whether it happens
- **XY-061** Sync each video file finished during a session to the drive before its description is written, as the recording's last files and a cut front already are: a sync of a whole minute at full rate on the video writer might stall it past what it holds. — 2026-12-13, [pitfall P38](pitfalls.md#on-the-drives) — waits on: the 8 hours of XY-028, for how long such a sync takes
- **XY-062** Read the processor's warmth on the chosen tracker PC, from k10temp (AMD) or coretemp (Intel) under hwmon or its thermal zones, which is tried on a made-up `/sys` only; and check whether k10temp's `Tctl` reads above the die's real temperature, since the warmest `temp*_input` is taken. — 2026-12-13, [design §3.5](superpowers/specs/2026-12-12-wl-xeyes-design.md#35-computer-network-model-eye) — waits on: the PC
- **XY-055** Sum in `recordings.json` the video descriptions and `storage.json` on the lab's storage as well, which a later `xeyes-copy --keep` writes again and so are left out today. — 2026-12-13, [DONE](contracts/xeyes-files.md#done-and-recordingsjson) — waits on: nothing
- **XY-030** Set the share of full video that condensed keeps near losses, 0.21 by the design's sums, from which the recorder tells the hours left; what it keeps whatever the eye does (one image each 100 ms, 2 s a minute) is added to it by arithmetic. — 2026-12-12, [design §3.6](superpowers/specs/2026-12-12-wl-xeyes-design.md#36-order-list) — waits on: the first condensed sessions of an animal
- **XY-038** Rewrite the camera's musts from the requirements study: P4 error 0.25 arcmin or less per 1 ms image in place of must 2; pixel repair and automatic corrections switchable off; a pixel holds twice P4's peak; 99.9% of images within 2 ms; 18 mm wide; the moment the time stamp marks stated; ghosts and leakage at 850 nm on the bench. — 2026-12-13, [design §3.1](superpowers/specs/2026-12-12-wl-xeyes-design.md#31-the-camera-open-the-only-camera-specific-section) — waits on: the makers' answers

## Waiting on another repository

- **XY-022** Take the bridge out of the simulated sessions, so that wl-xcon's own reader is the one tried. — 2026-12-12, [what we ask of wl-xcon](asks/wl-xcon.md#1-the-live-sample-the-designs-5) — waits on: wl-xcon reading the live sample itself
- **XY-013** wl-sync tests 1000 falling edges a second on its eye frame-time input. — 2026-12-12, [design §5](superpowers/specs/2026-12-12-wl-xeyes-design.md#5-interfaces) — waits on: wl-sync
- **XY-014** wl-xpreproc restates its sample-count rules in ms, for 1000 a second. — 2026-12-12, [design §5](superpowers/specs/2026-12-12-wl-xeyes-design.md#5-interfaces) — waits on: wl-xpreproc
- **XY-015** wl-xcamacq moves the behavior cameras, lamps and filters to 940 nm. — 2026-12-12, [design §5](superpowers/specs/2026-12-12-wl-xeyes-design.md#5-interfaces) — waits on: wl-xcamacq
- **XY-016** The NAS has the size and link the recordings need. — 2026-12-12, [design §3.5](superpowers/specs/2026-12-12-wl-xeyes-design.md#35-computer-network-model-eye) — waits on: wl-stack
