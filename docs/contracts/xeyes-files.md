# The files a session leaves (format version 1, frozen)

What wl-xeyes writes while it runs: one row for every image pulse, why each refused number was refused, small patches of
the images, and the video. For wl-xpreproc, and for anybody who reads a session years later.

**Version 1, frozen on 2026-12-21** (XY-087), for wl-xpreproc's reader (`docs/asks/wl-xpreproc.md`): **any change to the bytes of any file
here, a name, a column, an event's fields or what a value means, is version 2**, with goldens of its own. Each JSON file this page names
says `version` 1 (`live.json`, `storage.json`, a video's description, `recordings.json`, `session_over.json`, `lamp_dim_band.*.json` and the
lab storage's mark), and `wl_xeyes.files` refuses a `live.json` or `recordings.json` of another. An event this page does not list is a
change too. Version 0 was read by nobody but us. The packing's own `version` (below) and `improved/` (`improved.md`) count on their own.

- Written by `Recorder` (`include/xeyes/record.hpp`), read by `wl_xeyes.files`. `files.open(folder, storage)` is one recording,
  and its `check()` says in words everything that is missing, cut or damaged; an empty list is a whole recording.
  `files.recordings(…)` lists a session's, and `files.whole(…)` reads them as one, with the gaps between them named.
- **The files describe themselves.** A reader can be built from the JSON alone, and ours is. The tables below are for
  people; `tests/test_files.py` holds them to the files.
- Examples: `tests/golden/files-v1/`, the same 2 simulated seconds at 1000 and at 500 images a second; `killed`, a session
  whose program was killed and started again; and, at 500 a second for wl-xpreproc's reader, `pieces` (a count that starts over, pieces
  of 2.2 s, a row's barcode 2, `session_over`), `absent` and `missed` (triggers missed by both cameras and by one, a camera's clock set).
  `what.json` there says where each blink, loss, dropped and late image is, and the gaps; `docs/asks/wl-xpreproc.md` lists them.
  A late image's exposure begins on time in them, and only the image comes late, as a camera's does; until 2026-12-21 the simulation
  moved its exposure too.
- All numbers are little-endian. `f32` is IEEE 754 single precision. There is nothing between columns or rows.
- Ours, from the design's §4.4 and §5. Nothing here comes from OpenIris's files.

## Two places

```
<session>/xeyes/recordings.json   written by xeyes-copy first, when the session is over and all of it is on the lab's storage ("DONE", below)
<session>/xeyes/DONE              wl-xpreproc's DoneMarker v1, YAML, written last and once by xeyes-copy ("DONE", below)
<session>/xeyes/session_over.json wl-xcon's word that the session is over, where no recording could take it ("DONE", below); seldom there
<session>/xeyes/lamp_dim_band.<lab_ns>.json  changes of the lamp warning's band that no recording could take (below); seldom there
<session>/xeyes/<n>/              in the session's own folder: recording 1, 2, ...
    live.json                     what the columns are, the program, the cameras as they said, the optics, the settings, how it ended
    live.bin                      one row a pulse
    events.jsonl                  what happened, one line each
    settings.jsonl                every change of a setting, one line each
    exchanges.bin                 every exchange of times with the rig
<storage root>/<under>/<n>/       outside the session's folder, the same number: too large for what archives it
    storage.json                  the same `recording` id, and what a patch record is
    patches.bin                   the pixels around P1 and P4, of 8 or 16 bits as storage.json says
    video/left-0001.ximg          one minute of one eye
    video/left-0001.json          what is in it
    video/left-every-0001.ximg    condensed only: the image every `condensed_every_ms`, never let go
    improved/<n>/                 the same measurements read again afterward: docs/contracts/improved.md. Not copied: one
                                  made here before the copy stays here (XY-034)
```

After a session `xeyes-copy` takes the second place to the lab's storage, with the video packed ("On the lab's storage", below).

**Each recording has a folder of its own in both places, always, also when a session has only one.** `number` in `live.json` and `storage.json`
says which it is. A session has more than one when somebody closed it and opened it again, or when the program stopped and was
started again (`docs/contracts/faults.md`). Each recording is complete by itself, and **none is ever written to again**, closed or killed:
the next takes the number after the highest in either place. A number may be missing or hold nothing: that program was stopped before it had begun.

**Between two recordings nothing is known, and nothing is put there.** Each counts its rows, its `restarts` and perhaps its pulses from its own
beginning, so **a row of a session is named by `number`, `restarts` and `pulse`**, and another recording's samples carried another `run`. The gap
is the time from one recording's last `lab_ns` to the next one's first; if the first of the two has `closed: null`, its program was stopped.

`live.json` names the storage root and gives the path under it, number and all (`storage`). **Where that root is on a given machine is in no
file**: the reader is told. Where it is in the lab is not decided yet, and the recorder has no default for it.

**Whose files these are, they say themselves.** `session` in `live.json` and in `storage.json` is the session's id as wl-xcon gives
it, and `animal` in `live.json` the animal's. So a folder copied to the wrong place is caught: `files.open(folder, session="…")`
refuses the files of another session, and files that name none, and the recorder refuses to put a recording beside another session's. Both are `null` for a recording started by hand without them; a
console cannot open one without (`docs/contracts/control.md`).

## How to read a row: good, refused, and not there

**Use a number only where its mark is good.** `fine_x`, `fine_y` are numbers exactly where `fine_mark` is 0, and `coarse_x`,
`coarse_y` exactly where `coarse_mark` is 0; elsewhere they are NaN. Everything that was refused is in columns of its own:

| Columns | What they hold |
|---|---|
| `fine_*`, `coarse_*`, `p1_*`, `pupil_mm`, `lid_*_mm`, the marks `fine_mark`, `coarse_mark` | What was sent live, bit for bit |
| `refused_fine_*`, `refused_coarse_*` | The number found, only where the live mark is **not** good; NaN if nothing was found |
| `judged_fine_mark`, `judged_coarse_mark` | What the image itself says. Differs from the live mark for an image that came too late: live mark 5, judged mark 0 is a **good number that was late**. 5 here: the image came and was never looked at |
| `found_*` | What the finder found, believed or not. Never use one without a mark |

Marks: 0 good, 1 blink, 2 P1 lost, 3 P4 lost, 4 pupil lost, 5 late, 6 not believable, 7 no image. **Fine** is P1 − P4 and
**coarse** is pupil − P1, in the camera's pixels, x to the image's right and y **down**; an image is not mirrored, so looking to
the subject's right moves everything to the image's left. `docs/contracts/live-sample.md` has the rules of both.

**Blinks.** The marks have no pads. `blink_padded` is a separate column: 1 from 50 ms before to 80 ms after an image judged
a blink, in that eye (`blink_pad` in `live.json`). Use it or pads of your own, not both. Our blink begins when the lid
starts down, earlier than the loss of the pupil that those two numbers were measured from.

**A lid at rest over part of the pupil** is no blink while P1 and P4 are clearly seen under it: fine is 0 (good) and coarse is
4 (pupil lost), though `found_*` still has the pupil as far as it was traced. When both are 1, the lid was moving down, or
over the pupil's middle, or near P4, within the last 10 ms (since 2026-12-23; the design, §4.4).

## What `live.json` says of the program and the rig

What only the session itself could have written down: by the next day a lens has been swapped or a camera's firmware updated, and
nobody can say any more how it was (the completeness review of 2026-12-13). **Each is what the thing itself said, or null; never a copy of
the settings' file.** Examples: `tests/golden/files-v1/*/xeyes/*/live.json`, where all of it is the simulation's or made up (`what.json`, `hardware`).

- **`program`**: `name`, `version`, `commit` (git's, of the tree it was built from), `dirty` (that tree had changes no commit holds), `build`
  (`type`, `compiler`, `sanitizers`), `libraries` (each one's version as it says itself when the program runs, or as its headers say where it
  does not: `zstd`, `libzmq`, `cppzmq`, `nlohmann_json`, `tomlplusplus`) and `system` (the kernel's name and release). `commit` and `dirty` are null for
  a program built outside git. `storage.json` has the same.
- **Each eye's `camera_read`**: what the camera said of itself once it was open, read back from it. `read` says how it was asked, or why
  nothing is known: a video file and images pushed by another program say nothing of the camera that made them, and every other field is then
  null. The rest: `maker`, `model`, `serial`, `firmware`; `gain_mode`, `gain_db`, `black_level`; `pixel_format`, `bits`; `roi` (`x`, `y`,
  `width`, `height` on the sensor); `binning`; `flip_x`, `flip_y`; `trigger` (`source`, `edge`, `delay_ns`); `exposure_mode`; `pixel_repair` and
  `repaired_pixels` (column, row of each); `corrections` (in words: what the camera does to a picture before it is sent); `lines` (`barcode_bit`,
  `exposure_out`, `feeds_sync_box`: which of its lines does what); **`time_stamp`** (`marks`: what moment of the exposure the camera's stamp is,
  and `error_ns`); and `features`, anything else its maker's interface names, as text. The simulated camera's come from its model.
- **Each eye's `side`**: "the animal's own". `left` is always the animal's left eye, whatever side of the image or the rig it is on. Whether its
  image is mirrored is in `optics` (`mirrored`) and `camera_read` (`flip_x`, `flip_y`).
- **Each eye's `optics`** and **`lamp`**: as a person wrote them in the settings' file (`[left.optics]`, `[right.optics]`, `[lamp]`;
  `include/xeyes/setup.hpp` names each), null where nobody did. Optics: `camera` (which one, by the lab's own name), `lens`, `focal_mm`,
  `f_number`, `rings` (extension rings), `filter`, `um_per_px` and `um_per_px_measured` (how and when that scale was measured), `camera_below_deg`,
  `camera_side_deg`, `camera_distance_mm`, `mirrored` (a mirror in the path). Lamp: `led`, `diffuser`, `nd_od`, `cap_ma` (the driver's current
  limit), `meter_w_m2` and `meter_read` (the irradiance at the eye, and how it was read), `below_deg`, `side_deg`, `distance_mm`. **`um_per_px`
  here is recorded, not used**: the tracker's own scale is the camera file's (`camera.um_per_px`) (XY-049).
- **Each eye's `patch_mm`**: how wide a patch (24 pixels) is at the eye, by that scale.
- **`optical_setup`**: one number for all of the above that a person wrote. **The same while the setup, both eyes' optics and the lamp stay as
  they were, another as soon as anything there changes**, so a calibration made under one is not taken for another. It is the CRC-32 (zlib's)
  of `{"lamp": …, "left": …, "right": …, "setup": …}` as JSON with the keys sorted at every level and no spaces, `setup` the setup number and the
  other three as in this file: **text in UTF-8, not escaped** (`Ø` is its two bytes, never `\u00d8`), and **each number as this file writes
  it**, so a focal length written 50 in the settings is `50.0` here and in the text the sum is taken of (Python's `json.dumps(…,
  sort_keys=True, separators=(",", ":"), ensure_ascii=False)` of what it read from this file gives that text); and never 0, which is **not stated**: unless both eyes' optics and the lamp are written down, nobody could tell
  a change. Anyone can work it out again from `live.json` (`tests/test_files.py` does, in Python). Every live sample carries it too
  (`live-sample.md`), and wl-xcon keeps its calibration maps under it (`docs/asks/wl-xcon.md`).
- **`viewing`**: "both", "left" or "right", the eyes that see the screen, where a filter put by hand covers the other; null where nobody said.
  Said when the session is opened (`control.md`) or by `xeyes-track --viewing`.
- **`motors`**: where each slide is. `positions` is null, and `why` says so: no slide reports where it is (XY-004). What each was asked to move
  by is in the events, `motors`.
- **`eye_box`**: `read`, `maker`, `model`, `serial`, `firmware`, as it said; none is built (XY-003), so outside the simulation `read` says so and
  the rest is null.
- **`clocks`** says in words what each clock is; **`pc_boot`** is the PC's boot id (Linux's, `/proc/sys/kernel/random/boot_id`), null where the
  system has none. Times on this PC's clock from two recordings compare only where it is the same.

Temperatures, the eye box's counts and the slides' moves change during a session: they are events (below).

## Words that sound alike

**Four things are called "trusted" or "good"; they are not one.** An analysis rests on the one it needs:
- **The clock is trusted**: `sample_flags` bit 1. The sample's `mid_ns` was on the rig's clock within `mid_error_ns`, as far as anybody could tell
  then. Live only.
- **`promised`**: `files.open(…).promised`, offline. The same, less the last second before each loss of trust (above). **Use this one for timing.**
- **A good mark**: mark 0. The signal was measured and believed; it says nothing of time.
- **Measured**: `said_by` 1. The tracker measured it, against 2, inferred by another tracker. It says nothing of how good it is.

**`fine_confidence` and `coarse_confidence` are not probabilities.** Fine's is 1 − `p4_min_snr` × the image's noise ÷ P4's height, so it depends
on a setting and compares only within one `settings` number; coarse's is 1 − the share of the pupil's edge that was hidden. Both 0 to 1
(`src/validity.cpp`).

**Pixels are the image's, as it was sent**: column and row from the image's first pixel, a pixel's center at a whole number. With a sensor ROI
the image starts at `camera_read.roi`'s `x`, `y` on the sensor. Positions (`p1_*`, `found_*`, a patch's corner) are in the image; differences
(`fine_*`, `coarse_*`) are the same either way.

**Which pulse an image is: its trigger, by its camera's own clock** (the PI, 2026-12-21; `src/trigger_match.hpp`). A camera back end counts the
images it gives (for the simulated cameras and a video file, the image's frame number), and the tracker places each image from it and the
camera's clock: an image's `pulse` is the image before's plus the whole number of trigger periods (1 / `rate_hz`) between the two exposures'
starts (`camera_ns`), wherever that step lies within a quarter of a period of a whole number and spans no more than 250 periods. So:

- **A trigger neither camera saw** (no eye box to count it) is a row of its own with `came` 0 in both eyes, like an image lost on the way,
  wherever both cameras saw an image within 250 periods on either side of it. Every later row stays on its own trigger.
- **A trigger one camera saw and the other did not** is a row with `came` 0 in the eye that missed it, and the rest of the count stays on
  one trigger a row in both eyes. Before 2026-12-21 that eye's count stood one behind the other's for the rest of it.
- **Two images, one an eye, that their clocks put at one trigger are one row with both eyes**, whatever either camera's clock says in
  itself: each is placed by its own camera's steps, never by the two clocks against each other.
- **Where the clock cannot say, the back end's count is taken, and it is said** (`trigger_unsure`, below). That is an image whose step from
  that eye's image before lies more than a quarter of a period from a whole number, or that the clock puts past the back end's count (a
  trigger that camera missed) before this PC knows how soon that camera's images come (below). One line for each run of such images in a row of one eye.
- **A trigger that camera missed is placed only once this PC knows how soon that camera's images come after their exposures**: the least
  time from an image's `camera_ns` to its `arrived_ns` over the last 32 to 40 images that were placed. That takes the first 32 images of
  a count, and again after a clock set or more than 250 periods without an image; until then, a miss takes the count's step and is
  `trigger_unsure`. Nothing has to be measured for it, and no setting is read.
- **A camera's clock set forward is caught, not read as missed triggers.** Where the clock says triggers the count did not see and the image
  came half a period or more sooner after its exposure than any of that camera's recent images, and as many periods after the image before as
  the count rose (within half a period), the clock moved and the image did not:
  `camera_clock_set` ("…the camera's clock was set forward"), and the image takes the count's step. A step forward of less than half a
  period is no miss and moves no row (more than a quarter is a `trigger_unsure`); a larger one, by a whole number of periods or not, is caught (`tests/test_files.py`,
  `test_a_camera_clock_set_forward_is_said_and_costs_no_row`). A clock set back is always caught ("the camera's clock ran backward"), and a
  camera whose `image_delay_ms` is known has a second check of its own (`camera_clock_set`, below).
- **After more than 250 periods without an image** of that eye, two clocks 500 parts per million apart (`ClockPair::kFastest`) may have
  drifted an eighth of a period, so the clock first checks the count: one it agrees with, within an eighth of a period and the drift, is
  taken and nothing said. Where they disagree, both eyes must come to one answer, and each camera's clock drifts its own way, so the trigger
  is, in this order: the periods between this PC's two arrivals, which both eyes share, where the clock agrees with them within a quarter
  of a period and its drift; else the camera's clock, rounded, while its drift cannot reach a quarter of a period (500 periods, 1 s at
  500/s); else the back end's count. Each is a `trigger_unsure` line, whose `why` says which. The arrivals are counted thus: the image
  before the silence's lateness (its delay after its exposure over the camera's quickest recent one) is taken out, and the image after
  it is taken as up to three quarters of a period late, never early, since lateness only adds. **What still splits the eyes:**
  - The image after the silence came three quarters of a period or more late in one eye: that eye stands one trigger late for the rest of
    the count, under the same `why` as the other's. Its lateness is known 32 images later, and a fourth `trigger_unsure` says so at that
    image's pulse, for any lateness of half a period or more ("…may stand a trigger late", `value` its lateness in periods).
  - It came so late, or the arrivals are so far off, that the clock does not agree with them, past 500 periods: that eye takes its count
    and the other the arrivals, the whole silence apart; the two lines' `why`s differ.

  **So after every `trigger_unsure` of a silence, compare the two eyes' `left_arrived_ns` and `right_arrived_ns`** over the rows after
  it: the least of their absolute difference over 32 rows lies within half a period of 0 where the eyes are on one trigger, and about a period or
  more from it where they are not.
- **One timestamp off moves nothing after it.** A stamp late by more than half a period reads as a clock set forward and one early by a period
  or more as a clock run backward (`camera_clock_set`, at that image or the next); one off by less takes its count (`trigger_unsure`); and a
  miss is counted only from an image the clock placed, so the image after an unsure one is never moved by it. Each of those images takes the
  count's step. One case stands a trigger off in its one row: an image whose stamp is a whole period early just after one lost on the way
  (its count rose by 2 and its clock by 1) is read one trigger early; the image after it is placed right again.
- **A camera that gives no time of its own** (a `camera_ns` of ±2⁶¹ or past it): each such image takes its back end's count, and a run of them
  is one `camera_clock_set` ("…gave no time of its own…"). No real back end does this yet.
- **A back end counter that goes round** at 2¹⁶ or 2³² is counted on, where the clock says the count stepped by as many as it went round;
  every other count that goes down starts over (`run`, "the pulse count started over").
- **`pulse` counts trigger periods by the camera's clock, not triggers sent.** If the box stops triggering for less than 250 periods within a
  count, each eye has as many rows with `came` 0 as the pause was long, and `pulse` from there is ahead of the box's count (`box_pulse`) by
  that many; a longer pause is placed as the bullet on 250 periods says, by this PC's arrivals as a rule, and so the same. A reader that needs the triggers sent reads `box_pulse` (below), once a box is built.
- **The first image of each eye in a count takes the back end's count**, so a trigger one camera missed before its first image is not seen.
  That moment has its own line already: `run`, "the recording began" or "the pulse count started over".
- `frame` stays the camera's own number, as its back end gave it, and the video's records carry the row's `pulse`.

**In version 1 `pulse` is this, with an eye box or without one** (XY-003): the box's own count of the same trigger is `box_pulse`, beside it.
A `pulse` that meant the box's count would be another format, version 2. Until a box is built, `box_pulse` is 4294967295, "not known", in every
row of a real rig.

**`camera_ns` is always the start of the exposure.** A camera whose stamp marks another moment has it moved there by its back end, by what
`camera_read.time_stamp` says it marks. `frame` is the camera's frame number as its back end gives it; one that wraps (16 or 32 bits on some
cameras) is counted on by the tracker where the camera's clock agrees ("Which pulse an image is", above), and a back end may count on across
it itself, which no real one does yet (XY-050).

**An image twice**: an image of one eye whose back end's count is the one before it's (a counter that stands still; the clock is not asked) is kept in the video, is not
measured, and has no row of its own; the row is the first image's. The tracker counts them (`repeated` in `Tracker::Counts`), and the files do
not: two video records with one pulse show them. An image of a pulse whose row has gone by is `no_row`'s (below).

## `live.bin`, 440 bytes a row

Pulses rise by 1 from row to row, so a pulse with no image has its row all the same (`came` 0, marks 7). Two things only break
the rise, and each has its line in `events.jsonl`: the pulse count started over (`restarts` rises by 1), and `absent`, when
neither camera gave an image for more than 10 s.

**`run` is not what names a row; `restarts` and `pulse` are.** `run` is the run number the samples carried. It also changes in the
middle of a count, when the rig's clock turns out to be another than was thought (nearly always once, as the rig first answers). The
pulses go on then, no row is missing or double, and the event `run` says which of the two it was.

| Offset | Type | Column | Unit | Clock | Meaning |
|---|---|---|---|---|---|
| 0 | u64 | `pulse` |  |  | the pulse count: one a row, rising by 1 until it starts over |
| 8 | i64 | `mid_ns` | ns | rig | middle of the exposure, as sent; its arrival where sample_flags has bit 2; 0 without a sample |
| 16 | i64 | `sent_ns` | ns | rig | when the sample was sent, as it said; 0 without one |
| 24 | i64 | `mid_pc_ns` | ns | pc | middle of the exposure on this PC's clock, by the camera's own; 0 not known |
| 32 | i64 | `sent_pc_ns` | ns | pc | when the sample was sent, on this PC's clock; 0 without one |
| 40 | i64 | `lab_ns` | ns | lab | the moment of mid_ns on the lab's clock; 0 not known |
| 48 | u32 | `mid_error_ns` | ns |  | error of mid_ns, plus or minus; 4294967295 unknown |
| 52 | u32 | `mid_pc_error_ns` | ns |  | error of mid_pc_ns, plus or minus; 4294967295 unknown |
| 56 | u32 | `lab_error_ns` | ns |  | error of lab_ns, plus or minus: the lab clock's largest, and mid_pc_error_ns unless lab_ns is an arrival; 4294967295 unknown |
| 60 | u32 | `run` |  |  | the run number the samples carried. A new one: the pulse count started over, or the rig's clock was another |
| 64 | u32 | `restarts` |  |  | how many times the pulse count had started over: with pulse, it names a row |
| 68 | u32 | `settings` |  |  | the settings number in use; 0 not stated |
| 72 | u32 | `box_pulse` |  |  | the eye box's own count of this pulse; 4294967295 not known |
| 76 | u16 | `gap` |  |  | pulses before this one with no sample, as sent |
| 78 | i16 | `box_apart_100ns` | 100 ns | box | how long after the left camera's exposure the right one's began, as the eye box saw it; -32768 not known |
| 80 | u8 | `sent` |  |  | 0 no sample, 1 sent, 2 not taken by the network (the next messages repeat it), 3 refused by the format |
| 81 | u8 | `sample_flags` |  |  | as sent. Bit 0: both eyes in step; bit 1: the clock is trusted; bit 2: mid_ns is arrival time |
| 82 | u8 | `barcode` |  |  | the barcode line: 0 low, 1 high, 2 unknown or the two cameras differ |
| 83 | u8 × 5 | `reserved` |  |  | 0 |

Then each eye, 176 bytes, the left from byte 88 and the right from byte 264. The names below carry `left_` or `right_` in the file:

| Offset | Type | Column | Unit | Clock | Meaning |
|---|---|---|---|---|---|
| 0 | u64 | `frame` |  |  | the camera's frame number as its back end gives it, if an image came |
| 8 | i64 | `camera_ns` | ns | camera | start of the exposure, whatever the camera's stamp marks (camera_read.time_stamp) |
| 16 | i64 | `arrived_ns` | ns | pc | when the image arrived; 0 not known |
| 24 | u32 | `exposure_ns` | ns |  | how long the exposure was |
| 28 | f32 | `fine_x` | px |  | P1 - P4 as sent: a number only where fine_mark is good |
| 32 | f32 | `fine_y` | px |  | P1 - P4 as sent, down |
| 36 | f32 | `coarse_x` | px |  | pupil - P1 as sent: a number only where coarse_mark is good |
| 40 | f32 | `coarse_y` | px |  | pupil - P1 as sent, down |
| 44 | f32 | `fine_confidence` |  |  | 0 to 1, as sent |
| 48 | f32 | `coarse_confidence` |  |  | 0 to 1, as sent |
| 52 | f32 | `pupil_mm` | mm |  | the pupil's long axis, as sent |
| 56 | f32 | `lid_upper_mm` | mm |  | upper lid from the pupil's center, up positive, as sent |
| 60 | f32 | `lid_lower_mm` | mm |  | lower lid from the pupil's center, up positive, as sent |
| 64 | f32 | `torsion_deg` | deg |  | not measured yet: NaN |
| 68 | f32 | `p1_x` | px |  | P1 as sent |
| 72 | f32 | `p1_y` | px |  | P1 as sent, down |
| 76 | f32 | `refused_fine_x` | px |  | P1 - P4 as found, only where fine_mark is NOT good: judged_fine_mark says why |
| 80 | f32 | `refused_fine_y` | px |  | the same, down |
| 84 | f32 | `refused_coarse_x` | px |  | pupil - P1 as found, only where coarse_mark is NOT good |
| 88 | f32 | `refused_coarse_y` | px |  | the same, down |
| 92 | f32 | `found_p1_x` | px |  | P1 as found, believed or not |
| 96 | f32 | `found_p1_y` | px |  | P1 as found, believed or not, down |
| 100 | f32 | `found_p1_height` | gray level |  | its brightest above its background |
| 104 | f32 | `found_p1_sigma_px` | px |  | its width, SD |
| 108 | f32 | `found_p1_misfit` |  |  | what the fit left, in noises |
| 112 | f32 | `found_p4_x` | px |  | P4 as found, believed or not |
| 116 | f32 | `found_p4_y` | px |  | P4 as found, believed or not, down |
| 120 | f32 | `found_p4_height` | gray level |  | its brightest above its background |
| 124 | f32 | `found_p4_sigma_px` | px |  | its width, SD |
| 128 | f32 | `found_p4_misfit` |  |  | what the fit left, in noises |
| 132 | f32 | `found_pupil_x` | px |  | the pupil's center as found, believed or not |
| 136 | f32 | `found_pupil_y` | px |  | the pupil's center as found, believed or not, down |
| 140 | f32 | `found_long_px` | px |  | the pupil's long axis, its full width |
| 144 | f32 | `found_short_px` | px |  | the pupil's short axis, its full width |
| 148 | f32 | `found_angle_rad` | rad |  | the long axis from the image's x, toward down |
| 152 | f32 | `found_noise_dn` | gray level |  | the image's noise in the dark pupil, SD |
| 156 | f32 | `found_lid_upper_mm` | mm |  | upper lid from the pupil's center, as found |
| 160 | f32 | `found_lid_lower_mm` | mm |  | lower lid from the pupil's center, as found |
| 164 | u16 | `found_rays` |  |  | how many points of the pupil's edge were used |
| 166 | u8 | `came` |  |  | 1 if this eye's image of this pulse came |
| 167 | u8 | `fine_mark` |  |  | the live mark of fine, as sent; see marks |
| 168 | u8 | `coarse_mark` |  |  | the live mark of coarse, as sent; see marks |
| 169 | u8 | `judged_fine_mark` |  |  | what the image itself says of fine, though it came late; late: nobody looked |
| 170 | u8 | `judged_coarse_mark` |  |  | what the image itself says of coarse, though it came late |
| 171 | u8 | `said_by` |  |  | 1 measured, 2 inferred |
| 172 | u8 | `lamp` |  |  | lamp number |
| 173 | u8 | `barcode` |  |  | the barcode line as this camera read it: 0 low, 1 high, 2 unknown |
| 174 | u8 | `blink_padded` |  |  | 1 from blink_pad.before_ms before a judged blink to blink_pad.after_ms after it |
| 175 | u8 × 1 | `reserved` |  |  | 0 |

**The two widths, `found_p1_sigma_px` and `found_p4_sigma_px`,** are the SD across of the shape that fitted: for P4 a round bell, for P1 the better of a
round bell and a blurred square (the square's own spread and its blur together). Where the eye turned during the exposure they have the spread of the streak in them too. The
judge takes the streak out before it holds a width to its limit, and no file has the streak's length: so its test of the width cannot be made again from a row (XY-111).

## The rig's time, and what it promises

A row has each time twice: **as it was sent**, on the rig's clock, bit for bit (`mid_ns`, `mid_error_ns`, `sent_ns`, `run`,
`sample_flags`), and **on this PC's own clock** (`mid_pc_ns`, `mid_pc_error_ns`, `sent_pc_ns`, each eye's `arrived_ns`). What the bits and
the error mean is in `docs/contracts/time-messages.md`. `sent_ns` is never before `mid_ns` and never runs backward, so it can differ by a
little from `sent_pc_ns` put on the rig's clock.

**For an analysis, use `mid_ns` only where `files.open(…).promised` is true.** There the middle of the exposure is within `mid_error_ns`.
`trusted` is the live flag alone, and it can be wrong just before a clock's being set was noticed. A reader of its own takes the same steps:

1. Of the rows with a sample (`sent` not 0), in order, find each one that follows a trusted one and is itself not trusted or has
   another `run`.
2. From each, take back the trust of every row whose `sent_pc_ns` is 1 s (1,000,000,000 ns) or less before that row's. A row sent
   exactly 1 s before is dropped too.

Nothing comes after a file's last second that could show a clock's being set in it. Where that matters, leave that second out too.

**`mid_pc_ns` is 0 for the first half second, and why.** A camera stamps each image on a clock of its own, and this PC knows only
when the image arrived, which is later by a delay that differs from image to image. What is known of that delay is how long the *quickest* image of
any half second takes (`image_delay_ms`, `docs/contracts/time-messages.md`). So the camera's clock can be placed on this PC's only after half a second of
images, and before that nobody can say the middle of an exposure, only when its image came (`arrived_ns`). It is so again after each `restarts`. The file
keeps what was known at the time. **Afterward it can be worked back**, and `files.open(…).middles` does, with its error:

1. For an eye, an exposure's middle on its camera's clock is `camera_ns + exposure_ns / 2`.
2. Take the count's first row with a `mid_pc_ns`. An earlier row's is that `mid_pc_ns` less the difference of the two rows' middles on the camera's clock.
3. Its error is that row's `mid_pc_error_ns`, and 0.02 ms for the two cameras, and 0.52 µs for each ms between: two clocks' rates differ by no more (ASSUMED,
   as in `time-messages.md`).

In a row with no sample (`sent` 0) all these are 0, the errors are unknown, and `lab_ns` is the first image's arrival, if one came.

**The lab's time.** `lab_ns` is this PC's calendar clock at the moment of `mid_ns`. **Where `sample_flags` has bit 2, or `sent` is 0, that
moment is the image's arrival, not the exposure's middle**: about half an exposure and the camera's delay later. A count's first half second is so,
and so is every row of a camera whose `image_delay_ms` nobody measured (above, and `time-messages.md`). `lab_error_ns` is the lab clock's largest
error (`most_ns` of the last `lab_clock` line) while it is synchronized, plus `mid_pc_error_ns` where `lab_ns` is not an arrival, for that
moment's place on this PC's clock; an arrival is this PC's own moment. Unknown while the clock is not synchronized or nobody knows how it stands,
and on a Mac. How that clock stood is told in the events, `lab_clock`: at the opening, when it became synchronized or no longer was, and once a
minute (`lab_clock_every_s` in the settings file). To place a session among
other recordings there are two ways: the barcode line, `barcode` in every row, and `lab_ns`. `live.json`'s `barcode` says which of
the camera's bits the line is (`line_bit`), whether it is `inverted`, and when the camera reads it, `read_at`: `ns` from the start of the exposure and `error_ns`,
plus or minus. Each is null where nobody has said; `read_at` is whole or null, since a time without its error is not known. `protocol` names
the frame the line carries (`barcode_protocol` in the settings' file), null where nobody has said; what wl-sync's frame is, is wl-sync's to say.

## `exchanges.bin`, 40 bytes a record

Every answer of the rig's to a question of ours, ten a second, also one with times no exchange can have. **With them and `mid_pc_ns`
the rig's time can be worked out again** where `mid_ns` is wrong or has no promise: in the first second, after a clock was set, or
by a better rule than ours. In one exchange the rig was ahead of this PC by no more than `received_ns − asked_ns`, and by no less
than `answered_ns − came_ns`.

| Offset | Type | Column | Unit | Clock | Meaning |
|---|---|---|---|---|---|
| 0 | i64 | `asked_ns` | ns | pc | when the question left |
| 8 | i64 | `received_ns` | ns | rig | when the rig had it |
| 16 | i64 | `answered_ns` | ns | rig | when the rig's answer left |
| 24 | i64 | `came_ns` | ns | pc | when the answer came |
| 32 | u32 | `sequence` |  |  | the question's number, rising by 1: one that is missing had no answer |
| 36 | u8 | `offer` |  |  | 0 used, 1 refused: no exchange can have these times, 2 used, and all before it dropped: a clock was set |
| 37 | u8 × 3 | `reserved` |  |  | 0 |

A session with no rig to ask has the file, empty.

## `patches.bin`, 2344 or 4648 bytes a record

One record for each row in which P1 or P4 was found in either eye, believed or not, in the order of the rows. `row` says which.
A P4 that was believed, fitted again from its patch, lands where the row says it was, within 0.002 pixel.

**A pixel is a `u8` where both cameras send 8 bits, and a `u16` where either sends more** (decided per camera, the PI 2026-12-13): every
bit the camera sent is kept, a 10-bit camera's values from 0 to 1023. `storage.json`'s `patches` says which: its columns, as for any
binary file, and `bits`, `{"left": 8, "right": 10}`, each camera's. The table is the `u8` one; in the other each patch is `u16 × 24 × 24`,
little-endian, from offset 40 on, and a record is 4648 bytes. **The finder sees 8 bits whatever the camera sends** (the top 8 of each
pixel), so the rows' positions do not change with the depth; the patches and the video keep the rest.

| Offset | Type | Column | Unit | Clock | Meaning |
|---|---|---|---|---|---|
| 0 | u64 | `row` |  |  | which row of live.bin, from 0 |
| 8 | u64 | `pulse` |  |  | that row's pulse |
| 16 | u32 | `run` |  |  | that row's run |
| 20 | u8 × 4 | `reserved` |  |  | 0 |
| 24 | i16 × 2 | `left_p1_at` | px |  | column and row in the image of the patch's first pixel; -1 no patch |
| 28 | i16 × 2 | `left_p4_at` | px |  | the same, around P4 |
| 32 | i16 × 2 | `right_p1_at` | px |  | column and row in the image of the patch's first pixel; -1 no patch |
| 36 | i16 × 2 | `right_p4_at` | px |  | the same, around P4 |
| 40 | u8 × 24 × 24 | `left_p1` | gray level |  | 24 rows of 24 pixels around P1 as found |
| 616 | u8 × 24 × 24 | `left_p4` | gray level |  | 24 rows of 24 pixels around P4 as found |
| 1192 | u8 × 24 × 24 | `right_p1` | gray level |  | 24 rows of 24 pixels around P1 as found |
| 1768 | u8 × 24 × 24 | `right_p4` | gray level |  | 24 rows of 24 pixels around P4 as found |

## `video/`

One file for each minute and eye, as records of `docs/contracts/raw-video.md`, every image whole and as it came. A new file
also begins when the pulse count starts over. Beside it, its description: `images`, `bytes`, `crc32`, `restarts`, and of the first
and last image the frame number, pulse, the camera's time, the time of arrival on this PC and the lab's time with its error. `kept` is
`"yes"` for a file that stays, and `"for now"` for one that may still be let go (below). Each image keeps its camera's depth and layout,
`bits` and `pixel_format` in its own header (`raw-video.md`), and `pixel_format` is in `live.json`'s cameras.

**Full** keeps every image. **Condensed** keeps both eyes' first and last 2 minutes, and 0.5 s to both sides of every pulse at which
either eye had a live mark that is not good or no sample was sent. And two kinds of image **that nothing the tracker sees has a part in**,
so that what it did not lose can be checked as well as what it did (the PI, 2026-12-13), both for both eyes alike:

- **One image every `condensed_every_ms`** (100 if the settings' file leaves it out): the image of each pulse that is a whole multiple of
  `every_pulses` from the recording's first, `every_pulses` the rate times `condensed_every_ms`, rounded, at least 1. Arithmetic, on the
  pulse alone. One that nothing else keeps is written to files of its own, `left-every-0001.ximg` and the same beside it, with `kept` "yes"
  and `rule` "every", numbered like the others, and none is ever let go; one that is kept anyway stays where it is. Read them with
  `video(eye, every=True)`. An image that came with no pulse of its own (`no_row`) is never one of them.
- **An audit stretch** of `condensed_audit_s` (2) out of every `condensed_audit_every_s` (60): by the lab's clock, the first row whose
  `lab_ns` lies in the first `condensed_audit_s` of a span of `condensed_audit_every_s` counted from 1970 begins one, once in each span, and
  it holds as many pulses from there as `condensed_audit_s` at the rate, for both eyes. A row with no lab time begins none. Each has its
  line in the events, `audit`, with the `run`, `restarts` and `pulse` it begins at and `pulses`, how many; its images are in the ordinary
  files, kept for good. **An image is an audit image if its pulse lies in a stretch an `audit` line names, and a loss image otherwise**;
  `Session.condensed_keeps()` reads it so, and `Session.audits()` gives the stretches.

All of them are settings of the settings' file. `condensed_audit_s` 0 has no stretches; `condensed_audit_s` longer than
`condensed_audit_every_s` is refused. `video` in `live.json` has the numbers, `video.condensed` with `every_ms`, `every_pulses`,
`audit_s`, `audit_every_s` and `audit_pulses` among them. The rest is written too,
in files of up to 10 s, each removed once that eye's video is 2 minutes past it, whatever is kept after it: every later image of
the eye, written or refused, says how far it has come. Until a session ends, nobody knows which 2 minutes are its last. An eye
whose camera goes silent leaves its last such files until the session ends, and after `video_stopped` the last 2 minutes are
counted back from the stop. Numbers
missing from the files are those. Full may become condensed during a session; what is already written stays. Back is refused.
**Only the video is condensed.** Rows and patches are kept for every image.

An image that belongs to no row (one eye's count slipped, or it came more than 256 pulses after the other eye's) is in the video
all the same, and `no_row` in the events counts it.

## Packed video, `.ximz`

What `xeyes-copy` makes of an `.ximg` file: the same bytes, every one, in about half the room. Written by `src/packed.hpp`, read by
`wl_xeyes/packed.py`; `files.open(…)` reads either kind alike. **The description beside it speaks of the unpacked file:** `bytes` and
`crc32` are the `.ximg`'s, as they were taken while it was recorded.

A file is zstd frames one after another (RFC 8878), each with its unpacked size and zstd's own checksum in it. Each frame stands alone and
holds one block. `zstd -d` gives the blocks, not yet the video. A block, little-endian:

| Offset | Type | What |
|---|---|---|
| 0 | u8 × 4 | `XIMZ` |
| 4 | u16 | version: 0 for records of `raw-video.md`'s version 1, 1 for those of its version 2 |
| 6 | u16 | `n`, how many images, at most 32; **0: what follows is bytes as they were**, for whatever is not whole images of one size, such as a killed program's last, cut one |
| 8 | u16, u16 | the first one's width and height in pixels, and the others have as many pixels; 0, 0 with `n` 0 |
| 12 | u32 | `size`, the bytes of the `.ximg` file that the block holds, at most 128 MiB |
| 16 | u8 × `size` | with `n` 0: those bytes. The block ends here |
| 16 | u8 × 48 × `n` | the images' headers, as they are in `docs/contracts/raw-video.md`; 72 bytes each in version 1 |
| | u8 × `p` | the picture they have in common: the mean of the `n` images, byte by byte, rounded |
| | u8 × `p` × `n` | each image less that picture, byte by byte, modulo 256 |

`p` is an image's bytes of pixels: width × height in version 0, and in version 1 `size` / `n` less 72, whatever the pixels' depth and
layout, since a deeper image's bytes are taken one by one like any other's. Every image of a block has the same header size and as many
bytes. A version 1 block with `n` 0 is refused: bytes as they were are always version 0.

**To unpack:** for each image its header, then its differences plus the common picture, modulo 256. Why this way and why zstd:
`docs/measurements/dev-mac/2026-12-12-compress.md`, on simulated images; real ones may pack better or worse.

## On the lab's storage

`xeyes-copy` gives each recording's storage folder a place there, with the same names beneath:

```
<lab's storage>/xeyes-lab-storage.json     made once, by a person: `xeyes-copy --mark`. Without it nothing is copied or removed
<lab's storage>/<path>/
    storage.json                           as on the recording PC, and `copied`
    patches.bin                            as it was, byte for byte
    video/left-0001.ximz                   packed
    video/left-0001.json                   as it was, and `packed`
```

**A name that ends in `.part` is not a copy.** Every other file there has been read back from that storage, unpacked and compared with the sum
that was taken while it was recorded, before it got its name.

- `storage.json`'s **`copied`**: `whole`, true once every file of the recording is there and was checked, and `lab_ns`, when that was; `patches.bin`
  with its `bytes`, `crc32` and `sum_taken`; `program`. **Until `whole` is true the rest is still on the recording PC.** On the PC there is no
  `copied`.
- A description's **`packed`**: `file`, `bytes` of the packed file, `form` and `version` of the packing (that of its blocks of images: 1 for raw video
  of version 2, which is all the tracker writes now, and 0 for version 1, as "Packed video" says), `checked_lab_ns`, `program`, and
  `blake3`, the packed file's sum as it was read back from the lab's storage. `copied`'s `patches.bin` has its `blake3` too. `recordings.json` takes them.
- **`sum_taken`: "when it was copied"** stands where a killed program left a file without a sum: its last video files, which have a description
  without `images`, `first` and `last`, and its `patches.bin`. Their copies were compared with two readings of the original. Whether the
  original was whole, nobody knows. `closed` stays null there too.

**On the recording PC** stay `storage.json`, the descriptions, and `copies.jsonl`, one line for each thing done, with `lab_ns`: `checked` with `file`, `bytes`
and `stored_bytes`; `kept` with `file` and `why`; `stopped` with `why`. A file that is not there and has a `checked` line is on the lab's storage.

**Who may have a recording.** While a recorder writes it holds a shared lock (`flock`) on the recording's storage folder and on the storage root,
from before the first file until after the last. `xeyes-copy` wants the recording's folder for itself, and does nothing while anybody holds
a shared lock on it, on a numbered recording beside it, or on a folder above it on the same drive. **The system lets a lock go when its program ends, however it ends**:
so `closed: null` with no lock is a killed recording, and is copied like any other.

## `events.jsonl` and `settings.jsonl`

One JSON object a line, with `lab_ns`, `run`, `pulse` and `event`. A reader passes over what it does not know. Today:

| `event` | Further fields | When |
|---|---|---|
| `opened`, `closed` | `video`: full or condensed; `opened` also `hours_left`, for each of the two | Start and end |
| `run` | `why`: "the recording began", "the pulse count started over" or "the rig's clock turned out to be another" | The first pulse of a new run number |
| `absent` | `first`, `last` | Pulses that have no row |
| `no_row` | `eye`, `count`, `first`, `last` | Images that have none, at most one line a second |
| `condensed`, `refused` | `who`, `why`, `value` | Full became condensed; the way back was asked for |
| `video_stopped`, `patches_stopped` | `who`, `why`, `value`; `left_from`, `right_from` (pulses); `from_row` | Someone, or something, stopped them |
| `space_low` | `why`, `value` | The drive has room for less than an hour more |
| `cannot_write`, `writing_again` | `file`, `why` | A disk that is full, a folder that is gone |
| `rows_lost`, `patches_lost`, `video_lost`, `notes_lost`, `exchanges_lost`, `not_noted` | `count`, and `eye` for video | Could not be written, since the last such line. `notes`: events and settings. `not_noted`: what the program had to say of an image or a sample while the recorder stood still |
| `lab_clock` | `state`: "synchronized", "not synchronized" or "unknown"; `offset_ns`, `error_ns`, `most_ns`, or null | How this PC's calendar clock stands, below |
| `opened_by`, `closed_by` | `who` | A person asked for it at the console |
| `lamp_level` | `value`, W/m² at the eye | The lamp's level for the whole session. No such line: no lamp was asked |
| `automatic` | `value` 1 or 0, `who` | Suggested settings are taken up between trials without asking, or no more |
| `lamp_dim_band` | `value`, `who`; `why` for one asked before this recording | A person changed how far above `lamp_dim_part` P1 must be back before `lamp_dim` ends (`warn`, [control.md](control.md#the-lamps-warning-warn)). Asked while the recording was open, at once. Asked while the session was not recorded since a restart, only the last band asked, in the recording it goes on in, after `restarted`, with "asked while the session was not recorded since a restart: the last of N, asked from lab_ns A to B" in `why`. One no recording could take is in `lamp_dim_band.<lab_ns>.json` beside the recordings: `format` "xeyes-lamp-dim-band", `version` 1, `event` "lamp_dim_band", `after` (the highest-numbered recording then), `lab_ns`, `value`, `who`, `asks`, `first_lab_ns`, `last_lab_ns`. DONE never lists a half-written one. The band in force at a recording's start is not written (XY-077) |
| `worse_since_change` | `why` | At least twice as many samples are lost since the settings changed. The ones before are offered. Again in the first lines of a recording begun while the offer stands |
| `not_taken_up` | `why` in words | What a restart could not take up from before, as `state` says it: the settings, the lamp's level, or the lamp warning's band; and a `lamp_dim_band` of the settings' file that was narrowed. The first lines of every recording while it is shown ([faults.md](faults.md)) |
| `restarted` | `why`, `value`: how many restarts, `who` if somebody asked for it | A recording that goes on with a session after its program stopped ([faults.md](faults.md)). Not its first line: after the recorder's own first lines (`opened` and those it writes with it), this program's come in this order: `lamp_level` if a lamp was asked, each `not_taken_up`, `worse_since_change` if that offer stands, then `restarted`, then the last `lamp_dim_band` asked while it was not recorded. Lines of the images, such as `run`, may fall between them |
| `camera_lost`, `images_dropped`, `lamp_dim` | `eye`, `why` in words | A camera gave no more images; more than 1% of them did not come, over 10 s; P1 is less bright than 0.7 of what it was (`lamp_dim_part` in the settings' file), and `lamp_dim` is held while it stays below 0.7 plus `lamp_dim_band` (0.05). Its `fault_over` comes when P1 is back at that or above, is found in fewer than a quarter of that eye's images, or the camera is lost; or when the lamp's level or the speed is set again. A restart does not end it, and an eye without images holds it (XY-072, [control.md](control.md#the-lamps-warning-warn)). `lamp_dim` without an eye: neither shows P1 at all. Judged at the once-a-second look and whenever the console's `state` is asked: **every warning shown is recorded** (PI, 2026-12-13), however briefly |
| `cameras_apart` | `why` | The two cameras put one exposure at two times, or started a count on different triggers (`faults.md`). Those rows have flag bit 0 off |
| `console_silent` | `why` in words, `value`: seconds, `pulse`: the newest as it began | This program's console went unanswered for at least 5 s in one stretch: past the time after which `xeyes-run` would answer `state` for it (its `--answer-within`, if left out). Whether a request came meanwhile, or an `xeyes-run` was there to answer it, is not known here. Samples went on. Written once it answers again. **Only one unbroken silence is recorded, and xeyes-run warns of one request's wait:** a wait split across turns of the console's loop is shown and not recorded, such as a `tick` that stalls 3.9 s followed by an answer that takes 1.5 s, or a backlog of requests from two consoles (XY-076) ([faults.md](faults.md)) |
| `fault_over` | `why`: which of the four above; `eye` | It is so no more. A fault that is there when the recording begins has its line at the first look or `state` after that, within a second; one that lasts to the end has no `fault_over` |
| `camera_temperature` | `eye`, `sensor_c`, `board_c`, `powered_s` (since the camera was powered), each null where the camera does not say | At the opening, then every `temperature_every_s` of the settings' file (60 if left out, at least 1). A camera that says nothing has no line |
| `pc_temperature` | `cpu_c`, the warmest of the processor's sensors (its thermal zones, and hwmon's k10temp or coretemp; read on a made-up `/sys` only, XY-062); `cpu_mhz_least`, `cpu_mhz_most`, of its cores now | The same. A PC whose system says neither has no line (a Mac) |
| `eye_box` | `pulses`, `left_exposures`, `right_exposures`, `mismatches`: its counts since it was started | At the opening and once a second, from a box that counts. As last read, so the rows' pulses may be ahead of it |
| `motors` | `slide`, `um`, `who`, `moved_lab_ns` | A slide was moved since the recording before: the first lines of the next one. Where it is now, nobody can read (XY-004) |
| `session_over` | `who` | wl-xcon said, as it closed this recording, that nothing more of the session will be recorded (`close` with `over`, `control.md`). After `closed_by`. Where no recording takes it, `session_over.json` does (below) |
| `camera_clock_set` | `eye`, `why`, `count`; `pulse`: the first image's | What this PC knew of that camera's clock was dropped at that image (the PI, 2026-12-21), and that image took its back end's step ("Which pulse an image is", above). `why` is one of these, word for word: "the camera's clock ran backward"; "the camera's clock ran backward or stood still while its count rose"; "the clock said triggers the count did not see, and the image came half a period or more sooner after its exposure than this camera's recent quickest: the camera's clock was set forward"; "the camera gave no time of its own with these images: each took its back end's count"; and, only for a camera whose `image_delay_ms` is known, "an image came sooner than any image can: the camera's clock was set", "its images came later than its clock allows, for half a second together: it was set, or ran off" and "no image for more than 2 s by the camera's clock: its rate to this PC's is learned again" (this last says the clock was not seen set, and has no `count`). **One line for each run of images in a row of one eye with the same `why`**, `count` of them, written when that eye's next image says something else, when its count starts over, when the recording changes or when the camera ends: a clock that stands still costs one line. Its `lab_ns` is when the run's first image came, its `run` that image's count's (or, if the rows have not come to that count 2 s later, theirs then). Its `mid_pc_ns` is 0 for about half a second after. **Its `camera_ns` from there on is on another footing**: a reader that compares `camera_ns` with the pulses starts again at that image |
| `trigger_unsure` | `eye`, `why`, `count`: how many images in a row; `pulse`: the first image's; `value`: the largest of their steps, each from that eye's image before, in trigger periods by its camera's clock | Its camera's clock could not say which trigger each of these images belongs to. `why` is one of four, word for word: "the camera's clock could not say which trigger these images are: each took its back end's count"; "after more than 250 periods without an image the count disagreed with the camera's clock: the whole periods between this PC's two arrivals were taken, which the clock agreed with"; "after more than 250 periods without an image the count disagreed with the camera's clock, and the arrivals could not say: the clock's place was taken, within 500 periods"; or, one line, 32 images after the image it names, "the first image after more than 250 periods without one came half a period or more later than this camera's quickest since: it, and this count's images after it, may stand a trigger late" ("Which pulse an image is", above). **One line for each run of such images in a row of one eye**, written as `camera_clock_set`'s are: a clock that cannot be read costs one line, not one an image. Its `lab_ns` is when the run's first image came, its `run` that image's count's (or, if the rows have not come to that count 2 s later, theirs then) |

**`lab_clock`** is what the system itself says, on Linux the kernel's own count (`adjtimex`, read and never set; [its page](https://man7.org/linux/man-pages/man2/adjtimex.2.html),
2026-12-13): `offset_ns` is what the clock still has to be moved by, `error_ns` the estimated error (`esterror`) and `most_ns` the largest (`maxerror`). It is looked
at once a second, so a change is told at most that late. **"unknown" is never "fine":** it stands on a Mac, and wherever the system does not say, with three nulls.
The time service must keep the kernel's count up; that chrony does so only with its `rtcsync` setting is UNVERIFIED, and is tried with the tracker PC's recipe (XY-001).

**As the drive fills** the recorder takes these steps itself, with `who` "automatic" and in `value` the hours of video left: `space_low`, `condensed`,
`video_stopped`, `patches_stopped`, in that order, each once and never back. Rows are written to the last byte. When each is due is in
`live.json`'s `space` (`SpaceLimits` in `include/xeyes/space.hpp`). The room it goes by is what the drive has free less what waits in
memory to be written there, so that what is kept for the rows after `patches_stopped` is theirs. `patches.bin` is closed once
the rows measured before `patches_stopped` are written, and the video files once `video_stopped` is: a drive may keep room for a
file that is open.

Anything else that is worth a line is added by name (`Recorder::event`), with `why`, `value`, `eye` and `who` as needed.

A setting's line: `{"lab_ns":…,"run":…,"pulse":5210,"setting":"p4_min_snr","eye":"left","was":8,"is":10,"who":"…",
"number":15}`. `pulse` is the first one it holds for, in both eyes, and `number` what the rows' `settings` say from that pulse on; a
change of several settings has a line for each, with the same two. `who` is a person or "automatic". If the pulse count starts over
before that pulse, the change holds from the new count's start, and the rows' `settings` show it. The settings at the start are in `live.json`, under `eyes`.

## How it ends, and how it may not

`live.json` and `storage.json` are written when the session opens, with `"closed": null`, and again when it ends, with the size
and CRC-32 (zlib's) of every file beside them. A video file's are in its own description. So:

- **`closed` is null:** the program was killed, or could not write everything. Every whole row, record, image and line still
  reads. Rows are held back until no blink can still reach them, about 0.3 s at 1000/s, so a killed program's `live.bin` ends that
  much before its video.
- **What could not be written** is counted in `rows_lost` and its like, in the events, and by the program on stderr. The program never
  waits for a disk: what does not fit in memory while the disk stands still is dropped and counted, and writing goes on when it can.
- The two ends are apart on purpose: a storage drive that goes away leaves a whole, closed `xeyes/`.
- **A description is written after its video file is on the drive** for the files that end with the recording, and for one cut at its
  front: those are synced first, and a file that cannot be is left with none, as a killed program's would be. A file finished during the
  session is described without that, for now (XY-061).

**`session_over`** is wl-xcon's word that the session is over; the recording that has it is its last. `DONE` (below) is written by the copy
tool once that recording and every one before it are whole on the lab's storage, never by the recorder: until then, a session may still be going
on, or its files may still be on their way.

## `DONE` and `recordings.json`

`<session>/xeyes/DONE` is **wl-xpreproc's DoneMarker, version 1**: YAML, and its presence means the session is over and every file of it is on the
lab's storage, checked. `<session>/xeyes/` travels to the lab's session storage like every system folder, and wl-xpreproc's watcher reads `xeyes/DONE`
(answered 2026-12-13, A13). `xeyes-copy --session <session>/xeyes` writes both files (the PI, 2026-12-13), at the end of a run that copied every
recording of the session it found and kept nothing back, and only if:

- **wl-xcon has said the session is over**: the highest-numbered recording that began, the one with a `live.json`, has a `session_over` line in its
  `events.jsonl`, **or `session_over.json` covers it**. Without either a session may yet go on, under the next number. The copy says why it wrote
  none, and ends with 1.

**`session_over.json`** is wl-xcon's word where no recording can take it: `close` with `over` while the session is not being recorded, after a restart
that has not recorded it again or while no tracker runs (`faults.md`), or when the recorder had no room left for the line. The tracker writes it, and
while none runs `xeyes-run` has `xeyes-track --session-over` do so, as a process of its own. Under a name of its own first, synced, then renamed, and
the folder synced. It counts for every recording up to `after`, the highest-numbered folder there was as it was written: a recording begun after it
needs its own `session_over` line. `DONE` lists it like any other file.

| Key | |
|---|---|
| `format`, `version` | `"xeyes-session-over"`, 1 |
| `event`, `who` | `"session_over"`, and who said it, as in the line |
| `after` | the highest recording number there was |
| `lab_ns` | when it was written, by the PC's calendar clock |
| `by` | which program wrote it, and why no recording took it, in words |
- **every recording that began is whole on the lab's storage**: it was among those this run copied, by its `recording` id, and its `storage.json`
  there has `copied.whole` true. None is being recorded, and no file of it stayed on the recording PC.
- **there is no `DONE` yet.** It is written once and never again, nor changed: under a name of its own first, `DONE.<random>.part`, made to disk,
  then given the name `DONE` by a second link that fails if the name is had, and the first taken away. A reader that sees `DONE` sees all of it.
  A `.part` left by a stopped program is no `DONE`. **A `DONE` that is there, whoever wrote it, is left as it is**: one written in error is taken
  away by a person, never by a program.

**Order.** `recordings.json` first (under a name of its own and renamed, so whole or not at all), and then `DONE`, last, once every file it lists is in
place. `DONE` lists `recordings.json` like any other file.

### `DONE`

Exactly these keys, in this order, as wl-xpreproc's `DoneMarker` has them:

| Key | What |
|---|---|
| `schema_version` | `1` |
| `system` | `xeyes` |
| `transfer_finished_at` | when it was written: ISO 8601, in UTC with its offset (`2026-12-13T14:08:14.104341+00:00`), never without a zone |
| `files` | a list of `{path, bytes, blake3}` for **every file in `<session>/xeyes/`** but `DONE` itself, in the order of their paths |

`path` is relative to `<session>/xeyes/`, POSIX, never absolute and never holding `..`; `blake3` is the lowercase hex of the whole file (the 32 bytes
of the standard output). The copy writes the YAML itself, strings in double quotes, so a hex sum is never read as a number. Anything in the folder
that is no file (a link, say) stops `DONE`, and it is said: wl-xpreproc frees the folder only when every file is listed.

### `recordings.json`

What the first `DONE` of Task 12b held, unchanged in content, with `format` `"xeyes-recordings"` (it was `"xeyes-done"`):

| Field | What |
|---|---|
| `format`, `version` | `"xeyes-recordings"`, 1 |
| `session` | the session's id, as the recordings' `live.json` say it; null if they name none |
| `lab_ns`, `program` | when it was written, by which program |
| `sums` | in words: BLAKE3 (the 32 bytes of its standard output, in lowercase hex) of each file's bytes as they lie |
| `session_folder` | where the session's `xeyes/` folder was, on the PC that wrote it |
| `storage` | `root` and `id` of the lab's storage, as its `xeyes-lab-storage.json` says |
| `recordings` | **one for every number from 1 to the highest folder**, in order, also those that hold nothing |

A recording's entry has `number` and `state`, and `why` in words where it is not `"whole"`:

- `"whole"`: `recording`, its id; `closed`, false for one whose program was killed; `session_files`, each file of `<session>/xeyes/<n>/` and of the
  folders in it by its path from there, with its `bytes` and `blake3`; and `stored`, with `path`, the recording's folder under the storage root, and
  `files`: `patches.bin` and each `video/*.ximz`, **the packed file as it is stored, not the video it unpacks to**, with `bytes` and `blake3`.
- `"missing"`: there is no folder of that number. None was begun under it, or it was taken away; the next recording took the number after it all the same.
- `"empty"`: its folder holds no `live.json`. Its program stopped before the recording began, and nothing of it is on the lab's storage.

**A killed recording** is whole like any other once it is copied: its `closed` is false, and its sums are of what its files held when `DONE` was
written, which is what was copied. Whether its last bytes are all that the program meant to write, nobody can tell, `DONE` or not.

**What is summed, and what not.** `DONE` lists every file in the session's folder, as it is. `recordings.json` adds, on the lab's storage, only
`patches.bin` and the packed video, the files a recording's measurements are in. The descriptions there (`video/*.json`) and `storage.json` are not:
a later run of `xeyes-copy --keep` writes them again (XY-055). **Each sum on the lab's storage is the one taken when that file was read back after its
copy**, in this run or an earlier one, as long as its size there is the one it had then; only a file with no such sum is read now. So a stored file
damaged since without a change of size keeps the earlier sum in `recordings.json`, and only a reading of every byte, as `check_done` does, finds it.
**`DONE` never lists an unfinished file**: a `DONE.<hex>.part`, `recordings.json.<hex>.part` or `session_over.json.<hex>.part` that a killed program
left is taken away before the sums are taken, and one left beside a `DONE` that is there is taken away if it is that same file under its first name.
`files.check_done(session, storage)` sums every file again in Python and says what differs: a file `DONE` lists that is not there, a file in the
folder that `DONE` does not list, and each sum of `recordings.json`.

## Size

Sums, not measurements; video for the example camera, 800 × 620 pixels, 8 bits, not packed. A camera of more bits doubles `patches.bin`, to
8.4 and 16.7 GB, and its video's pixels by what `raw-video.md` says of its layout: 10 bits packed is 1.25 times, 16 bits twice.

| One hour | at 500/s | at 1000/s |
|---|---|---|
| `live.bin` | 0.79 GB | 1.58 GB |
| `exchanges.bin` | 1.4 MB | 1.4 MB |
| `patches.bin`, something found in every image | 4.2 GB | 8.4 GB |
| Full video, both eyes (**bursts only**: real sessions record condensed, PI 2026-12-13) | 1.79 TB | 3.57 TB |

The drives are 4 TB per eye (PI, 2026-12-13): full video fills one in about an hour at 1000/s, which is why a session records condensed and full is
for short bursts in testing and development.

Condensed video depends on the animal: 4 minutes of every session, and 1 s and more for each blink or loss. At 1000/s a minute of
both eyes is 59.5 GB. On top of what an animal costs, the images that nothing the tracker sees chooses: with the settings' defaults
one image in 100 at 1000/s (1 in 50 at 500/s) and 2 s of every 60, 0.043 of full video (0.053), 155 GB an hour at 1000/s, 95 at 500/s.
Beside the 0.21 the design reckons for losses (XY-030), that is 21% more at 1000/s and 25% at 500/s, a little less where a stretch falls
on a loss. The recorder counts both in the hours it says are left.
