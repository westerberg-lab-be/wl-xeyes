# wl-xeyes without hardware: implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or
> superpowers:executing-plans to implement this plan task by task. Steps use checkbox (`- [ ]`) syntax for tracking.
> The PI's process rule governs: "a plan is a design and a list of tests, built once"; **a fresh builder per task**, no
> per-task review, **one whole-build review at the end**. A builder sees its own task, this header, Global Constraints,
> Review Focus, Calls, the design, and the Interfaces blocks of earlier tasks. No complete code is given here; the tests
> are the specification.

**Status: written 2026-12-12, not started.** Tasks 1, 2 and 4 may start at once.

**Goal:** everything in the design's §10 that needs no hardware, ending at its stage 0 gate: simulated images in, samples
out, read by wl-xcon, with every fault handled.

**Architecture:** one C++ program, `xeyes-track`. A camera (simulated, played from a file, or pushed image by image)
feeds one finder per eye; validity judges each measurement; `pair` joins the eyes; `send` puts them on the cable and
`record` in the files. Python draws the simulated eyes, holds the slow reference finder the C++ is judged by, and drives
wl-xcon's own simulated session through all of it.

**Tech Stack:** C++20, CMake, GoogleTest; numpy for simulation and the reference finder; pytest. Added by the task that
first needs each: toml++ (Task 4), nlohmann/json (Task 6), zstd (Task 8), libzmq and cppzmq (Task 10).

**Spec:** `docs/superpowers/specs/2026-12-12-wl-xeyes-design.md`, approved 2026-12-12 (§N below are its sections).

**Where:** branch `build-1`, off `main`. Side-by-side tasks each get a worktree and merge into `build-1` in task order.
Ledger, git-ignored: `.superpowers/sdd/2026-12-12-wl-xeyes-no-hardware/`.

## Order, and what waits on what

| Task | Needs | May run beside | Waits on something outside |
|---|---|---|---|
| 1 Sample format, golden files | nothing | 2, 4 | Its adoption waits on wl-xcon. Nothing here waits for that |
| 2 Simulated eyes, lamp reach | nothing | 1, 4 | |
| 3 Finder and validity | 2 | 4 | |
| 4 Simulated camera, file player | nothing | 1, 2, 3 | |
| **5 First full simulated session** | 1-4 | | Builds against wl-xcon as it is today |
| 6 Files | 5 | 7, 9 | Version 1 is frozen only once wl-xpreproc agrees |
| 7 Clocks and sending | 5 | 6, 9 | The two-PC measurement: two Linux PCs and a cable |
| 8 Full-rate writing; compress, copy, check | 6 | 9, 10 | The 8 h run: a Linux PC with two fast drives. The real NAS: later |
| 9 Joining and the fast rule | 1, 2 | 3-8 | Its place in the rig: wl-xcon |
| 10 Control, pictures, settings, mock-ups | 5, 6 | 8, 9 | The console pages: the PI's yes to the mock-ups, then wl-xcon |
| 11 Faults and restart | 6, 7, 10 | 12 | The pause itself: wl-xcon, and the PI's welfare review before any animal |
| 12 Re-read and `compare` | 3, 6 | 11 | Real video: the Blackfly pair |
| 13 The stage 0 gate | all | | The two waits of Tasks 7 and 8 |

## Global Constraints

- **Clean room** (`CLEANROOM.md`). No one opens, fetches or searches OpenIris or OpenIrisDPI source, wiki, README,
  tutorials or repositories. **The builders of Tasks 2, 3, 9 and 12 do not open** wl-xcon's `wl_xcon/eye.py`, its
  `docs/research/openiris-dpi.md`, or wl-xpreproc's `wl_xpreproc/eye/ohdpi.py`. Task 5's bridge is built from the first
  alone, and its builder builds neither 2, 3 nor 12. Every method choice gets its line in `CLEANROOM.md` in the same commit.
- **No camera is chosen.** No camera's number in code or defaults: it comes from `cameras/<model>.toml`. Finder and
  validity distances are in mm at the eye. `cameras/example.toml` is the design's example, and says so.
- **Every speed is a TARGET** until its script has a record (the table below). Tests assert no time, except those that
  assert a wait's configured length on a simulated clock.
- **Nothing is ordered, pushed or created on GitHub by a builder.** Never `git stash`. Nothing changes in a neighbor's
  repository: a need there is a contract here, golden files here, and an ask in `docs/asks/`.
- **The repository is public.** `tests/test_skeleton.py` catches paths and addresses; names are the builder's to catch.
- **Hot path**, image to sent sample: no allocation after `start`, no file or log writing, no lock another thread can
  hold, no unbounded loop. Task 5's allocation test covers it, and each later task that touches it keeps it passing.
- **A refused position is never a position.** Where a mark is not good, the numbers beside it are NaN, live. The file
  keeps the refused number in its own column, marked.
- **Units and axes, everywhere.** Pixels are full-sensor pixels, x right, y **down**, a pixel's center at an integer.
  Distances ending `_mm` are at the eye. Times are integer nanoseconds. Degrees never appear: wl-xcon holds the maps.
- **Commit only behind both suites, in one chain**, from the task's worktree:
  ```bash
  set -o pipefail; cmake --build build && ctest --test-dir build --output-on-failure --no-tests=error | tail -3 \
    && pytest -q 2>&1 | tail -5 && wl-check . && git add <files> && git commit -F <message file>
  ```
  Read the last lines, not the exit code. Messages end with the session's attribution lines.
- **Docs in the same commit** where a task changes what one says. `docs/CHECKPOINT.md` is rewritten at each task's end.
- **The full check** (`ci.yml`, started by hand) runs once, before the merge ask. Not per task.

## Review Focus

1. **A P4 where there is none.** Every blink gives one to a naive finder. Task 3's `test_blinks_are_marked`.
2. **The sign and axes of P1 − P4**, from image to wl-xcon's map. A flip looks fine until a target is missed. Task 5's
   `test_looking_right_and_up_reads_right_and_up`.
3. **One eye late, then early.** The late eye's image must not be paired with the next pulse. Task 5's
   `test_a_late_eye_is_never_paired_with_another_pulse`.
4. **A restart in the middle of a file.** Task 11's `test_a_restart_never_reopens_a_closed_file`.
5. **A copy checked against the copy.** The check must read back from the destination, unpack, and compare with the sum
   taken when the original was written. Task 8's `test_a_copy_damaged_on_the_way_is_caught`.

## Calls taken in this plan

1. **The sample's contract is drafted here** and wl-xcon owns it once it adopts it (§5 says wl-xcon owns the format).
   Until then `docs/contracts/live-sample.md` governs.
2. **Positions travel in camera pixels**, with each eye's µm per pixel in the message. Pixels are what is measured, and
   what wl-xcon's map and wl-xpreproc's raw definition take today. P1's own position travels too, so a reader can
   rebuild P4 (P1 − fine) and the pupil (P1 + coarse).
3. **A test bridge, not a change in wl-xcon, gives the first session.** wl-xcon asks for OpenIris's message today. A
   small Python program takes our samples and answers that request. It is a test tool, and goes when wl-xcon reads ours.
4. **First sessions run in step, not in real time.** Python draws each image and waits for its sample. Real-time runs
   come with the simulated camera, which plays images drawn beforehand.
5. **Tests send one image a display frame.** That is enough to judge positions and marks, and cheap enough for CI.
6. **The judge and the C++ use the same steps in the same order**, so they can be compared number by number.
7. **The finder is judged against the best possible fit at each brightness.** §9's 0.02 pixel applies where that is possible.
8. **The blink rule's starting numbers** (Task 3) are mine, set on simulated eyes, and re-set on real ones (XY-008).
9. **nlohmann/json writes both JSON and msgpack**, so there is no separate msgpack library. toml++ reads the camera files.
10. **Mutation:** wl-xcon's `tools/mutate.py`, copied by Task 2, for Python. For C++ the builder breaks each new check by hand.
11. **`cameras/example.toml` at 1000/s is the default in tests**; each test that depends on rate runs at 500 as well.

## Speeds: every one a TARGET, its script, its record

Records go to `docs/measurements/<machine>/<date>-<name>.md`, with raw output beside them. A development machine's record
is labeled one and never cited for the rig. **The rig's figures wait for the tracker PC.**

| TARGET (§1, §4.2) | Script | Task | Record | Machine it needs |
|---|---|---|---|---|
| Find one image: 0.4 ms median, 0.7 ms for 99.9% | `tools/measure_find.py` | 3 | `find` | any; then the tracker PC |
| Pair, pack, send, arrive: 0.2 / 0.8 ms | `tools/measure_path.py` | 7 | `path` | one PC on loopback; then two |
| Image in memory to wl-xcon's side of the cable | `tools/measure_path.py --cable` | 7 | `path-cable` | **two Linux PCs** |
| Clock offset's error between the PCs | `tools/measure_clock.py` | 7 | `clock` | **two Linux PCs** |
| Binary UDP against ZeroMQ | `tools/measure_transport.py` | 7, 10 | `transport` | **two Linux PCs** |
| Both cameras' images written, 0.99 GB/s, 8 h, none lost | `tools/measure_write.py` | 8 | `write` | **a Linux PC with two fast drives** |
| Compress, copy, check: 0.28 GB/s each | `tools/measure_copy.py` | 8 | `copy` | the same; then the NAS |
| Middle of exposure to wl-xcon: 3 ms median, 5 ms for 99.9% | not in this plan: needs a camera and a light pulse | stage 2-3 | | the rig |
| End of exposure to memory: 1.2 ms | not in this plan: needs a camera | stage 2 | | the bench |
| Both exposures within 5 µs | not in this plan: needs a scope | stage 2 | | the bench |

## File structure

| File | Task | Responsibility |
|---|---|---|
| `docs/contracts/live-sample.md`, `tests/golden/live-v1/` | 1 | the sample, byte by byte |
| `include/xeyes/live.hpp`, `src/live.cpp`, `wl_xeyes/live.py` | 1 | pack and unpack it |
| `cameras/example.toml`, `wl_xeyes/cameras.py` | 2 | a camera's numbers |
| `wl_xeyes/simeyes.py`, `simmotion.py`, `reach.py` | 2 | simulated images with truth; movement; the lamp's reach |
| `wl_xeyes/finder.py`, `validity.py`, `fitbound.py` | 3 | the judge; the best possible fit |
| `include/xeyes/finder.hpp`, `validity.hpp`, `src/finder.cpp`, `validity.cpp`, `src/xeyes_find.cpp` | 3 | the real ones |
| `include/xeyes/camera.hpp`, `src/camera_sim.cpp`, `camera_file.cpp`, `camera_push.cpp`, `docs/contracts/raw-video.md` | 4 | one interface, three back ends |
| `include/xeyes/pair.hpp`, `send.hpp`, `src/pair.cpp`, `send.cpp`, `xeyes_track.cpp` | 5 | the program |
| `wl_xeyes/bridge.py`, `xconsim.py` | 5 | wl-xcon's session through our tracker |
| `include/xeyes/record.hpp`, `src/record.cpp`, `wl_xeyes/files.py`, `docs/contracts/xeyes-files.md` | 6 | `xeyes/` |
| `include/xeyes/clock.hpp`, `src/clock.cpp`, `docs/contracts/time-messages.md` | 7 | two PCs, one time |
| `include/xeyes/copy.hpp`, `src/copy.cpp` | 8 | compress, copy, check, remove |
| `wl_xeyes/join.py`, `docs/contracts/joining.md`, `tests/golden/join-v1/` | 9 | the rules wl-xcon adopts |
| `include/xeyes/control.hpp`, `preview.hpp`, `suggest.hpp`, `docs/contracts/control.md`, `docs/mockups/` | 10 | the console's side |
| `src/xeyes_run.cpp`, `docs/contracts/faults.md` | 11 | start, watch, restart |
| `src/xeyes_retrack.cpp`, `wl_xeyes/compare.py` | 12 | the same finder later; the four tests |
| `docs/asks/<neighbor>.md` | 1, 6-11 | what we need from each |

## Steps, the same in every task

- [ ] **Step 1:** write the task's tests; run them; see them fail for the right reason (a missing symbol proves nothing).
- [ ] **Step 2:** implement to the Interfaces block.
- [ ] **Step 3:** run the task's tests. Break each new check by hand once, see the test name it, put it back.
- [ ] **Step 4:** the docs the task names, `docs/CHECKPOINT.md`, then the Global Constraints chain.

---

# Phase A: to the first full simulated session

### Task 1: The live sample, byte by byte (§5, §10 item 1)

**Files:** create `docs/contracts/live-sample.md`, `include/xeyes/live.hpp`, `src/live.cpp`, `wl_xeyes/live.py`,
`tools/make_golden.py`, `tests/golden/live-v1/`, `docs/asks/wl-xcon.md`; tests `tests/test_live.py`,
`tests/cpp/live_test.cpp`. Modify `CMakeLists.txt`, `wl.yaml` (`publishes: eye-live-sample`).

**Must not touch:** anything in wl-xcon.

**The message.** Little-endian, no padding beyond what is shown, at most 728 bytes: one header, then 1 to 5 samples,
**newest first**. Every `reserved` byte is written 0 and ignored when read.

| Header, 48 bytes | Type | Meaning |
|---|---|---|
| 0 | 4 bytes | `XEYE` |
| 4 | u16 | format version, 1 |
| 6 | u8 | samples in this message, 1-5 |
| 7 | u8 | tracker: 1 wl-xeyes, 2 OpenIris through wl-xcon's adapter |
| 8, 10, 12 | 3 × u16 | the tracker's program version; 0.0.0 not stated |
| 14 | u16 | setup number; 0 not stated |
| 16 | u32 | settings number; 0 not stated |
| 20 | u32 | run number, drawn at random when the program starts, so a reader sees a restart |
| 24 | u16 | images per second, as set; 0 not stated |
| 26 | u16 | reserved |
| 28, 32 | 2 × f32 | µm at the eye per pixel, left, right; NaN not stated |
| 36 | u32 | reserved |
| 40 | i64 | time sent, ns, on the rig's clock |

| Sample, 136 bytes | Type | Meaning |
|---|---|---|
| 0 | u64 | pulse count |
| 8 | i64 | middle of the exposure, ns, on the rig's clock |
| 16 | u32 | that time's error, ± ns; 4294967295 unknown |
| 20 | u16 | pulses with no sample since the last one; stops at 65535 |
| 22 | u8 | barcode line: 0 low, 1 high, 2 unknown |
| 23 | u8 | flags: bit 0, the two eyes are in step, so vergence may be used; bit 1, the clock is trusted; bit 2, the time is arrival time |
| 24, 80 | 2 × 56 bytes | left eye, right eye |

| Eye, 56 bytes | Type | Meaning |
|---|---|---|
| 0, 1 | 2 × u8 | mark of the fine signal; mark of the coarse signal |
| 2 | u8 | who says so: 1 measured, 2 inferred |
| 3 | u8 | lamp number; 1 |
| 4, 8 | 2 × f32 | fine: P1 − P4, x and y, px |
| 12, 16 | 2 × f32 | coarse: pupil − P1, x and y, px |
| 20, 24 | 2 × f32 | confidence of fine and of coarse, 0 to 1 |
| 28 | f32 | pupil, long axis, mm |
| 32, 36 | 2 × f32 | upper and lower lid from the pupil's center, mm, up positive |
| 40 | f32 | torsion, degrees; NaN until built |
| 44, 48 | 2 × f32 | P1, x and y, px |
| 52 | u32 | reserved |

Marks: `0 good, 1 blink, 2 P1 lost, 3 P4 lost, 4 pupil lost, 5 late, 6 not believable, 7 no image`. **If a mark is not
0, its two numbers are NaN and its confidence 0.** Losing P4 leaves coarse good; losing P1, or a blink, marks both. The
time fields use the clock wl-xcon passes to its tracker's `poll(at)`. "The rig's clock" means that clock throughout.

**Interfaces, produces:**
- Python, frozen dataclasses: `EyeSample(fine_mark, coarse_mark, said_by, lamp, fine, coarse, fine_confidence,
  coarse_confidence, pupil_mm, lid_upper_mm, lid_lower_mm, torsion_deg, p1)`, `Sample(pulse, mid_ns, error_ns, gap, barcode,
  flags, left, right)`, `Message(tracker, version, setup, settings, run, rate_hz, um_per_px, sent_ns, samples)`;
  `Mark(IntEnum)`; `pack(message: Message) -> bytes`; `unpack(data: bytes) -> Message`, which raises `live.FormatError(str)`.
- `live.Reader()`: `accept(data: bytes) -> list[Sample]`, the samples not seen before, oldest first; `lost: int`, pulses
  never received; `restarts: int`. The reference for wl-xcon's reader.
- C++: the same structs in `xeyes::live`; `std::size_t pack(const Message&, std::span<std::byte>) noexcept`, 0 if it does
  not fit; `std::optional<Message> unpack(std::span<const std::byte>) noexcept`.
- `tools/make_golden.py [--check]`: writes each `<name>.bin` and `<name>.json` (the same values, NaN as `null`).

**Golden files:** `one_good` (184 bytes), `five_good` (728), `p4_lost_left`, `blink_both`, `one_eye_no_image`,
`clock_unknown`, `from_openiris` (tracker 2, said by 2, bit 2 set, setup 0), `gap_saturated`.

**Tests**
- `test_golden_files_are_the_codes_own`: `make_golden.py --check` finds no difference; `one_good.bin` is 184 bytes, `five_good.bin` 728.
- `test_each_field_sits_at_its_documented_offset`: over the three tables, changing one field changes only its own bytes.
- `test_python_and_cpp_read_each_others_bytes`: C++ unpacks and re-packs every golden file to the same bytes.
- `test_a_lost_signal_cannot_carry_a_number`: packing a mark other than 0 beside a finite number raises `FormatError`;
  C++ returns 0. Unpacking such bytes raises.
- `test_damaged_messages_are_refused_never_misread`: every truncation of `five_good`, a wrong magic, version 2, a count of
  0 and of 6, a mark of 8: each `FormatError`; 10,000 random buffers (seed 1) raise nothing else.
- `test_a_dropped_message_costs_nothing`: 1000 samples, each message repeating the last 4: with every fifth message
  dropped, `Reader` gives 1000 samples in order, `lost == 0`. With 5 in a row dropped, `lost == 1`.
- `test_a_new_run_number_starts_over`: pulse 900 then, in a new run, pulse 3: the sample is given and `restarts == 1`.
- `live_test.cpp`: the same refusals; `pack` allocates nothing (a counting `operator new`).

**Ask, `docs/asks/wl-xcon.md`:** adopt and then own the format; a reader that empties the queue each refresh, at most 32
samples, without allocating; read a mark per eye. Today's and the calibration block's reasons map so: blink → `blink`; P4
lost → `P4 lost`; P1 lost → `no P1`; pupil lost → `no pupil`; no image → `missing`; late and not believable → `other
loss`, until wl-xcon adds those two names. Later tasks add their parts to this one file.
**Docs:** `CLEANROOM.md`: nothing here comes from OpenIris's message.
**Commit:** `Fix the live sample byte by byte, with golden files both sides test`

### Task 2: Simulated eyes, and the lamp's reach (§10 item 2)

**Files:** create `cameras/example.toml`, `wl_xeyes/cameras.py`, `simeyes.py`, `simmotion.py`, `reach.py`,
`tools/mutate.py` and `tools/mutation_gate.py` (wl-xcon's at `a5f1b819`, only the package's name changed); tests
`tests/test_cameras.py`, `test_simeyes.py`, `test_simmotion.py`, `test_reach.py`. Modify `pyproject.toml` (numpy),
`ci.yml` (the mutation gate in the full check only), `docs/dependencies.md`, `wl.yaml`.

**Sources:** the spike's §5 and §7b.8 (not §7b.1-7b.2) and its `synth.py`, which is clean-room code and may be reused; the design's §3.2.

**Interfaces, produces:**
- `cameras.Camera(name, width_px, height_px, pixel_um, um_per_px, rate_hz, exposure_ms, bits, read_noise_e, well_e, dn_per_e,
  qe_850, camera_below_deg, lamp_below_deg)`, frozen; `cameras.load(path) -> Camera`. `example.toml`: 800, 620, 9, 30.0, 1000,
  0.95, 8, 4.7, 19557, 0.1, 0.20, 35, 25, and a first line saying it is an example and not a choice.
- `simeyes.Eye(gain_mm_per_deg=0.144, p4_mm_per_deg=0.235, pupil_mm_per_deg=0.180, p1_over_p4=80.0, p4_sigma_um=32.0, p1_sigma_um=40.0, pupil_level_e=380.0, ...)`,
  a person's eye as the spike has it, its dark pupil bright enough to give 20 electrons of noise a pixel (ASSUMED); `Eye.macaque()` scales the three movements by 0.85 (ASSUMED there).
- `simeyes.State(az_deg, el_deg, pupil_mm, lid_upper_mm, lid_lower_mm, p4_extra_um=(0.0, 0.0), p4_snr=45.0)`.
- `simeyes.Truth(p1, p4, pupil, pupil_mm, lid_upper_mm, lid_lower_mm, p1_visible, p4_visible, blinking)`, positions in px.
- `simeyes.render(camera, eye, state, rng, extras=()) -> tuple[np.ndarray, Truth]`, a `uint8` image of `(height, width)`.
  `extras` from `LidGlint`, `Tear`, `ModelEyeSpot`, `Lashes`.
- **`p4_snr` is one thing everywhere: P4's brightest pixel above its background, over the noise of one pixel in the dark pupil.**
- `simmotion.trace(seconds, rate_hz, rng, saccades=True, blinks=True, jitter=True) -> list[State]`.
- `reach.Screen(half_width_deg=30.0, half_height_deg=17.0)`; `reach.share(screen, edge_deg) -> float`;
  `reach.to_side(up_deg, edge_deg) -> float | None`; `reach.traced(eye, screen, pupil_mm) -> Reach`, a ray trace through the
  four surfaces of a published schematic eye (its paper named in `CLEANROOM.md`), giving where P1 and P4 are seen.

**Tests**
- `test_a_spot_is_exact_between_pixels`: a noiseless spot at 25 sub-pixel positions: its center of mass within 1e-3 px of truth.
- `test_one_degree_moves_the_signal_as_the_model_says`: P1 − P4 changes by 4.80 px for 1° across and 3.93 px for 1° up, each ±0.02, from straight ahead.
- `test_looking_right_and_up_moves_p1_minus_p4_the_documented_way`: the signs are written out in the test, y down.
- `test_noise_is_the_cameras`: over 1000 dark images the pixel SD is within 2% of the read noise plus rounding; on a flat field the variance grows by 1 electron per electron, ±3%.
- `test_p4s_brightness_is_what_was_asked`: at `p4_snr` 24, 45 and 90, measured on the image as defined, ±3% over 500 images.
- `test_jitter_is_p4s_alone_and_in_its_band`: over 60 s, 1.2-1.8 µm RMS per axis between 30 and 180 Hz, peak between 60 and 80 Hz, under 5% of its power outside; P1's has none.
- `test_blinks_come_as_often_and_last_as_long_as_the_spikes`: 6.6 a minute ±15% over 60 min; pupil fully covered for 38 ms median ±20%, never over 110 ms.
- `test_a_half_closed_lid_covers_the_pupil_from_above`; `test_p1_is_gone_past_the_corneas_edge`.
- `test_the_same_seed_gives_the_same_images`, by SHA-256 of ten images.
- `test_the_simple_reach_is_the_designs`: the angle from the cornea's center is 30.0° looking straight ahead and 47.0° looking 17° up (±0.1); at 45° (safe) the reach to each side is 35° at eye level, 21° looking 10° up and `None` at 17° up; at 49° (the edge) 40°, 29° and 14°, each ±1. Shares of the screen: 0.83 and 0.94, each ±0.02.
- `test_the_traced_reach_is_reported_beside_the_simple_one`: no number is known beforehand; the two are written to `docs/measurements/simulation/<date>-lamp-reach.md`, labeled a simulation. **If the traced safe share is under 0.75, stop: the design promised the PI about 0.83, and he should hear it.**

**Commit:** `Draw simulated eyes with known truth, and trace how far the one lamp reaches`

### Task 3: The finder, and good or not good (§4.3, §4.4, §10 item 3)

**Files:** create `wl_xeyes/finder.py`, `validity.py`, `fitbound.py`, `include/xeyes/finder.hpp`, `validity.hpp`,
`src/finder.cpp`, `validity.cpp`, `xeyes_find.cpp`, `tools/measure_find.py`; tests `tests/test_fitbound.py`,
`test_finder.py`, `test_validity.py`, `test_agreement.py`, `tests/cpp/finder_test.cpp`.

**Must not open:** the three files in Global Constraints. The method is the design's §4.3 and `CLEANROOM.md`'s table.

**Interfaces, consumes:** Task 2. **Produces:**
- `finder.Settings`, distances in mm at the eye: `shrink=4`, `p4_search_mm=0.30`, `p4_patch_mm=0.21`, `p1_reach_mm`,
  `p4_model=(a, b, c, d, e, f)` (P4's place as a linear function of P1 − pupil), `fit_steps=6`, `pupil_rays=64`.
- `finder.Found(pupil, axes_px, angle_rad, rays_used, p1, p1_height, p1_sigma_px, p1_misfit, p4, p4_height, p4_sigma_px, p4_misfit, noise_dn, lid_upper_mm, lid_lower_mm)`;
  anything not found is NaN. `finder.find(image, um_per_px, settings, previous: Found | None) -> Found`.
- `finder.learn_p4_model(found: list[Found]) -> tuple[float, ...]`.
- `validity.Limits`: `p4_min_snr=8.0`, `p4_edge_mm=0.15`, `p4_from_p1_mm=0.40`, `speed_mm_per_ms=0.12`, `lid_drop=0.30`, `lid_drop_ms=10.0`, `covered=0.25`.
- `validity.Judge(limits, rate_hz)`: `judge(found, um_per_px, pulse) -> live.EyeSample`. It holds what it needs between images.
- `validity.pad(marks, rate_hz, before_ms=50.0, after_ms=80.0)`: the file's blink marks, after the fact.
- `fitbound.bound(snr, sigma_px, half_px, noise_e=None) -> float`: the smallest SD, in px on one axis, any unbiased fit of height, width, place and tilted background can reach. `noise_e` is one dark pixel's noise in electrons, and adds the photon noise of P4 itself; `None` is equal noise on every pixel.
- C++ in `xeyes`: the same names; `class Finder { Finder(const Settings&, int w, int h, float um_per_px); Found find(std::span<const std::uint8_t>) noexcept; }`, all memory taken in the constructor.
- `xeyes-find --width W --height H --um-per-px U --settings FILE < images > rows.csv`: one image after another, one row each.

**Blink, starting rule [call]:** lid opening falls by `lid_drop` of its median over the last second within `lid_drop_ms`, or
the upper `covered` of the pupil's edge is lost while its sides are still seen. It ends when neither has held for 10 ms.

**Tests: the bound**
- `test_the_bound_is_the_known_one`: sigma 1.1, 7 × 7, SNR 24: 0.0373 ± 0.0005 px; SNR 48: half that, ±1%; sigma 2.0, 13 × 13, SNR 24: 0.0365 ± 0.0005.
- `test_photon_noise_counts`: sigma 1.1, 7 × 7, 20 electrons: 0.0454 at SNR 24, 0.0271 at 45, 0.0160 at 90, each ± 0.0005.

**Tests: the finder** (numpy and C++ alike, on `example.toml`)
- `test_p4_is_as_good_as_a_fit_can_be`: at SNR 24, 45 and 90, five sub-pixel positions, 2000 images each: mean error at most 0.005 px on each axis; SD at most 1.15 × `bound` at the images' own `noise_e`. This is the stage 0 gate's number. With 20 electrons of noise it is 0.052 px at 24 and 0.018 at 90. (A scratch fit of this form, with equal noise, came within 1.07 of the bound.)
- `test_no_steps_between_pixels`: a P4 moved by 0.1 px steps over 2 px, SNR 90, 2000 images a step: no step's mean off by more than 0.005 px.
- `test_p1_is_found_though_saturated`: mean error at most 0.01 px, SD at most 0.03 px.
- `test_the_pupil`: center within 0.15 px and long axis within 1% at 2, 3.4, 5 and 7 mm, gaze to ±20°, lids open; within 2% with a third of the edge covered.
- `test_lids`: within 0.15 mm where the lid crosses the pupil's vertical line; NaN where it is out of view.
- `test_lost_then_found`: 100 images with the eye jumped 15° each time: found again on the next image, every time.
- `test_a_glint_is_not_p1`: 5000 images with lid glints and tears: the wrong spot taken for a **good** P1 in at most 5.
- `test_the_model_eyes_extra_spot_is_not_p4`: 2000 images: never.

**Tests: good or not good**
- `test_each_reason_has_its_case`: one image for each mark 1-4 and 6; the right mark, NaN beside it, and the other signal untouched where it should be.
- `test_the_limits_are_in_mm`: the same scene at 23, 30 and 34 µm per pixel gives the same marks.
- `test_a_fast_saccade_is_believed`: 20° at a 900°/s peak, a macaque's eye (0.11 mm/ms): no image marked "not believable". A 1 mm jump in 1 ms is.
- `test_blinks_are_marked`: 200 simulated blinks, full and half: at least 198 marked; in at most 1% of images with the pupil's center covered is either signal good; at most 1 false blink in 10 minutes. The numbers of §8's fourth test, on simulated eyes only.
- `test_a_blink_is_marked_by_the_time_the_lid_reaches_the_pupil`: never more than 10 ms after.
- `test_pads_are_the_files_only`: `pad` marks 50 ms before and 80 ms after at 500 and at 1000/s; `judge` never reaches back.
- `test_a_dim_p4_is_lost_not_guessed`: SNR 4: marked P4 lost in at least 99% of 2000 images, and coarse still good.

**Tests: agreement**
- `test_cpp_agrees_with_the_judge`: 3000 images from a 60 s trace with everything in it: the same mark on every one; positions within 0.002 px; axes and lids within 0.5%.
- `finder_test.cpp`: `find` allocates nothing; a black, a white and a noise-only image each return, all NaN, with the sanitizers on.

**Measure:** `tools/measure_find.py`, 100,000 images, development machine: `docs/measurements/dev-mac/<date>-find.md`, beside its TARGET and labeled.
**Docs:** `CLEANROOM.md`, a line for each choice made here.
**Commit:** `Find pupil, P1 and P4 in one image, and say when not to believe it`

### Task 4: One camera interface: simulated, played, pushed (§4.1, §10 item 4)

**Files:** create `include/xeyes/camera.hpp`, `src/camera_sim.cpp`, `camera_file.cpp`, `camera_push.cpp`, `src/toml_camera.cpp`,
`docs/contracts/raw-video.md`, `wl_xeyes/rawvideo.py`, `tests/golden/raw-v1/`; tests `tests/cpp/camera_test.cpp`,
`tests/test_rawvideo.py`. toml++ in `CMakeLists.txt`, `wl.yaml`, `docs/dependencies.md` (MIT, read 2026-12-12).

**One image's record**, the same on disk and pushed: 48 bytes, then `width × height` bytes.

| Offset | Type | Meaning |
|---|---|---|
| 0 | 4 bytes | `XIMG` |
| 4 | u16 | version, 1 |
| 6, 7 | 2 × u8 | eye, 0 left 1 right; barcode line, 0, 1, or 2 unknown |
| 8, 16 | 2 × u64 | the camera's frame number; pulse count |
| 24 | i64 | the camera's time at the start of exposure, ns, its own clock |
| 32 | u32 | exposure, ns |
| 36, 38 | 2 × u16 | width, height |
| 40 | i64 | this PC's monotonic time at arrival, ns; 0 not known |

**Interfaces, produces:**
- `xeyes::CameraFacts{name, width, height, um_per_px, rate_hz, ...}`, from the toml file;
  `xeyes::Image{std::span<const std::uint8_t> pixels; ImageHeader header;}`, valid until the next `next`.
- `class Camera { facts() const; open(); set(name, value) -> bool; arm(); next(std::chrono::nanoseconds wait) -> std::variant<Image, Waited, Lost, Ended>; stop(); }`. It knows nothing about eyes.
- `SimCamera(facts, images, rate_hz, Faults{drop_every, late_every, late_ms, die_at, freeze_at, rng_seed})`: loops over images drawn beforehand, on a real or a given clock.
- `FileCamera(path, paced: bool, facts)`; `PushCamera(unix_socket_path, facts)`, which answers each image once it has been used, so the sender stays in step.
  (*As built:* both are given their `CameraFacts`, for a record does not carry µm per pixel and nothing may stand in for it.)
- `rawvideo.write(path, records)`, `rawvideo.read(path) -> Iterator[Record]`.

**Tests**
- `test_the_golden_video_reads_in_both_languages`: 3 images of 64 × 48, byte for byte both ways.
- `every_back_end_keeps_the_interface`: one parametrized suite over all three: order, frame numbers, end, stop twice, `next` after stop.
- `the_simulated_camera_keeps_its_rate`: on a given clock, image *k* is ready at *k* × 1,000,000 ns, at 1000/s; 2,000,000 at 500.
- `faults_come_when_asked`: `drop_every=100` over 10,000 gives 9,900 images, and the missing numbers are the asked ones.
- `a_cut_file_ends_cleanly`: cut at every byte of the last record: the whole images come, then `Ended` with "cut short".
- `nothing_is_allocated_after_arm`; `a_missing_number_in_the_toml_is_an_error_that_names_it`.

**Commit:** `Put every camera behind one interface, with a simulated one, a file and a push`

### Task 5: The first full simulated session, read by wl-xcon (§9 stage 0)

**Files:** create `include/xeyes/pair.hpp`, `send.hpp`, `src/pair.cpp`, `send.cpp`, `xeyes_track.cpp`, `wl_xeyes/bridge.py`,
`xconsim.py`; tests `tests/cpp/pair_test.cpp`, `no_alloc_test.cpp`, `tests/test_bridge.py`, `test_session.py`,
`tests/conftest.py` (finds a wl-xcon checkout beside or inside this one, or where `WLXE_XCON` points; missing is a skip, or
a failure with `WLXE_REQUIRE_XCON=1`). Modify `ci.yml`: the push's one job checks out wl-xcon and sets it.

**Interfaces, consumes:** all of Tasks 1-4; wl-xcon's `simeye.Eye`, `eye.UdpSource(host, port, timeout)`, `simulate.simulate`,
`calibration.fit_eye` as they are on its `main`. **Produces:**
- `Pair(wait = 500'000 ns)`: `offer(eye, pulse, mid_ns, EyeSample) -> std::optional<Sample>`, `tick(now) -> std::optional<Sample>`.
  An eye not there in time is marked "late" (its image exists) or "no image". Its later measurement goes to the file only.
  (*As built:* `offer` also takes the time it was ready and the barcode; `arrived`, `gone`, `due`, `holds` and `late` are new.)
- `Sender(address, repeat = 4)`: `send(const Sample&, sent_ns)`, never blocks; a full socket is counted.
  (*As built:* it is also given the header every message starts with; `new_run(run)` when the pulse count starts over.)
- `xeyes-track --left CAM --right CAM --settings FILE --to HOST:PORT [--clock real|stepped]`, where CAM is `sim:FILE`,
  `file:PATH` or `push:SOCKET`. Until Task 7, times are this PC's and flag bit 1 is 0.
  (*As built:* the path itself is the library's `Tracker(left, right, sender, run, options)`, `include/xeyes/track.hpp`, and the
  settings file is read by `load_setup`, `setup.hpp`. `--clock stepped` runs in step: the next image is asked for once the last one's sample is sent.)
- `bridge.Bridge(listen, answer)`: takes our messages, and answers wl-xcon's poll with the newest sample in the message its
  `eye.parse` reads. P1 and P4 = P1 − fine and the pupil = P1 + coarse, in px; a lost eye's numbers NaN; and the calibration
  block's per-eye `"Validity"` object. Both forms of `eye.parse` read it: today's, which loses the whole sample when one eye
  is lost, and the block's, which loses that eye alone. A test tool: nothing in `src/` knows it exists.
- `xconsim.ImagedEye(camera, seed, **simeye_settings)`, a `simeye.Eye` whose `poll(at)` draws both eyes' images where it
  looks, pushes them, and returns what `UdpSource` then reads. `xconsim.calibrate(eye) -> Mapping`: nine dots, wl-xcon's own fit.
  wl-xcon's simulated world reads the constant `simeye.MAPPING`; the harness puts this map in its place for the run, and puts it back.
  (*As built:* `ImagedEye` is also given `program=`, where `xeyes-track` is; `through(mapping)` is that change of map, and `play` runs a session.)

**Tests**
- `test_looking_right_and_up_reads_right_and_up`: at (5°, 3°), through images, program, bridge and wl-xcon's map: within 0.1° of it, signs included.
- **`test_a_whole_session_through_images`:** 20 trials of wl-xcon's visual-search reference task through `simulate.simulate`, seed 7, beside the same seed on wl-xcon's own simulated eye: the same outcome in at least 19, no hang, and the median distance between the gaze wl-xcon reads and the truth under 0.1°. On a push, five trials, all the same; 20 in the full check.
- `test_a_blink_in_a_fixation_is_lost_signal_not_a_jump`: a blink in the hold: wl-xcon reads no position more than 1° from the dot on any frame of it.
- `test_one_eye_lost`: on wl-xcon's `main` the sample is lost whole; on a checkout that has `eye.lost`, the other eye's stays.
- `test_the_bridge_is_a_test_tool`: nothing under `src/` or `include/` names it.
- `pair_test.cpp`: `both_in_time`; `a_late_eye_is_marked_late_after_500_us` (at 499,999 ns nothing, at 500,000 the sample); `a_late_eye_is_never_paired_with_another_pulse`; `a_gap_is_counted`, pulses 10 then 14 gives 3; `pulses_never_go_back`.
- `no_alloc_test.cpp`: 10,000 images through `sim:`, from the first image on: 0 allocations in the path's threads.
- `test_the_newest_image_first`: with the finder held for 5 images, the next sample is the newest image's, and 4 are counted late.

**Docs:** `CHECKPOINT.md`, with how to run it. `CLEANROOM.md`: who built the bridge, and from what.
**Commit:** `Run wl-xcon's simulated session through images, finder and cable`

---

# Phase B: a whole tracker, still without hardware

### Task 6: The files under `xeyes/` (§5, §10 item 5)

**Files:** create `include/xeyes/record.hpp`, `src/record.cpp`, `wl_xeyes/files.py`, `docs/contracts/xeyes-files.md`,
`tests/golden/files-v1/` (a 2-second session), `docs/asks/wl-xpreproc.md`; tests `tests/cpp/record_test.cpp`,
`tests/test_files.py`. Modify `wl.yaml` (`publishes: xeyes-files`). nlohmann/json joins the dependencies (MIT).

**The contract holds:** for `live.bin`, one fixed row an image pulse: pulse; each camera's frame number and time; this PC's
lab time and its error; barcode state; per eye all of the sample, plus P4, pupil center, axes, angle, heights, widths and
misfits; **the live mark and the refused number**; and the padded blink mark as a column of its own. `live.json` names every
column, its type, offset, unit and clock, the camera facts, settings and versions. The other files are as §5 has them.

**Interfaces, produces:** `Recorder(folder, camera facts, Mode{full, condensed}, limits)`: `sample(...)`, `image(...)`,
`setting(...)`, `event(...)`, `close()`, each handing over to a writer thread and never waiting; a full queue is counted and
logged. `files.open(folder) -> Session` with `rows` (a numpy record array), `settings`, `events`, `patches(row)`,
`video(eye) -> Iterator[Record]`, `check() -> list[str]`.
(*As built:* `Recorder(places, setup, keep, limits)`, for there are two places: the session's `xeyes/` folder, and the storage
root's name, where it is, and a path under it, with no default. The path says in order what it knows of each pulse: `image`,
`came`, `measured`, `sample`. `condense`, `stop_video` and `stop_patches` are new, and `wait`, `counts`, `trouble` and `behind`.
`Tracker` has it as `Options::recorder`, `xeyes-track` as `--record`. `files.open(folder, storage)` is told where the root is. With Task 7's clocks a word also carries how often the pulse count
started over, beside the run; `exchange` keeps the rig's answers, and `Session.promised` says which rows' times hold.)

**Tests**
- `test_every_image_has_its_row`: 10 s at 1000/s with drops, late eyes and one dead camera for 2 s: 10,000 rows, pulses 0-9999, each missing image marked so.
- `test_the_file_says_what_was_sent`: every sent sample is in `live.bin`, bit for bit; late eyes' found values are there and marked late.
- `test_a_refused_number_is_kept_and_marked`; `test_the_json_describes_every_byte`: a reader built from `live.json` alone gives the same columns.
- `test_patches_refit_to_the_same_place`: P4 refitted from `patches.bin` within 0.002 px of the row's.
- `test_condensed_keeps_what_it_should`: in 10 minutes with 30 blinks and 5 lost stretches: the first and last 2 minutes, and each event with 0.5 s on both sides; nothing else.
- `test_full_may_become_condensed_and_not_back`; `test_minute_files`: one minute each, first and last frame, checksum; no image in two or in none.
- `test_a_killed_program_leaves_a_readable_session`: killed at 20 random moments: every whole row reads, and `check` names what is cut.
- `test_a_closed_session_is_never_changed`: opening to write again raises.

**Read first:** `docs/asks/wl-xpreproc.md`, its answers of 2026-12-12. They settle the folder's name and the blink pads (theirs), and say what the golden session must hold.

**Ask, `docs/asks/wl-xpreproc.md`:** agree the rows, the folder's name and version 1 **before it is frozen** (they asked to see
the row first); build the reader against the golden session; take pupil − P1 as a second raw definition; state sample-count
rules in ms (XY-014); read the file's blink pads, or their own, but not both; the voltage copy comes last, so barcode and lab
time are the two ways to place the file. **This task is done without their answer; `version` stays 0 until it comes.**
**Commit:** `Record every image's measurement, the video, and why each was refused`

### Task 7: One time for two PCs, and sending for real (§5, §10 item 6)

**Files:** create `include/xeyes/clock.hpp`, `src/clock.cpp`, `docs/contracts/time-messages.md`, `wl_xeyes/timepeer.py` (a
stand-in for the rig), `tools/measure_path.py`, `measure_clock.py`, `measure_transport.py`; tests `tests/cpp/clock_test.cpp`,
`tests/test_timepeer.py`. Add to `docs/asks/wl-xcon.md` (answer time messages) and `docs/asks/wl-stack.md` (lab time on this PC).

**A time message**, UDP, 32 bytes: `XETM`, u32 sequence, i64 sent (ours), i64 received (theirs), i64 answered (theirs).

**Interfaces, produces:** `ClockPair(keep_s = 10, best = 0.1)`: `offer(t0, t1, t2, t3)`, `rig_time(ns) -> {ns, error_ns, trusted}`:
offset and rate from the quickest tenth of the exchanges in the last 10 s; the error never less than half the quickest
round trip. `CameraClock`: camera time to this PC's, from the quickest arrivals. The middle of the exposure is its start plus
half its length.
(*As built:* the stated error is what one exchange of the last second proves, not the quickest of 10 s, which could be older than a step.
`TimeAsker` and `RigClock` ask, `Onward` keeps times from running backward. **An image's way from the camera to memory cannot be found from
arrivals**: the camera file states it, `image_delay_ms`, and without it samples stay at arrival time. `xeyes-track` takes `--time HOST:PORT`.)

**Tests**, on a simulated cable
- `the_offset_is_found`: offset 3.7 s, rates 40 parts per million apart, delays 50-300 µs with one in a hundred at 5 ms: after 5 s the true offset is inside the stated error, always, over 10 minutes.
- `one_way_slower_is_inside_the_error`; `no_answer_means_not_trusted`: silent for 2 s: flag bit 1 goes to 0, the error grows, samples still go.
- `the_rigs_clock_stepping_is_seen`: 10 ms: trusted is off within 1 s and back with the new offset within 5.
- `the_middle_of_the_exposure`: start 1,000,000 ns, 950,000 long: 1,475,000.
- `test_lost_and_swapped_messages`: 10% lost, 5% out of order: Task 1's `Reader` gives each sample once, in order.

(*As built:* after a step the samples of the next 0.1 s, until an answer shows it, are still marked trusted: nothing on this PC could know.)

**Waits:** the two-PC records need two Linux PCs and a cable. Until then the records are loopback on one machine, and say so.
**Commit:** `Give every sample the rig's time, and its error`

### Task 8: Writing at full rate; compress, copy, check, and only then remove (§3.5, §10 item 7)

**Files:** create `include/xeyes/copy.hpp`, `src/copy.cpp`, `src/xeyes_copy.cpp`, `tools/measure_write.py`, `measure_copy.py`,
`try_compress.py`; tests `tests/cpp/copy_test.cpp`, `tests/test_copy.py`. zstd joins the dependencies under its BSD license,
**if** `try_compress.py`, on simulated images, shows nothing better; what it showed goes in `docs/dependencies.md`.

**Interfaces, produces:** `xeyes-copy --from FOLDER --to FOLDER [--keep]`: for each minute file: compress without loss, copy
under a temporary name, read back **from the destination**, unpack, compare with the sum written at recording, rename, and
only then remove the original. `Space{hours_left(mode), state}` for the recorder: warn before the start and at 1 h; at 10
minutes full becomes condensed, logged; then video stops, patches next, measurements never.

**Tests**
- `test_a_round_trip_is_bit_for_bit`; `test_a_copy_damaged_on_the_way_is_caught`: one bit changed at the destination: the original stays, an event says so, the next try works.
- `test_nothing_is_removed_before_its_copy_is_checked`: killed at each step of the sequence in turn: at every one, a good original or a checked copy exists.
- `test_no_destination_keeps_everything`; `test_never_during_a_session`: with a session open it refuses.
- `test_the_disk_filling`: on a small disk image: each change at its threshold, in order; `live.bin` goes on to the last.
- `test_full_rate_for_one_minute`: on a push, a tenth of the rate for 10 s; in the full check, what the runner's disk allows. None lost, or the count is true.

**Waits:** 8 h at 0.99 GB/s needs a Linux PC with two fast drives (the question below). The real NAS comes later (XY-016).
**Commit:** `Compress, copy and check each recording before its original goes`

### Task 9: Joining fine and coarse, and the fast saccade rule (§4.5, §10 item 8)

These rules run in wl-xcon, which holds the maps. Here: the contract, a small reference in Python, golden traces, the ask.

**Files:** create `docs/contracts/joining.md`, `wl_xeyes/join.py`, `tools/try_joining.py`, `tests/golden/join-v1/`; tests
`tests/test_join.py`. Add to `docs/asks/wl-xcon.md`.

**Interfaces, produces**, all in degrees, after the maps:
- `join.Joiner(keep_s=0.5, back_s=0.050)`: `step(t, fine | None, coarse | None) -> (x, y, "fine" | "coarse" | None)`.
- `join.Fast(speed_deg_s=60.0, samples=3)`: `step(t, x, y) -> float | None`, the time it fired. `join.Crossed(line, samples=2)`.
- `tools/try_joining.py`: coarse's error as the pupil changes size, false starts an hour by threshold.

**Tests**
- `test_no_jump_when_p4_goes`: coarse off by (1.5, −0.8)°: the first coarse sample after the loss is within 0.05° of the last fine one.
- `test_back_to_fine_after_50_ms_of_good`: at 49 ms still coarse, at 50 fine; a 20 ms flicker never switches; the same at 500 and 1000/s.
- `test_fine_never_seen_means_no_shift`: coarse is given unshifted, and said to be so.
- `test_the_fast_rule_fires`: a smooth 10° saccade of 45 ms without noise: 7 to 8.5 ms after it begins at 1000/s, 9.5 to 11.5 at 500.
- `test_the_fast_rule_is_quiet_in_fixation`: 10 minutes at 1000/s with noise of 0.0065° and Task 2's jitter: no false start. At four times the noise they are counted, not hidden.
- `test_a_lost_sample_restarts_the_count`; `test_crossing_needs_two_past_the_line`.
- `test_the_golden_traces`: each trace's answers are the reference's own.

**Ask:** build both rules; set the sure rule's sample counts again with wl-xpreproc; score always by the sure rule; holds use fine only.
**The 50 ms wait before scoring is welfare item 3** (§7): wl-xcon builds it, and the PI reviews it before any animal.
**Commit:** `Pin how fine and coarse gaze join, and when a saccade has started`

### Task 10: Control, pictures, suggested settings, and the console's mock-ups (§4.5, §5, §6, §10 item 9)

**Files:** create `include/xeyes/control.hpp`, `preview.hpp`, `suggest.hpp` and their sources, `docs/contracts/control.md`,
`tests/golden/control-v1/`, `docs/mockups/*.html`; tests `tests/test_control.py`, `tests/cpp/preview_test.cpp`, `suggest_test.cpp`.

**Interfaces, produces:** request and reply over ZeroMQ in msgpack, `{"v": 1, "id": int, "do": str, ...}` →
`{"v": 1, "id": int, "ok": bool, "why": str, ...}`. `do` is one of `facts, open, close, speed, lamp, video, suggest, accept, set,
automatic, apply, check, move, state`. `Preview`: 5 a second an eye, shrunk, from a copy, the found points as numbers; one eye
full size on request. `Suggest`: from 5 s of images, the settings, each with its reason in words.

**Tests**
- `test_every_command_has_a_golden_pair`; `test_an_unknown_or_bad_request_gets_a_reason_never_silence`.
- `test_a_setting_waits_for_the_trial_boundary`: set at pulse 500, `apply` at 900: samples up to 900 carry the old settings number, 901 on the new; one row in `settings.jsonl` with old, new, time and who.
- `test_automatic_acts_only_at_a_boundary`; `test_a_setting_outside_its_limits_is_refused_and_named`.
- **`test_a_lamp_level_above_the_cap_does_not_exist`**: the levels offered are a fixed list, and anything else is refused. `move` is refused while recording, and without a person's confirmation; with no motors built, `"no motors"`.
- `test_suggested_settings_find_the_eye`: ten simulated eyes, pupils 2-7 mm, P4 at SNR 20-90: after accepting, at least 98% of open-eye images are good.
- `pictures_never_slow_the_path`: with a reader that has stopped, no sample is late and pictures are dropped.

**Mock-ups:** static pages of §6's five places, in the lab's colors, with simulated eyes in them. No overlapping or cut text
at 1280 and 1920 wide, checked by a browser test. **They go to the PI; the pages are then wl-xcon's to build** (`docs/asks/wl-xcon.md`).
**Commit:** `Answer the console: control, pictures, suggested settings, and mock-ups of its pages`

### Task 11: When something fails (§7, §10 item 10)

**Files:** create `src/xeyes_run.cpp`, `docs/contracts/faults.md`; tests `tests/test_faults.py`. Add to `docs/asks/wl-xcon.md`.

**Interfaces, produces:** `xeyes-run`: starts `xeyes-track`, watches it, restarts it, at most 3 times in 10 minutes, then stays
down and says why. `state` (Task 10) gains `running | restarting | stopped`, the reason and the count. After a restart the
session goes on in the same folder, in new files numbered on, with a new run number. `docs/contracts/faults.md` says what
wl-xcon sees in each case, and what it does: pause between trials, carry on, check drift at the next central fixation.

**Tests**, each on the running program
- `test_one_fault_each`, over §7's table as far as it needs no hardware: killed; frozen; one camera dead; both; link cut and back; disk full; a bad setting; images dropped; lamp dim (P1 at half its brightness warns, and nothing turns it up); cameras out of step (flag bit 0 off, each eye still good). Each names the event, what is sent meanwhile, and what is true after.
- `test_a_frozen_program_is_restarted`: no sample for 1 s.
- `test_the_fourth_stop_in_ten_minutes_stays_down`; `test_a_restart_never_reopens_a_closed_file`.
- `test_wl_xcon_loses_the_signal_and_gets_it_back`: Task 5's session with a kill in trial 3: wl-xcon's own lost-signal rule ends that trial; trials after the restart score; no position is ever given from the gap.

**The pause and restart are welfare item 1** (§7). wl-xcon builds the pause. The PI reviews both halves, as built, before any animal.
**Commit:** `Restart after a fault without losing a file or inventing a position`

### Task 12: The same finder later, and `compare` (§4.1, §8, §10 item 11)

**Files:** create `src/xeyes_retrack.cpp`, `wl_xeyes/compare.py`; tests `tests/test_retrack.py`, `test_compare.py`.

**Interfaces, produces:** `xeyes-retrack SESSION [--settings FILE]`, from video where it was kept and from patches elsewhere, into
`improved/<n>/` with version, settings and input. `compare.read_table(path) -> Trace`, a plain CSV both programs' results
are brought to (columns in its docstring; **whoever runs OpenIris makes that file, outside this repository**).
`compare.report(ours, theirs, hand_labels, dots) -> Report`, the four tests with §8's numbers, as a page and as JSON.

**Tests**
- `test_a_re_read_with_the_same_settings_gives_the_same_numbers`: from video, bit for bit; from patches, P1 and P4 within 0.002 px.
- `test_the_live_file_is_never_touched`, by checksum; `test_each_re_read_gets_its_own_number`.
- `test_each_of_the_four_passes_and_fails`: simulated pairs either side of each limit: noise above 200 Hz equal and 5% worse; offsets of 0.9′ and 1.1′; scale 0.9% and 1.1% off; usable 0.1 points under; 198 and 197 of 200 blinks; 1.0% and 1.1% of samples in blinks called good; 1 and 2 false blinks in 10 minutes.
- `test_noise_is_compared_at_the_same_bandwidth`: the same trace at 1000 and 500/s gives figures within 3%.
- `test_too_little_data_is_said_not_passed`: fewer than 200 blinks, or 3 sessions, gives "not enough".

**Commit:** `Re-read a session with the same finder, and report the four pass tests`

### Task 13: The stage 0 gate

**Files:** create `tools/stage0.py`, `docs/measurements/simulation/<date>-stage-0.md`.

`tools/stage0.py` runs §9's stage 0 row and writes the record, each line pass, fail or **waiting**, never blank:
1. a whole session through images (Task 5, 20 trials) at 500 and at 1000/s;
2. the finder at SNR 24, 45 and 90 beside the best possible fit (Task 3);
3. every fault of Task 11;
4. 8 h at full rate on a lab Linux PC (Task 8): waiting until there is one;
5. a file compressed, copied, checked and restored bit for bit (Task 8);
6. the two-PC records (Task 7): waiting until there are two.

Then the full check, the whole-build review, and the merge ask. Deferred findings go to `docs/backlog.md`.
**Commit:** `Run the stage 0 gate and record what still waits`

---

## A question for the PI

**Two tests need lab PCs that this plan cannot assume. Which may we use, and when?** One is 8 hours of writing at full speed
(about 1 GB every second), which needs a Linux PC with two fast drives of about 15 TB each, or 8 TB each if the test may
overwrite its own files. The other is the delay and clock test between two PCs, which needs any two Linux PCs joined by a cable.
1. **Use PCs the lab has now:** run the two-PC test on them, and the writing test for as long as their drives allow, over and
   over. Then repeat both on the tracker PC when it comes. **(Recommended: the delays of sending and the clock are found out
   early, and only the last 8-hour run waits.)**
2. **Wait for the tracker PC.** Nothing else stops, but a Linux or drive problem would surface late.
3. **Buy the tracker PC first.** The design's order list says nothing needs to come before it.

Tasks 1-6 and 9-12 do not depend on the answer.

## After this plan

The bench (stage 1) needs its own plan once there is a camera to borrow or buy: the first camera back end, the lamp and its
cap, the eye box, the slide. Nothing in this plan orders or chooses anything.
