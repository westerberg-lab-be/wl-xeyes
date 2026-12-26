# What wl-xgaze asks of wl-xsavefile, and what it answered

**wl-xsavefile was called wl-xpreproc until December 2026.** This file keeps its old name, because the frozen contract of version 1 and
the dated documents point to it.

Asked and answered 2026-12-12, on the design's §4.4 and §5. Nothing is built or scheduled there; its
side starts with the PI's go-ahead when the plan's Task 6 comes. **Task 6's builder reads this first.**

## Settled
1. **The folder's name is `xeyes`.** It counts as an acquisition system there, because it carries the
   barcode, so it needs its own `DONE` marker. **Until their reader is merged, no real session may name
   `xeyes` in a manifest or a DONE:** it would be refused as unknown.
2. **wl-xsavefile applies its own blink pads.** Its 50 and 80 ms were measured from the frame where the
   pupil is lost; our blink starts earlier, when the lid begins to close, so the pads must be measured
   again on our recordings, perhaps separately for pupil − P1. **The file holds the blink mark without
   pads**, with each eye's reason on every sample. A padded mark, if written, is a column of its own.
   The mark sent live and any later, exact mark are two columns if they can differ.
3. **`live.json` says of the barcode** which bit it is, its polarity, and when in the exposure it is read.
4. Its archive treats every `*.bin` as a SpikeGLX file today and refuses a session holding `live.bin`.
   It fixes that with the reader.
5. Its rules that count samples are checked one by one for 1000/s, not only rescaled.

## Open, for Task 6
1. **Full video cannot pass through its ingest**, which reads every file DONE lists again, or its archive,
   which copies every file in the session's folder. So `video/` and `patches.bin` live outside that
   folder, or are listed by path, size and checksum. **The PI's decision, with the NAS plan.**
2. **Nothing DONE lists may change afterward.** Compressing the minute files and adding `improved/<n>/`
   both would. Either DONE waits for the compression, or those files are not under it.
   Our proposal, which wl-xsavefile accepts: `xeyes/` holds the measurements, closed and marked DONE when
   the session ends. Video, patches and `improved/` live **outside the whole session folder**, since its
   archive copies every file under that folder, listed or not: a separate tree keyed by the same session
   id. `xeyes/` says where they are, as a path relative to a named storage root, never a machine's path.
   Their checksums stay with them, as they are not final when DONE is written.

## The golden session it needs
At 1000/s and at 500/s. In each eye: one blink, one loss of P4 alone, one dropped frame, one late sample.

## Version 1, frozen (2026-12-21, XY-087)

**`xeyes-files` is version 1 from 2026-12-21, and frozen: any change to its bytes is version 2**, with goldens of its own
(`docs/contracts/xeyes-files.md`, its head). Every JSON file it names says `version` 1: `live.json` ("xeyes-files"), `storage.json`,
a video's description, `recordings.json`, `session_over.json`, `lamp_dim_band.*.json` and the lab storage's mark. Your `READ_VERSIONS`
of `{1}` reads it; nothing was ever written as version 0 outside our tests. Your question (b) is answered below, and two of its answers
changed the files before the freeze: which trigger an image is, and two new events.

The goldens, in `tests/golden/`, made by `tools/make_golden_session.py` (simulated; not the same bytes each time it runs: recording ids, lab times and the patches kept differ, XY-088) and each read by
`wl_xgaze.files` in `tests/test_files.py` (`test_the_golden_*`):

| Golden | What it holds | For your case |
|---|---|---|
| `files-v1/1000/xeyes/1` | 2 s at 1000/s: in each eye one blink, one loss of P4 alone, one dropped image, one late image (on time by its camera's clock, late to arrive); video and patches cut short, as its events say | |
| `files-v1/500/xeyes/1` | the same at 500/s | |
| `files-v1/killed/xeyes/1`, `/2` | a program killed and started again: the first recording cut, the second whole, the gap between | |
| `deeper-v1/session` | 10-bit pixels, condensed video, copied to the lab's storage, with `recordings.json` and `DONE` | |
| `files-v1/pieces/xeyes/1`, `/2` | 500/s. Recording 1: two pieces of 2.2 s each (`restarts` 0 from pulse 5000, then 1 from pulse 0, 0.3 s later); row barcode 2 at 1300 to 1320 ms of the session, both eyes unknown for 10 ms, then the two eyes opposite for 10 ms. Recording 2, 6 s in: one piece of 2.2 s and wl-xcon's `session_over` (who: console). wl-sync's barcode runs the whole way, a code a second (0x5EED0000 + n) | `restarts`, `barcode_unknown`, `session_over`, `two_long_pieces` |
| `files-v1/absent/xeyes/1` | 500/s: 1 s, 11 s with no image from either camera (no rows, one `absent`: pulses 5500 to 10999), 1 s; a `camera_clock_set` in each eye at 11000, its clock learned again after the silence | `absent` |
| `files-v1/missed/xeyes/1`, `/2` | 500/s, no eye box (`box_pulse` 4294967295). Recording 1, 1.5 s: pulse 5200 missed by both cameras and 5400 by the left alone (each a row, `came` 0 in the eye that missed it, aligned after), with the right camera's clock 7 s ahead of the left's. Recording 2, 1 s: the right camera's clock set back 50 ms at pulse 5250, with its `camera_clock_set` | question (b) 1(a), 1(b), 2(i) |

The absent case is a session of its own because its pulse jumps inside one piece, and your test needs each of its pieces to hold
the pulse before the hole. Their video and patches are cut short too, as their own events say.

## Built since: what to look at, not yet sent

The plan's Task 6 is built (2026-12-12). The format is `docs/contracts/xeyes-files.md`, **version 0** then; version 1 since
2026-12-21 (above). Golden sessions: `tests/golden/files-v1/`, at 1000/s and 500/s, each with what you asked for in each eye;
`what.json` there says where. Their rows are whole. Video is cut to the first images and patches to the first half second, which
the sessions' own events say, so that they fit a repository.

**To agree:** the row (432 bytes), the folder's name `xeyes`, and version 1.

What differs from, or goes past, what you have seen:
1. **Two places**, as agreed: `xeyes/` holds `live.json`, `live.bin`, `events.jsonl`, `settings.jsonl`, `exchanges.bin`. Video and patches are under
   a named storage root. `live.json` gives its name and the path under it (`storage`). The two share a random `recording` id,
   for each session's storage to be recognized.
2. **`live.json` is written twice**, at opening with `closed: null` and at closing with each file's size and checksum. Nothing in
   `xeyes/` changes after that. **We write no DONE**; say who writes it and when, once your reader is there.
3. **Checksums are CRC-32**, not the BLAKE3 that your DONE holds: they are taken while images are being saved, and CRC-32 needs no
   further library. Whoever writes DONE computes its own.
4. **Two marks an eye and signal, not one.** `*_fine_mark` is what was sent live. `*_judged_fine_mark` is what the image said, also
   when it came too late to be sent: 5 and 0 is a good number that was late. A refused or late number is in `*_refused_fine_*` and never in
   `*_fine_*`. Whether you take up late ones is yours to choose.
5. **`*_blink_padded`** is a column of its own, with 50 and 80 ms as you had them, measured from our earlier start of a blink.
   **Use it or your own pads, not both.** The marks have none.
6. **`restarts` and `pulse` name a row**, not `run` and not the row's number. `restarts` rises when the pulse count starts over. A
   silence of both cameras of more than 10 s has no rows, only an event (`absent`). Everywhere else every pulse has its row. `run`,
   the number the samples carried, also changes in mid-count when the rig's clock turns out to be another.
7. `barcode` in `live.json` says which bit (`line_bit`), whether inverted, and when in the exposure it is read (`read_at`: `ns` and `error_ns`); null until a camera is chosen.
8. **`mid_ns` is the middle of the exposure on the rig's clock, and not every row's is promised.** Use it where `files.open(…).promised` is true:
   the rows trusted live, less the whole second before the trust ended or the run number changed. `docs/contracts/xeyes-files.md` has the rule in
   two steps, for a reader of your own. The golden sessions hold both: no rig for 0.1 s, trust from 0.5 s, and a clock that is set at 1.79 s.
9. **This PC's own times are beside the rig's** (`mid_pc_ns`, `sent_pc_ns`), and every exchange of times with the rig is in **`exchanges.bin`**,
   so a wrong clock can be repaired afterward. With `live.json`'s other files it belongs under DONE.
10. **`session` in `live.json` and `storage.json` is the session's id as wl-xcon gives it**, as you asked on 2026-12-12; `files.open(…, session="…")` refuses
   another's. Null only where a recording was started by hand without one. `settings.jsonl`'s lines also have the `number` that the rows' `settings`
   say from that pulse on.
11. **Each recording of a session has a folder of its own**, `xeyes/1/`, `xeyes/2/`, and the same numbers under the storage root, always, also when
   there is one. Agreed 2026-12-12, and built: the next part.

**Also asked, as before:** take pupil − P1 (`coarse`) as a second raw definition beside P1 − P4 (`fine`); state sample-count rules in
ms (XY-014); and plan on barcode and lab time to place the file, since the voltage copy comes last.

## Built since, by the plan's Task 8: what is on the lab's storage, not yet sent

1. **Nothing in `xeyes/` changes after the session**, as agreed: what packing and copying add is written on the storage side only.
2. **Video there is packed**: `video/left-0001.ximz` in place of `.ximg`, lossless, about half the size on simulated images. `docs/contracts/xeyes-files.md`,
   "Packed video", has the form (zstd frames, the mean picture of up to 32 images taken off); `wl_xgaze/packed.py` is 100 lines to copy, or
   `files.open(…)` reads both kinds alike. `patches.bin` is as it was.
3. **Read a recording there only when `storage.json` says `copied.whole` is true.** Until then some of it is still on the recording PC. A name ending
   in `.part` is never a copy.
4. **Each recording has a folder of its own**, numbered, in `xeyes/` and on the storage, also when there is only one. A recording whose
   program was killed keeps `closed: null`, and is copied and checked like the others.
5. **Checksums are of the unpacked bytes**, as they were taken while recording: `bytes` and `crc32` in each description, `closed` for `patches.bin`. Where a
   killed program left none, `sum_taken` says "when it was copied".

## Its answer of 2026-12-12, and what was built for it (the plan's Task 11), not yet sent

**Agreed there:** the row of 432 bytes; the name `xeyes`; `restarts` and `pulse` as a row's name within a recording; `promised`; CRC-32 in our files.

1. **A folder for each recording, always**: `xeyes/1/`, `xeyes/2/`, and the same numbers under `<storage root>/<under>/`, each complete with its own
   `live.json` or `storage.json`, which say `number`. `live.json`'s `storage.path` has the number in it. A killed recording keeps `closed: null` and is never
   touched again; the program that comes after it writes the next number. **A number may be missing, or its folder empty**: that program was
   stopped before it had begun.
2. **Reading several as one:** `files.recordings(…)` lists them, `files.whole(…)` joins them and names each gap: after which, before which, from when to when by
   the lab's clock, and whether the one before was closed. **A row of a session is named by `number`, `restarts` and `pulse`**: after a restart the pulses may be
   the same numbers again. Each recording's samples have another `run`.
3. **The lab clock's state** is the event `lab_clock`: synchronized, not synchronized or unknown, with `offset_ns`, `error_ns` (estimated) and `most_ns` (at most),
   as the kernel has them. At the opening, at each change (looked at once a second) and every minute. Null and "unknown" where nobody can tell.
4. **`barcode.read_at`** is `{"ns": …, "error_ns": …}` from the start of the exposure, or null. No camera is chosen, so it is null in every real
   file until then; the golden sessions have 0 ± 1000 ns, made up.
5. **The text on `promised` now says what the code does**: a row sent exactly 1 s before the trust ended is dropped too.
6. **`mid_pc_ns` is 0 for the first half second because nobody can know it then**: the camera's clock is placed on this PC's by the quickest image of any half
   second. It can be worked back afterward from `camera_ns`. `files.open(…).middles` does it, with an error; the contract has the three steps.
7. **A third golden session, `killed`**, at 500/s: killed at 900 ms, started again 2500 ms after its first image, its pulses from 0 again. Its first
   recording has no `closed`, video files without `images`, and lacks the rows the program still held. `what.json` says it all. All three
   have today's layout; the 1000/s one has a lab clock that stops being synchronized, the 500/s one's is unknown.
8. **The session's id** is the one wl-xcon gave, the same in each of its recordings. The recorder refuses to put a recording beside another session's.

**Who writes DONE, and when: settled with the PI (2026-12-13).** With several recordings a session is over only when wl-xcon says so, not when a recording
closes. The tool which copies to the lab's storage writes it, with BLAKE3 sums, as you proposed (Task 12b); wl-xcon's word is the `session_over` line below.
After that the version becomes 1.

## Built since, by the plan's Task 12: a recording read again, not yet sent

1. **`improved/<n>/` is there**, on the storage side beside `video/`, as proposed above: `improved.json` and `rows.bin`, by `docs/contracts/improved.md`,
   version 0 until you agree. Nothing that was recorded is changed, so DONE is not touched.
2. **Its rows have the columns of `live.bin`, row for row**, and two more bytes: whether each eye was read from the video, from patches, or not at all. A reader of
   `live.bin` reads them, if it takes the row's size from the file.
3. **One more mark, 8: not read again, because the images that were kept do not say.** Take a number only where its mark is 0, as before.
4. **To agree:** which one you use when there are several. We suggest none by itself: the person who starts the analysis names the number.

## Added before version 1, sent 2026-12-13

The completeness review of 2026-12-13 listed what only a running session could ever write down. The PI decided that every one of those goes into the
format before version 1. Task 12a added them; the files are still version 0, and the golden sessions in `tests/golden/files-v1/` were made again with
them. The examples below are from `1000/xeyes/1/` there, where all of the hardware is the simulation's or made up (`what.json`, `hardware`).

1. **A row is 440 bytes, not 432.** Two columns, both from the eye box, and the eyes move by 8 bytes (left from 88, right from 264). A reader that takes
   the columns from `live.json` needs nothing new.
   - `box_pulse`, u32 at 72: the eye box's own count of this pulse; 4294967295 not known. Golden: the row's `pulse`, as the simulated box counts the cameras'
     pulses (5000 at the first row).
   - `box_apart_100ns`, i16 at 78: how long after the left camera's exposure the right one's began, in 0.1 µs; −32768 not known. Golden: 0 in every row.
   No eye box is built yet (XY-003): until one is, a recording outside the simulation has "not known" in both.
2. **`lab_error_ns` is filled** wherever the lab's clock is synchronized: its largest error, plus `mid_pc_error_ns` where `lab_ns` is not an arrival. Golden:
   900000 in the rows that carry an arrival, 1160101 and the like after it (900000 + 260101); 4294967295 in all of `500`, whose lab clock is never synchronized.
3. **`live.json` says, beside what it said:**
   - `program`: `commit`, `dirty`, `build` (`type`, `compiler`, `sanitizers`), `libraries` with their versions, `system`. Golden: `"libraries": {"zstd": "1.5.7",
     "libzmq": "4.3.5", "cppzmq": "4.11.0", "nlohmann_json": "3.12.0", "tomlplusplus": "3.5.1"}`.
   - per eye, `camera_read`: what the camera said of itself, read back from it (model, serial, firmware, gain, ROI, flips, trigger, lines, pixel repair, and
     `time_stamp.marks`: what moment its stamp is). Golden: `"model": "simulated"`, `"roi": {"x": 0, "y": 0, "width": 420, "height": 420}`,
     `"time_stamp": {"marks": "the start of the exposure", "error_ns": 0}`. A video file says nothing of the camera: there `read` says so and the rest is null.
   - per eye, `side` ("the animal's own"), `optics` and `patch_mm`; and `lamp`, `optical_setup`, `viewing`, `motors`, `eye_box`, `pc_boot`, and
     `barcode.protocol`. Golden: `"optical_setup": 2733336773`, `"viewing": "both"`, `"patch_mm": 0.72`.
   - **`optical_setup`** is the CRC-32 of the optics and the lamp as canonical JSON, never 0 once they are stated; you can work it out again from the file
     (`xeyes-files.md` says how). The same number is in every live sample, so wl-xcon's calibration maps carry it.
4. **New events:** `camera_temperature` and `pc_temperature` (at the opening, then once a minute), `eye_box` (its counts, once a second), `motors` (a slide moved
   since the recording before) and **`session_over`** (wl-xcon said the session is over). Golden: `{"event":"camera_temperature","eye":"left","sensor_c":30.0,
   "board_c":null,"powered_s":0.0}` at the opening; `{"event":"eye_box","pulses":695,"left_exposures":695,"right_exposures":695,"mismatches":0}` a second later.
   The golden sessions have no `pc_temperature` (the simulated PC says nothing), no `motors` and no `session_over`.
5. **`killed/2` now begins with `restarted`** (`"why": "it was killed (signal 9)"`, `value` 1), as the program writes it.
6. **The golden middles were wrong, and are right now.** The simulation said its images came as their exposure began, so in all 1500 timed rows of `1000` the
   exposure's middle was 0.475 ms *after* the image arrived. Now an image comes the moment its exposure ends; `image_delay_ms` is `[0.0, 0.0]`, and every
   `mid_pc_ns` is 0.475 ms before its `arrived_ns`. `files.open(…).check()` names a row whose middle is after its arrival.
7. **Words settled** in `xeyes-files.md`, "Words that sound alike": the four things called trusted or good, what the confidences are, the pixel frame under
   an ROI, where `pulse` comes from, an image twice, and `kept` ("yes" or "for now"); and when `lab_ns` is an arrival.


### Then, by the plan's Task 12b (the PI's decisions of 2026-12-13)

8. **Raw video is version 2, and an image may have more than 8 bits** (`raw-video.md`). The header is 72 bytes: version 1's 48, then `bits` (u8 at 48),
   `pixel_format` (u8 at 49: 0 mono8, 1 mono10p, 2 mono12p, 3 mono16), `lines` and `lines_read` (u16 at 50 and 52, the camera's input lines and which of them
   it read), `triggers` (u64 at 56, its trigger count; all ones not known) and `gain_mdb` (i32 at 64, gain as applied in thousandths of a dB; −2³¹ not known).
   Packed pixels are one string of bits, the lowest first. **Each camera chooses its depth, 8 unless its file says otherwise**; version 1 files still read, as
   8 bits. Golden: every `.ximg` in `files-v1/` is version 2 now, mono8, `bits` 8, the rest not known; `tests/golden/raw-v2/` has one small file of each
   layout, `mono10p.bin` among them, with the rule its pixels follow in its `.json`. Packed video holds version 2 records in blocks of version 1 (`xeyes-files.md`).
9. **Patches keep every bit**: `patches.bin` is `u16` a pixel where either camera sends more than 8, and then 4648 bytes a record; its description in
   `storage.json` says the type in its columns and each camera's `bits`. The rows' positions come from the top 8 bits, as live. Golden: `deeper-v1/`, a
   condensed recording from two cameras of 10 bits (mono10p, 16 × 12 pixels), `"patches": {"bytes": 4648, …, "bits": {"left": 10, "right": 10}}`.
10. **Condensed video keeps images that nothing the tracker sees chooses**, for both eyes alike, to check what it did not lose: one each
    `condensed_every_ms` (100) by the pulse count, in files of their own (`left-every-0001.ximg`, `"rule": "every"`, never let go), and a stretch of
    `condensed_audit_s` (2) in every `condensed_audit_every_s` (60) by the lab's clock, in the ordinary files, each with an `audit` line in the events.
    **An image is an audit image if its pulse lies in a stretch an `audit` line names, a loss image otherwise.** `live.json`'s `video.condensed` has the
    numbers. Golden: `deeper-v1/`, with every span made short so that 1.5 s shows each kind: `{"event":"audit","pulse":170,"pulses":100,…}` three times,
    0.5 s apart; `left-every-0001` holds pulses 300 to 1400; a blink of the left eye at pulses 700 to 709. With the defaults this is about 21% more video
    than condensed kept before at 1000/s, 25% at 500/s (sums, `xeyes-files.md`, "Size").
11. **`DONE`** (`xeyes-files.md`, "DONE"): your DoneMarker, version 1 (Task 12c; Task 12b wrote another shape, which your watcher would have refused).
    `xgaze-copy --session <session>/xeyes` writes it once wl-xcon's `session_over` is in the last recording and every recording is whole on the lab's
    storage, last and never again. It lists every file of `<session>/xeyes/` but itself, with `bytes` and `blake3`. The record Task 12b put in it is
    `recordings.json`, the first file written and listed in DONE: every number from 1 to the highest, `whole`, `missing` or `empty` with the reason, and the
    BLAKE3 of `patches.bin` and each packed `.ximz` as stored. A killed recording is listed like the others, with `closed` false.
    `files.check_done(session, storage)` checks both in Python alone. Golden: `deeper-v1/session/xeyes/{DONE,recordings.json}`; the `session_folder` and
    storage `root` in `recordings.json` are the temporary folders it was made in, and its `session` is null, since the test recorder names none.
12. **Was open (A13): where `<session>/xeyes/` is when you read it.** `DONE` is written into it on the tracker PC, where the recorder wrote it and where
    the copy runs. How that folder reaches the place you read sessions from, and whether `DONE` travels with it or you look for it on the tracker PC, is not
    decided. Tell us which you want (XY-056).
    **Answered 2026-12-13: the folder and DONE travel; DONE is your DoneMarker; the record is recordings.json.** (Task 12c: `DONE` is now your YAML, version 1,
    listing every file of `<session>/xeyes/`; what item 11 says it held is now in `recordings.json`, listed in it.)

## After the whole-build review of build-1, not yet sent

13. **`<session>/xeyes/session_over.json` may be there**, seldom: wl-xcon's word that the session is over where no recording could take it (the tracker
    restarted and had not recorded the session again, or none ran, or its recorder had no room left). `xgaze-copy` takes it as it takes a `session_over`
    line, for the recordings up to its `after`, and `DONE` lists it like any other file (`xeyes-files.md`, "DONE"). Nothing in it is a measurement.
14. **`DONE` never lists an unfinished file**: a `DONE.<hex>.part` or `recordings.json.<hex>.part` that a killed copy left is taken away before the sums
    are taken, and one left beside a `DONE` that is there is taken away if it is the same file.
15. **`packed.version` in a stored description is the version of the packing of its blocks**: 1 where the raw video is version 2, which is all the
    tracker writes now; 0 for version 1 (`xeyes-files.md`, "Packed video").
16. **`<session>/xeyes/lamp_dim_band.<lab_ns>.json` may be there**, seldom (XY-072): a change of the lamp warning's band, asked on the console while
    the session was open and not recorded since a restart, that no recording took. One file each time: `format` "xeyes-lamp-dim-band", `version` 0,
    `event` "lamp_dim_band", `after` (the highest-numbered recording then), `lab_ns`, and the last band asked (`value`, `who`) with how many asks
    it stands for (`asks`) between `first_lab_ns` and `last_lab_ns`. Taken by a recording, it is a `lamp_dim_band` line after `restarted` instead.
    It says when the console's warning ends, never a measurement; `DONE` lists it like any other file, and never a half-written one
    (`lamp_dim_band.<lab_ns>.json.<hex>.part`), which `xgaze-copy` takes away as in item 14.

## Your question (b), answered case by case (2026-12-21, XY-087)

Asked 2026-12-21 on `xeyes-files.md` at `main` 50c26ad. Two answers changed the tracker before version 1, both on the PI's ruling of
2026-12-21: **each image is placed at its trigger by its camera's own clock**, and **a camera's clock found set is said** (`camera_clock_set`).
The rules are `xeyes-files.md`, "Which pulse an image is", and its events table.

**1. The uncounted pulse**
- **(a) Neither camera saw a trigger: corrected.** It is now a row of its own, `came` 0 in both eyes, where each camera saw an image within
  250 periods on either side; every later row stays on its own trigger, with no `absent` and no event. Your `camera_ns` check sees no step
  there: the pulse steps by 2 where `camera_ns` does. Two exceptions, each one visible. A trigger missed before an eye's first image in a
  count is not seen: that moment has its `run` line. And where the clock cannot say, the back end's count is taken, with a `trigger_unsure` line.
  Golden: `files-v1/missed/xeyes/1`, pulse 5200.
- **(b) One camera saw it, the other did not: you read it right for version 1, and it was not so before.** Until 2026-12-21 each camera's
  back end count was its own, so a miss in one camera left that eye one pulse behind for the rest of the count, and every later row paired
  two exposures a trigger apart. Now that row has `came` 0 in the eye that missed it, and both eyes stay aligned after it. Golden:
  `files-v1/missed/xeyes/1`, pulse 5400, left eye. Test: `tests/test_files.py`, `test_a_trigger_one_camera_missed_leaves_a_gap_in_that_eye_alone`.
- **(c) A counter that stands still: confirmed.** It is one image twice: it has no row of its own, the row is the first image's, and the second
  is kept in the video under the same `pulse`. The back end's count decides this, not the clock.
- **(d) Once the eye box exists:** in version 1 `pulse` is the trigger as each camera's clock places it, with or without a box. The box's own
  count of the trigger is `box_pulse`, beside it. A `pulse` that meant the box's count would be version 2, so no field naming the counter is
  needed. Until a box is built, `box_pulse` is 4294967295 in every row of a real rig.
- **Your question of 2026-12-21: two images, one per eye, at the same trigger by their clocks are one row with both eyes, as before.** Each image is placed by
  its own camera's steps and never by the two clocks against each other, so clocks that began far apart change nothing. Test:
  `test_two_images_of_one_trigger_are_one_row_whatever_their_clocks_say`; golden `files-v1/missed/xeyes/1` has the right camera's clock 7 s ahead of the left's.
- **Where the match is ambiguous, look for `trigger_unsure`** {`eye`, `pulse`: the first, `count`, `why`, `value`: the largest step in
  periods}. It has one line for each run of such images in a row of one eye, so a clock that cannot be read costs one line. It marks images
  whose step from that eye's image before lies more than a quarter of a period from a whole number; images the clock puts past the count
  before this PC knows how soon that camera's images come (its first 32 images in a count, and again after a clock set or a long
  silence); and an image after more than 250 periods (0.5 s at 500/s) with a count the clock disagrees with. Its `why` is one of four: each
  took its back end's step; or, after a long silence, the whole periods between this PC's two arrivals were taken (which both eyes share,
  so after a pause in both they stay on one trigger, as a rule); or the clock's place, where the arrivals could not say, within 500
  periods; or an image after a silence came so late that it may stand a trigger late. **After every `trigger_unsure` of a silence,
  compare the two eyes' `arrived_ns`** over the next 32 rows: the least of their absolute difference is within half a period of 0 where the eyes
  are on one trigger. `xeyes-files.md` says the two ways they may not be. There is no
  `absent` reason for it: `absent` keeps its one meaning.

**2. The `camera_ns` check**
- **(i) `camera_ns` is the start of the exposure on that camera's own clock** (`xeyes-files.md`: a back end whose camera stamps another
  moment moves it there). **That the clock never steps inside a piece is not promised.** Whether a real camera's clock can be set while its count goes on is
  UNVERIFIED. The Baumer supports IEEE 1588 network time (manual V2.6, p. 198, as `docs/research/2026-12-12-camera-diligence.md` §3.3 cites it),
  and the repository holds nothing on the Blackfly's. So the file now says it wherever the tracker sees it: **`camera_clock_set`** {`eye`, `pulse`,
  `why`, `count`}, one line for a run of images in a row with one `why`. Its `why`s, a closed list, are `xeyes-files.md`'s events table. Four
  are always checked: the camera's time running back; standing still or running back while the count rose; a forward step (the clock says
  triggers the count did not see, and the image came half a period or more sooner after its exposure than that camera's recent quickest);
  and a camera that gives no time of its own. Three more need a camera whose `image_delay_ms` is known: an image sooner than any can be,
  images later than the clock allows for half a second, or more than 2 s with no image; the last says the clock was not seen set.
  Re-anchor at that image: it took its back end's step. A camera that is lost and comes back does so only with a restart, so it is a new
  recording (`faults.md`). **A clock set forward is caught on every camera now**, by a whole number of periods or not, with nothing
  measured, and costs no row: until 2026-12-21 one by whole periods read as triggers that camera missed, and you need no arrival check
  for it. What it needs: the camera's last 32 images, so for its first 32 in a count a miss is `trigger_unsure` rather than placed.
  Goldens: `files-v1/missed/xeyes/2`, the right camera's clock set back 50 ms at pulse 5250; and `files-v1/absent/xeyes/1`, a
  `camera_clock_set` for each eye after the 11 s silence.
- **(ii) Both cameras take the same pulse: yes.** The eye box makes the one pulse that starts both (design §3.3). Their offsets do not move
  as one: each `camera_ns` runs on its own camera's clock, so each eye's offset from the pulses drifts at that clock's own rate. Our
  engineering bound for two clocks is 500 parts per million (`ClockPair::kFastest`); the real cameras' rates are UNVERIFIED. With (b) fixed, a lasting
  step in one eye's offset comes only from a clock set (`camera_clock_set`) or from a step the clock could not place (`trigger_unsure`). How far apart the two
  exposures begin: the Baumer's trigger delay is fixed, 29 µs at 8 bits and 30 at 10, but its jitter is not published (diligence §3.3). For the Blackfly it is UNVERIFIED.
- **(iii) The steps of 1.5 and 0.5 periods were the simulation's, not a camera's.** `tests/sessions.py` moved a late image's `camera_ns` with
  its arrival, because a paced file camera times arrivals by camera time. A real triggered camera starts its exposure at the trigger, and
  only the image comes late. The version-1 goldens have it so: a late image's `camera_ns` is on time, and its arrival is half a period late. How
  far a Blackfly S's exposure start can stray from its trigger at 500/s is UNVERIFIED: no figure is in the repository, and the PI's rule is no
  bench test. Your quarter period is the tracker's own tolerance for a step (`TriggerMatch::kWithin`, ours, an engineering default).

**3. Bytes.** Two new events, `camera_clock_set` and `trigger_unsure`, which are lines in `events.jsonl`. No row, column or file changed. The
meaning of `pulse` changed, as (a) and (b) say: it counts trigger periods by each camera's clock, so a pause in the box's triggers
within a count is as many rows with `came` 0 in both eyes as the pause was periods long, not triggers sent. Both are in version 1. Each line of the
two events has its run's first image's `lab_ns` and its count's `run`.

## Version 2, Part 2: reviewed (2026-12-25, at 96abb7c)

**You answered yes to all five questions below**, with changes. [What they changed](../superpowers/specs/2026-12-23-files-v2-design.md#26-what-wl-xsavefiles-review-of-part-2-changed-2026-12-25) is in the design's §26. Two things there are our additions, so please look at them: a moved eye gets no time where the other row's own time is of a wrong pulse (§22); and `improved/` beside `video/` (§17). Open on your side: the PI's yes on how two eyes are lined up.

**After an independent review (2026-12-25; answered that day: yes to all, and nothing of yours removes anything at the rig)** some things changed that you read. The list is [§27](../superpowers/specs/2026-12-23-files-v2-design.md#27-what-the-independent-review-changed-2026-12-25). What concerns you:
- **May the comparison of the two barcodes (§4.6) and the learned delay (§5) be put off?** The planned cameras do not read the line, and the eye box proves each image's pulse. `eyes_compared` and its reader stay; `by` is then `box`, and without a box the state is `not known`.
- A listed file that is absent refuses only itself. The reader says "handed over; ask the lab storage's record", and takes that record as an argument. You will give a plain list: session, file as `VIDEO_DONE` lists it, when, why as a code. **We need its shape before our Task 26b.**
- `VIDEO_DONE` without `DONE` means "wait", not "refuse".
- New in `video.json`: the fates `damaged` and `lost`. At `minimal` the table of the 4th file is sent alone.
- The one call decodes with dav1d's own program, so your machines need `dav1d`, and nothing of ours.
- **Full-quality sessions keep every 4th image** (the PI, 2026-12-25). The rig does it for `original`, or for a hold set there before the session's `video.json` is written. **If you raise a closed session later, only its originals are left to keep.** So a suggestion helps only if it is confirmed before that. `video.json` has `fourth` and `settled_lab_ns`.
- A new kind of file, `kept`: the 4th images near blinks and losses, unchanged. **Treat it as an original**: two weeks at `small`.
- No program clears the session's folder at the rig. A person does, by your list, which waits for `VIDEO_DONE`.
- The test's range of µm per pixel no longer reaches past what was tested.

What was asked:

[The design's sections 13 to 25](../superpowers/specs/2026-12-23-files-v2-design.md#part-2-new-since-the-agreement-2026-12-25), and the notes marked **[new 2026-12-25]** in sections 1 to 12. The rest is as you agreed on 2026-12-23. It follows your storage design of 2026-12-25.

1. **`patches.bin` and the new `outline.bin` lie in the session's folder**, under `DONE`: about 9.5 GB an hour. May they? Version 1 kept patches outside, as too large for what archives that folder.
2. **Video has its own marker, `VIDEO_DONE`**, in `video/<session>/xgaze/`, in the form of your DoneMarker. `DONE` no longer waits for video. Does that fit?
3. **The outline** (§18): is it what you want to read, with its starting point and the used directions?
4. **`pulse` as the eye box's number, `in_doubt` in the row, and `pulses_judged`** (§22): is that enough to mark such rows or leave them out?
5. **`minimal` before the one-time test** keeps and sends originals, as we read your section 4. Is that what you mean?

Where our numbers differ from yours: an 8-hour day is 7.06 TB an eye (yours 7.3); the outline is 1.07 GB an hour (yours 0.9, without the starting point and the used directions); and your 26 GB of memory holds only because the 4th images leave at once (every image for 30 s is 34.4 GB).

## The eye box's record of every pulse, for version 2 (2026-12-25; nothing of it is agreed)

**Why.** The eye cameras are now a tentative choice of a model that puts nothing on an image but a 16-bit frame number: no time of its own, no line state, no trigger count. So neither eye's image can carry the
barcode, and which pulse an image belongs to has to be worked out from two sources: the capture card's time of arrival, and the eye box, which writes down for every pulse what each eye did.
([The box's design, §3](../superpowers/specs/2026-12-24-eye-box-basler-changes.md#3-pulses-the-barcode-and-which-image-belongs-to-which-pulse); [the plan, Calls 6 and 13 to 15, and Task 21](../superpowers/plans/2026-12-25-eye-box.md).)
**Version 1 stays frozen. No real session with these cameras is recorded before version 2.**

1. **The record as a source for version 2.** For each pulse: its number; the barcode's level at it; for each eye whether the trigger was sent or held, how many exposures began in its period (0, 1, 2, or 3 and more), and how long after the pulse
   the first one did, in µs; and whether it started the face cameras and the body cameras. With each batch come the box's boot count, the run of its pulses, and each eye's totals. We propose to store it once for each pulse. **Does
   that fit your reader, and where do you want it?**
2. **The barcode is the box's, and is kept as the box's** (**agreed 2026-12-23**). It is stored once. Both eyes' `barcode` stay "unknown" (2): two copies of one reading would always agree, even when one camera had slipped. Whether the eyes
   are together rests on each camera's own exposures.
3. **A mark on each eye's part of a row whose pulse was not proved** (XY-146). Trials go on and are scored while it is in doubt which pulse an eye's image belongs to, and the PI decided on 2026-12-25 that such samples are marked. In version 2 each
   eye's part of a row has **two separate columns** for it (agreed with wl-xsavefile on 2026-12-25):
   - **What was said live**, `pulse_mark` as it was sent, in the same three words: 0 not stated, 1 certain, 2 not certain ([the live sample](../contracts/live-sample.md#the-mark-of-each-eyes-pulse)). **"Not stated" is never stored as "not certain".**
   - **Whether the pulse was proved later.** It never overwrites what was said live.

   Beside them, how many periods were in doubt: with a clock that is not trusted the live mark is 0, and only this still tells of the doubt. `eyes_compared` says none of it: it says only whether the two eyes are together. **What would you do
   with such rows, and is this enough for it?**
4. **What does `pulse` mean?** In version 1 it is the trigger as each camera's own clock places it, and the box's count is `box_pulse` beside it (item 1(d) of question (b) above). These cameras have no clock. We propose that in version 2 `pulse` is **the
   box's pulse**, by its boot count, run and number, once the record has proved it, and that the second column of 3 says when it has not. What it is to mean in version 1's files, if any were ever made with these cameras, is not agreed either
   (XY-117: a camera that misses its first triggers).
