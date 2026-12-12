# Dependencies

One line per dependency: what it is for, its license, and where and when the license was read. A new
one needs a one-line reason where it is declared, a `third_party` entry in `wl.yaml`, and a line here,
in the same commit. A license not read from the project's own files is marked UNVERIFIED. Copyleft or
closed licenses also need the PI's yes.

## In the programs themselves

- **toml++** (`3.5.1`, pinned by SHA-256) — reads `cameras/<model>.toml` and the tracker's settings file in C++; the design's choice for it. Headers only, used by the source files `src/toml_*`, and its own build is not run. Released 2026-11-22. License: MIT, the text in its `LICENSE`, read from the release archive 2026-12-12; it asks that its notice go with any copy of our programs we give away.
- **nlohmann/json** (`3.12.0`, pinned by SHA-256) — writes the recording's `.json` and `.jsonl` files; and packs the commands, their answers and the small pictures as msgpack. The plan's choice. Headers only, used by `src/record*`, `src/control*` and `src/preview*`, and its own build is not run. Released 2025-04-11. License: MIT, the text in its `LICENSE.MIT`, read from the release archive 2026-12-12. Two of its headers hold others' code under the same license, by their own notices: `detail/conversions/to_chars.hpp` (Florian Loitsch) and `detail/output/serializer.hpp` (Björn Hoehrmann). Their notices go with any copy of our programs we give away, as its own does.
- **libzmq** (`4.3.5`, pinned by SHA-256) — carries commands and small pictures between the console and the tracker, as it does inside wl-xcon. The design's choice (§11). Released 2023-10-09. License: **Mozilla Public License 2.0**, the text in its `LICENSE`, read from the release archive 2026-12-12: copyleft for its own files only. So it is used **unmodified, and as a shared library of its own** beside our programs, never built into them; whoever gets our programs is told where its source is. **Its archive holds others' code, read the same day:** `external/wepoll` (a BSD text, for Windows) and `external/unity` (MIT, its tests), neither built here, and `external/sha1` (the three-clause BSD text), which is built and whose notice goes along.
- **cppzmq** (`4.11.0`, pinned by SHA-256) — libzmq's C++ header, used by `src/control*`, `src/preview*` and `xeyes-measure`. Released 2025-06-20. License: MIT's text, in its `LICENSE`, read from the release archive 2026-12-12.

## To build and test (nothing here ships)

- **A C++20 compiler** — the design's language for everything that runs. CI uses Ubuntu 24.04's g++ and clang++. Built here with Apple clang 21 on a development Mac.
- **CMake** (`>=3.28`) — the usual C++ build tool, and the one GoogleTest and Aravis' users meet most. 3.28, which Ubuntu 24.04 has, for leaving libzmq's own programs out of our build (`EXCLUDE_FROM_ALL` of `FetchContent_Declare`). License: `Apache-2.0 AND BSD-3-Clause`, the `License-Expression` of the cmake 4.5.1 wheel, read 2026-12-12.
- **Ninja** — runs the build; optional, any CMake generator works. License: Apache-2.0, the `License-Expression` of the ninja 1.13.2 wheel, read 2026-12-12.
- **GoogleTest** (`1.18.0`, pinned by SHA-256) — the C++ tests. Chosen because CTest finds its tests by itself and it is widely kept up; released 2026-08-10. License: the three-clause BSD text in its `LICENSE`, read from the release archive 2026-12-12.
- **Python** (`>=3.11`) — simulation, the reference finder, tests, `compare`; never in a session. License: Python Software Foundation License Version 2, as wl-xonline's record of 2026-12-06 says.
- **setuptools** (`>=77`) — builds the Python package; 77 for the `license` expression. License: MIT, the `license_expression` PyPI shows for 84.2.1, read 2026-12-12.
- **pytest** (`>=8`) — the Python tests. License: MIT, the `License-Expression` of the 9.2.0 wheel, read 2026-12-12.
- **PyYAML** (`>=6`) — a test reads `wl.yaml`. License: MIT, the `License` field of the 6.0.4 wheel, read 2026-12-12.
- **numpy** (`>=2`) — simulated eyes, the lamp's reach and the reference finder: arrays, random numbers and the Fourier transform, the usual library for them. 2 is the current major version. License: `BSD-3-Clause AND 0BSD AND MIT AND Zlib AND CC0-1.0`, the `License-Expression` of the 2.5.5 wheel, read 2026-12-12.
- **pyzmq** (`>=27`) — the tests' console. License: BSD-3-Clause, the `License-Expression` of the 27.3.0 wheel, read 2026-12-12. The wheel brings a libzmq of its own.
- **msgpack** (`>=1.1`) — the tests' console, and the golden pairs: a reader that is not the one our program uses. License: Apache-2.0, the `License-Expression` of the 1.2.4 wheel, read 2026-12-12.
- **playwright** (`>=1.50`) — opens the mock-ups in a real browser and measures what overlaps or is cut. License: Apache-2.0, the `License` field of the 1.66.0 wheel, read 2026-12-12. It brings greenlet (`MIT AND PSF-2.0`, the 3.5.6 wheel). **The browser is a download of its own** (`python -m playwright install chromium`): without one those tests are skipped, and CI gets it.
- **IBM Plex Sans, Sans Condensed and Mono, and Newsreader** (in `docs/mockups/fonts/`) — the typefaces of the lab and of its mark, as wl-xcon's console has them, so that the mock-ups open without a network. License: SIL Open Font License 1.1, both texts beside them, read 2026-12-12.
- **coverage** (`>=7.10`) — tells the mutation tool which tests reach each function, so the full check is shorter; 7.10 is the first whose `patch` setting measures the Python programs a test starts, as `tools/suite_progress/coverage.ini` records. License: Apache-2.0, the `License` field of the 7.18.0 wheel, read 2026-12-12.
- **wl-manifest** (a pinned commit) — checks `wl.yaml` in CI. A lab package.

## Expected by the plan, not used yet

Each is added by the task that first needs it. Licenses read 2026-12-12 from each project's own
repository, or from PyPI where that is said.

| Library | For | License |
|---|---|---|
| zstd | Compression after a session, if it wins the test on images | BSD; the same project also offers the GPL, which we would not take |
| **Aravis** | The first camera back end | **LGPL 2.1 or later. Needs the PI's yes.** Separate, unmodified, optional at build (the design, §11). Not needed by the no-hardware plan |
| A camera maker's library | Only if the chosen camera needs one | Unread but for Baumer's (the camera check, §1.2). **Needs the PI's yes** |

## Could not be verified

- That the workflow runs on GitHub: it has not been pushed. The same steps were run by hand (`docs/CHECKPOINT.md`).
- GoogleTest's and CMake's behavior on any Linux but Ubuntu 24.04.
