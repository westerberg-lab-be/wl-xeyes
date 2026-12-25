# Dependencies

One line per dependency: what it is for, its license, and where and when the license was read. A new
one needs a one-line reason where it is declared, a `third_party` entry in `wl.yaml`, and a line here,
in the same commit. A license not read from the project's own files is marked UNVERIFIED. Copyleft or
closed licenses also need the PI's yes.

## In the programs themselves

- **toml++** (`3.5.1`, pinned by SHA-256) — reads `cameras/<model>.toml` and the tracker's settings file in C++; the design's choice for it. Headers only, used by the source files `src/toml_*`, and its own build is not run. Released 2026-11-22. License: MIT, the text in its `LICENSE`, read from the release archive 2026-12-12; it asks that its notice go with any copy of our programs we give away.
- **nlohmann/json** (`3.12.0`, pinned by SHA-256) — writes the recording's `.json` and `.jsonl` files; and packs the commands, their answers and the small pictures as msgpack. The plan's choice. Headers only, used by `src/record*`, `src/copy.cpp`, `src/control*` and `src/preview*`, and its own build is not run. Released 2025-04-11. License: MIT, the text in its `LICENSE.MIT`, read from the release archive 2026-12-12. Two of its headers hold others' code under the same license, by their own notices: `detail/conversions/to_chars.hpp` (Florian Loitsch) and `detail/output/serializer.hpp` (Björn Hoehrmann). Their notices go with any copy of our programs we give away, as its own does.
- **zstd** (`1.5.7`, pinned by SHA-256) — packs the video after a session, and unpacks it to check the copy. Chosen on simulated images, beside eleven others ([the record](measurements/dev-mac/2026-12-12-compress.md)): once each image has had its block's mean taken off, its quickest level packs an eye that looks, which is most of a session, smaller than anything else that was tried, and many times faster than what comes next. JPEG-LS, made for images, packs a saccade and a blink a little smaller, and reads back far more slowly. Real images may differ (XY-010). Of its library only `lib/common`, `lib/compress` and `lib/decompress` are built, by our own CMake file. Released 2025-02-19; 1.6.0 is three weeks old, and this program is trusted to remove recordings. License: **the BSD one of the two it offers**, the three-clause text in its `LICENSE` (Meta Platforms); `COPYING`, the GPL's version 2, is the other, and we do not take it. Both read from the release archive 2026-12-12. Its notice goes with any copy of our programs we give away.
- **BLAKE3** (`1.8.7`, pinned by SHA-256) — the sums in a session's `DONE`, which `xgaze-copy` writes (`docs/contracts/xeyes-files.md`, "DONE"); its reference C implementation, as the PI chose (2026-12-13). Of its archive only `c/blake3.c`, `c/blake3_dispatch.c` and `c/blake3_portable.c` are built, by our own CMake file, with every SIMD path turned off: one portable path on every machine, and the sums are read at the speed of the lab's storage anyway. Python has its own reading of the same function, written from memory of its specification (`wl_xgaze/blake3.py`), and checked against the archive's `test_vectors/test_vectors.json`. Release date not checked. License: **CC0 1.0, the first of the three it offers**, the text in its `LICENSE_CC0`; `LICENSE_A2` (Apache 2.0) and `LICENSE_A2LLVM` (Apache 2.0 with LLVM's exception) are the others, and we do not take them. All read from the release archive 2026-12-13. CC0 asks for no notice; we keep its name with our programs all the same.
- **backports.zstd** (`>=1.0`, only below Python 3.14) — reads packed video in Python; the same module as `compression.zstd`, which Python has from 3.14 on. License: `PSF-2.0 AND BSD-3-Clause`'s texts, in its `LICENSE.txt` and `LICENSE_zstd.txt`, read from the 1.8.1 source archive 2026-12-12.
- **libzmq** (`4.3.5`, pinned by SHA-256) — carries commands and small pictures between the console and the tracker, as it does inside wl-xcon. The design's choice (§11). Released 2023-10-09. License: **Mozilla Public License 2.0**, the text in its `LICENSE`, read from the release archive 2026-12-12: copyleft for its own files only. So it is used **unmodified, and as a shared library of its own** beside our programs, never built into them; whoever gets our programs is told where its source is. **Its archive holds others' code, read the same day:** `external/wepoll` (a BSD text, for Windows) and `external/unity` (MIT, its tests), neither built here, and `external/sha1` (the three-clause BSD text), which is built and whose notice goes along.
- **cppzmq** (`4.11.0`, pinned by SHA-256) — libzmq's C++ header, used by `src/control*`, `xcore/include/xcore/control_socket.hpp`, `src/preview*` and `xgaze-measure`. Released 2025-06-20. License: MIT's text, in its `LICENSE`, read from the release archive 2026-12-12.

## To build and test (nothing here ships)

- **A C++20 compiler** — the design's language for everything that runs. CI uses Ubuntu 24.04's g++ and clang++. Built here with Apple clang 21 on a development Mac.
- **Rust** (`1.100.0`, pinned in `rust-toolchain.toml`; `rustc`, `cargo` and the standard library) — the language of the eye box's firmware and of its tests on a computer (the eye box plan, Call 1; the design's rule that what runs while recording is Rust or C++). `rustup` fetches that version when it is missing. License: `Apache-2.0 OR MIT`, as `share/doc/rust/COPYRIGHT.html` and `README.md` of the 1.100.0 toolchain say, read 2026-12-25; cargo's own `LICENSE-APACHE` and `LICENSE-MIT` lie beside them. The same file names parts of the toolchain under other licenses. **What of the standard library goes into the box's firmware, and whose notices go with it, is to be read again when a firmware is given away**; nothing is built for the box yet.
- **CMake** (`>=3.28`) — the usual C++ build tool, and the one GoogleTest and Aravis' users meet most. 3.28, which Ubuntu 24.04 has, for leaving libzmq's own programs out of our build (`EXCLUDE_FROM_ALL` of `FetchContent_Declare`). License: `Apache-2.0 AND BSD-3-Clause`, the `License-Expression` of the cmake 4.5.1 wheel, read 2026-12-12.
- **Ninja** — runs the build; optional, any CMake generator works. License: Apache-2.0, the `License-Expression` of the ninja 1.13.2 wheel, read 2026-12-12.
- **GoogleTest** (`1.18.0`, pinned by SHA-256) — the C++ tests. Chosen because CTest finds its tests by itself and it is widely kept up; released 2026-08-10. License: the three-clause BSD text in its `LICENSE`, read from the release archive 2026-12-12.
- **Python** (`>=3.13`) — simulation, the reference finder, tests, `compare`; never in a session. License: Python Software Foundation License Version 2, as wl-xlivefeed's record of 2026-12-06 says.
- **setuptools** (`>=77`) — builds the Python package; 77 for the `license` expression. License: MIT, the `license_expression` PyPI shows for 84.2.1, read 2026-12-12.
- **pytest** (`>=8`) — the Python tests. License: MIT, the `License-Expression` of the 9.2.0 wheel, read 2026-12-12.
- **PyYAML** (`>=6`) — a test reads `wl.yaml`, and `files.done` and the tests read `DONE`, which is YAML in wl-xpreproc's DoneMarker shape (`xgaze-copy` itself writes it by hand: no C++ YAML library). License: MIT, the `License` field of the 6.0.4 wheel, read 2026-12-12.
- **numpy** (`>=2`) — simulated eyes, the lamp's reach and the reference finder: arrays, random numbers and the Fourier transform, the usual library for them. 2 is the current major version. License: `BSD-3-Clause AND 0BSD AND MIT AND Zlib AND CC0-1.0`, the `License-Expression` of the 2.5.5 wheel, read 2026-12-12.
- **pyzmq** (`>=27`) — the tests' console. License: BSD-3-Clause, the `License-Expression` of the 27.3.0 wheel, read 2026-12-12. The wheel brings a libzmq of its own.
- **msgpack** (`>=1.1`) — the tests' console, and the golden pairs: a reader that is not the one our program uses. License: Apache-2.0, the `License-Expression` of the 1.2.4 wheel, read 2026-12-12.
- **playwright** (`>=1.50`) — opens the mock-ups and the comparison's page in a real browser and measures what overlaps or is cut. License: Apache-2.0, the `License` field of the 1.66.0 wheel, read 2026-12-12. It brings greenlet (`MIT AND PSF-2.0`, the 3.5.6 wheel). **The browser is a download of its own** (`python -m playwright install chromium`): without one those tests are skipped, and CI gets it.
- **IBM Plex Sans, Sans Condensed and Mono, and Newsreader** (in `docs/mockups/fonts/`) — the typefaces of the lab and of its mark, as wl-xcon's console has them, so that the mock-ups open without a network. License: SIL Open Font License 1.1, both texts beside them, read 2026-12-12.
- **coverage** (`>=7.10`) — tells the mutation tool which tests reach each function, so the full check is shorter; 7.10 is the first whose `patch` setting measures the Python programs a test starts, as `tools/suite_progress/coverage.ini` records. License: Apache-2.0, the `License` field of the 7.18.0 wheel, read 2026-12-12.
- **wl-manifest** (a pinned commit) — checks `wl.yaml` in CI. A lab package.

## Expected by the plan, not used yet

Each is added by the task that first needs it. Licenses read 2026-12-12 from each project's own
repository, or from PyPI where that is said.

| Library | For | License |
|---|---|---|
| **Aravis** | The first camera back end | **LGPL 2.1 or later. The PI's yes, 2026-12-23: "aravis is fine, if it is sufficient for our needs"; whether it is, is being checked (XY-002).** Separate, unmodified, optional at build (the design, §11). Not needed by the no-hardware plan |
| A camera maker's library | Only if the chosen camera needs one | Unread but for Baumer's (the camera check, §1.2). **Needs the PI's yes** |

## Could not be verified

- That the workflow runs on GitHub: it has not been pushed. The same steps were run by hand (`docs/CHECKPOINT.md`).
- JPEG-LS, JPEG XL, PNG and LZ4 were tried through `imagecodecs`, on a development machine only. It is no dependency, and its license was not read.
- GoogleTest's and CMake's behavior on any Linux but Ubuntu 24.04.
