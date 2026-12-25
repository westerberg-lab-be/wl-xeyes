# The live sample, byte by byte (format version 1)

What an eye tracker sends wl-xcon for every image pulse: both eyes, when, and an honest "good" or "not
good, because". wl-xgaze fills it, and so does wl-xcon's adapter for OpenIris. **wl-xcon owns this format
once it adopts it; until then this file governs.**

- Written by `pack` and read by `unpack`, in C++ (`include/xgaze/live.hpp`) and Python
  (`wl_xgaze/live.py`). Both accept and refuse the same bytes.
- Examples: `tests/golden/live-v1/`, each as `<name>.bin` and as `<name>.json` (the same values by
  name, NaN as `null`). `tools/make_golden.py` writes them; `--check` compares. A `.json` that does not name
  `pulse_mark` is of a message that states none: 0 for both eyes of every sample. The three `pulse_*` files state it.
- The tables below are read by `tests/test_live.py`. A table and the code cannot disagree.
- Ours, from the design's §5. Nothing here comes from OpenIris's message.

## The message

One header, then 1 to 5 samples, **newest first**: 48 + 136 × samples bytes, 184 to 728. Little-endian,
no padding beyond what is shown. `f32` is IEEE 754 single precision. One message is one UDP datagram.

A tracker sends one message for each new sample, with the 4 samples before it, so up to 4 messages lost
in a row cost nothing.

### Header, 48 bytes

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | 4 bytes | | `XEYE` |
| 4 | u16 | | format version, 1 |
| 6 | u8 | | samples in this message, 1-5 |
| 7 | u8 | `tracker` | 1 wl-xgaze, 2 OpenIris through wl-xcon's adapter |
| 8, 10, 12 | 3 × u16 | `version` | the tracker's program version; 0.0.0 not stated |
| 14 | u16 | `setup` | setup number; 0 not stated |
| 16 | u32 | `settings` | settings number; 0 not stated |
| 20 | u32 | `run` | run number, drawn at random when the program starts, so a reader sees a restart |
| 24 | u16 | `rate_hz` | images per second, as set; 0 not stated |
| 26 | u16 | | reserved |
| 28, 32 | 2 × f32 | `um_per_px` | µm at the eye per pixel, left, right; NaN not stated |
| 36 | u32 | `optical_setup` | the optical setup's id, as `live.json` has it (`xeyes-files.md`); 0 not stated |
| 40 | i64 | `sent_ns` | time sent, ns, on the rig's clock |

### Sample, 136 bytes

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | u64 | `pulse` | pulse count |
| 8 | i64 | `mid_ns` | middle of the exposure, ns, on the rig's clock |
| 16 | u32 | `error_ns` | that time's error, ± ns; 4294967295 unknown |
| 20 | u16 | `gap` | pulses with no sample since the last one; stops at 65535 |
| 22 | u8 | `barcode` | barcode line: 0 low, 1 high, 2 unknown |
| 23 | u8 | `flags` | bit 0, the two eyes are in step, so vergence may be used: off with one eye missing, where the two cameras put this exposure at two times, and for the rest of a count whose two cameras started it on different triggers (`docs/contracts/faults.md`); bit 1, the clock is trusted; bit 2, the time is arrival time |
| 24 | eye | `left` | left eye, 56 bytes |
| 80 | eye | `right` | right eye, 56 bytes |

### Eye, 56 bytes

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | u8 | `fine_mark` | mark of the fine signal |
| 1 | u8 | `coarse_mark` | mark of the coarse signal |
| 2 | u8 | `said_by` | who says so: 1 measured, 2 inferred |
| 3 | u8 | `lamp` | lamp number; 1 |
| 4, 8 | 2 × f32 | `fine` | P1 − P4, x and y, px |
| 12, 16 | 2 × f32 | `coarse` | pupil − P1, x and y, px |
| 20 | f32 | `fine_confidence` | 0 to 1 |
| 24 | f32 | `coarse_confidence` | 0 to 1 |
| 28 | f32 | `pupil_mm` | pupil, long axis, mm |
| 32 | f32 | `lid_upper_mm` | upper lid from the pupil's center, mm, up positive |
| 36 | f32 | `lid_lower_mm` | lower lid from the pupil's center, mm, up positive |
| 40 | f32 | `torsion_deg` | torsion, degrees; NaN until built |
| 44, 48 | 2 × f32 | `p1` | P1, x and y, px |
| 52 | u8 | `pulse_mark` | whether it is certain which pulse this eye's image belongs to: 0 not stated, 1 certain, 2 not certain ([below](#the-mark-of-each-eyes-pulse)) |
| 53 | 3 bytes | | reserved |

**Marks:** 0 good, 1 blink, 2 P1 lost, 3 P4 lost, 4 pupil lost, 5 late, 6 not believable, 7 no image.
6 is a signal that moved faster than an eye can, or the first value after 10 ms or more without a good one, which the next image has yet to agree with.
That next image must come less than 10 ms later, or it waits in its turn. So an ordinary blink or loss lasts one image longer; and while images
keep coming 10 ms or more apart, every one is marked 6 and there is no signal (the PI, 2026-12-24).
Fine 0 with coarse 4 can be a pupil not found, or one that a resting lid partly hides while P1 and P4 are clearly seen.

## The mark of each eye's pulse

Flag bit 1 and `error_ns` are the whole sample's. Where it is in doubt which pulse one eye's image belongs to, bit 1 is off for both eyes;
`pulse_mark` says which eye the doubt is about (asked for by wl-xcon, agreed on 2026-12-25).

**What is written:**

| Flag bit 1 | Why it is off | An eye with an image in the sample | An eye without one (marks 5 and 7) |
|---|---|---|---|
| on | | 1 | 0 |
| off | only that a pulse is in doubt | 2 if the doubt is about this eye, 1 if not | 0 |
| off | anything else (the clock is not trusted, or `mid_ns` is an arrival), **also when a pulse is in doubt as well** | 0 | 0 |

So 1 and 2 always mean that the clock is good: bit 1 would be on if no pulse were in doubt. **With one eye at 1 and the other at 2, `pulse` and
`mid_ns` are those of the eye at 1**; `error_ns` stays the whole sample's, and is wider than that eye needs. **A tracker run without an eye box writes 0 always**, and so do OpenIris's adapter and every
tracker from before 2026-12-25. wl-xgaze writes 0 always until it has the box (its plan's Task 18).

**How it is read:**

| Flag bit 1 | `pulse_mark` | |
|---|---|---|
| on | any | use the sample |
| off | 1 | use this eye |
| off | 2 | score this eye, and record it as marked: its position is as good as ever, its time may be off by one or more pulses |
| off | 0, or any other value | go by bit 1: do not use this eye |

This is about the time only: whether an eye has a position is said by its two marks, as ever. `pulse_mark` and `use_of`, in both languages, are
the two tables. `pack` and `unpack` do not compare the mark with bit 1: what does not fit the first table is still read by the second.

## What the values mean

- **The rig's clock** is the clock wl-xcon passes to its tracker's `poll(at)`, throughout. `at` is in
  seconds; here it is whole nanoseconds.
- **Pixels** are the image's, as the camera sent it, x right, y **down**, a pixel's center at an integer. With a sensor ROI
  the image starts where `live.json` says (`camera_read.roi`, `xeyes-files.md`): `p1` moves with it, `fine` and `coarse` do not.
  `um_per_px` turns them into µm at the eye. Lids are in mm and **up** positive.
- **The confidences are not probabilities.** `fine_confidence` is 1 − `p4_min_snr` × the image's noise ÷ P4's height, so it
  compares only within one `settings` number; `coarse_confidence` is 1 − the share of the pupil's edge that was hidden.
- **`optical_setup`** is the id of the optics and the lamp as the settings' file states them (`xeyes-files.md`, "What `live.json`
  says"): the same while nothing there changes, never 0 once all of it is stated. wl-xcon keeps a calibration under it, and a sample
  with another id is not to be read through that calibration. 0, not stated, is all OpenIris's adapter can send.
- **P1 travels too**, so a reader can rebuild P4 (`p1 − fine`) and the pupil's center (`p1 + coarse`).
- **The pulse count only rises within a run.** A tracker whose count starts over draws a new run number, and so
  does one that finds the rig's clock to be another.
- **How far to believe a time** is said by `error_ns` and flag bits 1 and 2 together, and only bit 1 is a promise:
  [time-messages.md](time-messages.md#what-a-sample-says) has every case. wl-xgaze never sets bits 1 and 2 at once, and the error is
  unknown exactly when bit 2 is set. Times never run backward within a run. With bit 1 off, an eye may still be used if its
  [`pulse_mark`](#the-mark-of-each-eyes-pulse) says so.
- **`settings` changes between two pulses, for both eyes at once.** A message has one number, true of every sample in it: the first
  with a new number carries no older sample, so one lost right before a change is not sent again.
- **NaN means not measured, or not stated.** A NaN is always written `00 00 c0 7f`.

## What is refused

By `pack` and by `unpack` alike (Python raises `FormatError`; C++'s `pack` returns 0 and writes nothing,
its `unpack` returns nothing). A message is taken whole or refused whole.

1. A wrong magic, another format version, a count of samples outside 1-5, or a length that is not
   exactly the count's.
2. A number outside its list: `tracker`, `barcode`, a mark, `said_by`; and lamp 0.
3. Samples that are not newest first, each with a smaller pulse count than the one before it.
4. **A mark other than 0 beside a number.** Its two numbers are NaN and its confidence 0.
5. **A 0 mark without one.** Its two numbers are finite.
6. A confidence outside 0 to 1.
7. **Blink, P1 lost, late or no image on one signal while the other is good,** or beside a P1 position.
   They concern the whole eye. Losing P4 leaves coarse good; losing the pupil leaves fine good.
8. **An inferred blink.** Only a tracker that measured one says "blink".
9. An infinite number anywhere, or a `um_per_px` that is not above 0.

**Ignored when read, written 0:** every reserved byte, and bits 3-7 of `flags`. `pack` refuses those bits.

**A `pulse_mark` above 2** is refused by `pack`. `unpack` reads it as 0, not stated, and takes the message: it never costs a reader the sample.

## Reading it

`wl_xgaze.live.Reader` is the reference. It gives each sample once, oldest first, and counts:
- `lost`: the pulses between the samples it gave for which none came. A sample's `gap` says how many of
  those just before it the tracker itself had no sample for; the rest were lost on the way.
- `restarts`: new run numbers after the first. The count starts over with the run, and no pulse is
  counted lost across it.

It only goes forward. A message of the run before, arriving after the new run's first, is dropped. So is
an old message of this run, and a pulse already counted lost stays lost. A refused message raises and
changes nothing.

## Changing it

Any change to a size, an offset, a list or a meaning takes a new format version, new golden files in a
new directory, and the agreement of every reader. Putting a reserved byte to use takes one as well, unless
0 there means "not stated" and a reader that ignores it is still right. **`pulse_mark` came in that way** (2026-12-25): every reader agreed, the
format version is still 1, the golden files from before did not change by a byte, and one that skips it finds bits 0 and 1 off for the pair, as it
would without the mark.
