# What wl-xeyes asks of wl-xpreproc, and what it answered

Asked and answered 2026-12-12, on the design's §4.4 and §5. Nothing is built or scheduled there; its
side starts with the PI's go-ahead when the plan's Task 6 comes. **Task 6's builder reads this first.**

## Settled
1. **The folder's name is `xeyes`.** It counts as an acquisition system there, because it carries the
   barcode, so it needs its own `DONE` marker. **Until their reader is merged, no real session may name
   `xeyes` in a manifest or a DONE:** it would be refused as unknown.
2. **wl-xpreproc applies its own blink pads.** Its 50 and 80 ms were measured from the frame where the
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
   Our proposal, which wl-xpreproc accepts: `xeyes/` holds the measurements, closed and marked DONE when
   the session ends. Video, patches and `improved/` live **outside the whole session folder**, since its
   archive copies every file under that folder, listed or not: a separate tree keyed by the same session
   id. `xeyes/` says where they are, as a path relative to a named storage root, never a machine's path.
   Their checksums stay with them, as they are not final when DONE is written.

## The golden session it needs
At 1000/s and at 500/s. In each eye: one blink, one loss of P4 alone, one dropped frame, one late sample.

## Built since: what to look at, not yet sent

The plan's Task 6 is built (2026-12-12). The format is `docs/contracts/xeyes-files.md`, **version 0**; it becomes 1, and is
frozen, when you agree. Golden sessions: `tests/golden/files-v1/`, at 1000/s and 500/s, each with what you asked for in each eye;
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
   "Packed video", has the form (zstd frames, the mean picture of up to 32 images taken off); `wl_xeyes/packed.py` is 100 lines to copy, or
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

**Still to agree: who writes DONE, and when.** With several recordings a session is over only when wl-xcon says so, not when a recording closes. Your proposal, that
the tool which copies to the lab's storage writes it, with BLAKE3 sums, is open with the PI. After that the version becomes 1.

## Built since, by the plan's Task 12: a recording read again, not yet sent

1. **`improved/<n>/` is there**, on the storage side beside `video/`, as proposed above: `improved.json` and `rows.bin`, by `docs/contracts/improved.md`,
   version 0 until you agree. Nothing that was recorded is changed, so DONE is not touched.
2. **Its rows have the columns of `live.bin`, row for row**, and two more bytes: whether each eye was read from the video, from patches, or not at all. A reader of
   `live.bin` reads them, if it takes the row's size from the file.
3. **One more mark, 8: not read again, because the images that were kept do not say.** Take a number only where its mark is 0, as before.
4. **To agree:** which one you use when there are several. We suggest none by itself: the person who starts the analysis names the number.
