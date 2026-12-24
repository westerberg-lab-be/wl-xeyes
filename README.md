# wl-xgaze

Named `wl-xeyes` until 2026-12-23. The files of a session still say `xeyes` (their folder, their formats) until version 2 of
them, and so does the page about version 1, `docs/contracts/xeyes-files.md`.

The lab's own eye tracker, for head-fixed macaques (a separate rig for people comes later, with the
same software). On its own Linux PC it runs two eye cameras, finds each eye's pupil and two
reflections of an infrared lamp in every image, and sends every result to
[wl-xcon](https://github.com/westerberg-lab-be/wl-xcon) with its time and an honest "good" or "not
good, because". The two reflections are P1, from the front of the cornea, and P4, from the back of
the lens; their difference is the precise gaze signal (dual-Purkinje tracking).

**Status: scaffolded.** The format of the live sample is fixed, in C++ and Python
(`docs/contracts/live-sample.md`), and so is the raw video record. Python draws simulated eye images with
known truth, and simulated cameras play them. The finder finds pupil, P1 and P4 in them, and says when not to
be believed. The program, `xgaze-track`, runs it on two simulated cameras, pairs the eyes and sends the samples, and
wl-xcon's simulated session has been played through it. Given the
rig's answers to its time messages (`docs/contracts/time-messages.md`), it puts every sample on the rig's clock, with an error that has
held on simulated clocks. It can record what it measures, with the video
(`docs/contracts/xeyes-files.md`), says how many hours still fit and keeps less as the drive fills. After a session `xgaze-copy` packs the
video without loss, copies it to the lab's storage, checks the copy there, and only then removes the original. A console can run the program
and watch small pictures of both eyes (`docs/contracts/control.md`; mock-ups of its pages are in `docs/mockups/`). `xgaze-retrack` reads a recording again, with the same
finder and perhaps better settings (`docs/contracts/improved.md`), and `python -m wl_xgaze.compare` sets the results against OpenIris's in the four tests
that decide whether our data may be analyzed (`docs/contracts/comparing.md`). How the two gaze signals join, and a quick rule for a saccade's
start, are fixed in `docs/contracts/joining.md`. A second program, `xgaze-run`, starts the tracker again when it stopped or stands still, and
the session goes on (`docs/contracts/faults.md`). **No camera is chosen, and the finder has seen no real eye:**
every speed and precision in the design is a target. Where the build is lives in `docs/CHECKPOINT.md`. The design is
`docs/superpowers/specs/2026-12-12-wl-xeyes-design.md` and the plan for the work that needs no hardware
`docs/superpowers/plans/2026-12-12-wl-xeyes-no-hardware.md`.

It is written from published papers only. No one who writes it opens the source, wiki, README or
tutorials of OpenIris or OpenIrisDPI: see `CLEANROOM.md`.

**Not a medical device, and not eye-safety advice.** It is used with an infrared lamp near the eyes.
The design's light limits are arithmetic for one lamp and one rig, and hold only after a reading with
a calibrated meter on yours.

## Working on it

Needs a C++20 compiler and Python 3.13 or newer. CMake and Ninja come with the `dev` extra if the
system has none. The first configure downloads GoogleTest, toml++, nlohmann/json, libzmq, cppzmq and zstd, pinned by hash.

```sh
python3 -m venv .venv && . .venv/bin/activate
pip install -e ".[dev]"
cmake -S . -B build -G Ninja && cmake --build build
ctest --test-dir build --output-on-failure --no-tests=error
pytest -q
```

Conventions for working here, human or AI, are in `CLAUDE.md`.

## License

Apache-2.0 (`LICENSE`), the same text as wl-xcon's.
