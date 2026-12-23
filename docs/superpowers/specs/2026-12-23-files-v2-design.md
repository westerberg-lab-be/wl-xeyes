# The recording files, version 2: design

**Status: proposed, not agreed.** 2026-12-23. Nothing here is built. wl-xpreproc reads these files, so it must agree first.

What it changes: [the files, version 1](../../contracts/xeyes-files.md), called "the contract page" below. What is not named here stays as that page has it.

**Labels.** CALCULATED = arithmetic from the format, not measured. PROPOSED = the choice made here. No timing in this document was measured.

## 1. In short

1. The stored name becomes `xgaze`. The program and the package stay `wl-xeyes` for now (§3).
2. A new event, **`eyes_compared`**, says for every count whether the two eyes stand on one trigger, which eye is behind, by how many triggers, and from which row. Silence never means "fine" (§4).
3. A new byte in each row, **`time_of`**, says whose exposure the row's time is (§4.4).
4. The tracker lines the two eyes up before it numbers anything, so "apart" becomes rare (§5).
5. A new byte for each eye, **`found_flags`**, says that P1 was chosen by a guess. Four warnings that were on the console only become events (§7).
6. A row stays 440 bytes. The two new things use bytes that version 1 kept free (§8).

## 2. Words

| Word | Meaning |
|---|---|
| trigger | One pulse that starts one exposure in both cameras |
| period | The time between two triggers: 2 ms at 500 a second |
| count | The rows from one start of the pulse count to the next. It is named by the recording's `number` and `restarts` |
| row | What is written for one `pulse` of a count. It holds one image of each eye |
| to come (`came`) | An eye's image reached the program and belongs to this row |
| together | In every row, both eyes' images are of the same trigger |
| apart | In every row, one eye's image is of a later trigger than the other's |
| behind | The eye whose count started late. See the next paragraph |

**What "behind by k" means, exactly.** That eye's camera missed k triggers before its first image. Its camera gave its first image number 0 all the same. So in row `p`, the eye that is not behind has trigger `p`, and the eye behind has trigger `p + k`. The eye behind was exposed **k periods later** than the other eye in the same row. To pair one trigger's two images, take row `p + k` of the eye that is not behind with row `p` of the eye behind.

## 3. Names

**The owner's decision, 2026-12-23:** session folder `xgaze/`, `"system": "xgaze"`, formats `xgaze-files` and `xgaze-recordings`. The other formats below follow by the same rule (PROPOSED), so that no reader meets two names in one session.

### What changes

| Stored string, version 1 | Where it is stored | Becomes |
|---|---|---|
| `xeyes/` | The session's folder, and every path that ends in it: `session_folder` in `recordings.json`, the console's `folder` in `open` | `xgaze/` |
| `system: xeyes` | `DONE` | `system: xgaze`. Its `schema_version` stays 1: that is the pipeline's own form |
| `xeyes-files` | `format` in `live.json` | `xgaze-files`, `version` 2 |
| `xeyes-recordings` | `format` in `recordings.json` | `xgaze-recordings`, `version` 2 |
| `xeyes-storage` | `format` in `storage.json` | `xgaze-storage`, `version` 2 |
| `xeyes-video` | `format` in a video file's description | `xgaze-video`, `version` 2 |
| `xeyes-packed-video` | `packed.form` in a packed video's description | `xgaze-packed-video` |
| `xeyes-session-over` | `format` in `session_over.json` | `xgaze-session-over`, `version` 2 |
| `xeyes-lamp-dim-band` | `format` in the lamp band's file | `xgaze-lamp-dim-band`, `version` 2 |
| `xeyes-lab-storage`, `xeyes-lab-storage.json` | `format` and the name of the file that marks the lab's storage | `xgaze-lab-storage`, `xgaze-lab-storage.json`, `version` 2 |
| `xeyes-improved` | `format` of a recording read again | `xgaze-improved`. It stays version 0 until it is agreed. Its rows take §4.4 and §7.1 too |
| `xeyes-files`, `xeyes-improved` | `publishes` in `wl.yaml` | `xgaze-files`, `xgaze-improved`, with a new contract page `docs/contracts/xgaze-files.md` |

### What stays, and why

| Stored string | Why it stays |
|---|---|
| `program.name`: `wl-xeyes` | It names the program that wrote the file. It changes when the package is renamed |
| `xeyes-copy`, `xeyes-track`, `xeyes-run` in `by`, `why` and `means` | They are programs a person can start. They change with the package |
| `XIMG`, `XIMZ` | They mark the video files' bytes. They do not carry the old name |
| `XEYE` | It marks the live sample, a contract of its own that is not changed here. It is not in any recording |
| Names of shared memory and of files being written | They are gone when the program ends |

**Version 1 is frozen.** Its contract page and its golden files (`tests/golden/files-v1/`, `tests/golden/deeper-v1/`) stay as they are. No real recording exists in it, so no reader needs both. A reader of version 2 refuses version 1.

**When the package is renamed,** the program names in the second table change as text. No reader may decide anything by them, so that is no new version.

## 4. Two eyes out of step

### 4.1 What the program knows, and when

| Moment | What it can know |
|---|---|
| The first image of a count | Nothing about the other eye, unless the eye box counts exposures (XY-003, not built) |
| After 32 images of each eye in that count | How far apart the two cameras' images arrive, in whole periods. This needs both cameras to have equal camera files |
| After a barcode frame, which comes once a second | Which trigger each image is of, from the sync line that both cameras read. This decides |
| When a line is known, and later finds itself wrong | The rows are already on disk. They cannot be changed |
| The program was killed before any of these | Nothing, and it cannot say so |

**A missed trigger and a slower camera look the same by arrivals.** If one camera's images come a whole period later, it either missed a trigger or takes a period longer to deliver. Arrival times cannot tell these two apart. Three other things can:

- **The barcode.** Both cameras read the same line while they expose. A camera that is only slower shows each edge of the line in the *same* row as the other. A camera that missed k triggers shows each edge k rows *earlier*. The program compares the two readings shifted by 0 and by each candidate k, and takes the one that fits.
- **The eye box**, once built. It counts both cameras' exposures itself.
- **A measured `image_delay_ms`** for each camera. None has been measured.

How well the barcode decides (CALCULATED, by shifting about 6,000 simulated codes by 1 to 50 rows at 500 a second, at one sampling phase): within one frame, a wrong shift of k rows puts at least 4 × k rows in conflict for k up to 5, and at least 20 rows from there on. So one clean frame is enough in the simulation. The rule for a real line, with edges that fall inside an exposure, is set when this is built. The search stops at 50 rows, because one frame looks much like the next. Past that the answer is "not known".

### 4.2 Three shapes, and the choice

| Shape | For | Against |
|---|---|---|
| A. Columns in each row: apart or not, and by how much | Each row stands alone | The row is written before the truth is known. The barcode's answer comes after it, and a row cannot be changed. So a row could be wrong, and a reader would have to look elsewhere anyway |
| **B. One event line for each stretch of rows, written when it is known, valid from its first row** | It can speak about rows already written. A later line can correct an earlier one. It costs no bytes in the rows. It survives a kill | A reader must join events to rows |
| C. A table in `live.json`, written when the recording closes | One place to look, already sorted | A killed recording has none, and that is the case where it matters |

**PROPOSED: B**, with one byte in each row for the one thing that is known at the moment of writing: whose time the row carries (§4.4).

Two things are never done. **Rows of a count are never renumbered**, as wl-xpreproc agreed. And **a late discovery never starts a new count**: that would cut a session into short pieces, and wl-xpreproc cannot place a piece shorter than 2 s.

### 4.3 The event `eyes_compared`

Every event also has `lab_ns`, `run` and `pulse`, as in version 1. Here they say when the answer became known.

| Field | Type | Unit | Meaning | Null when |
|---|---|---|---|---|
| `restarts` | whole number | – | Which count of this recording the line is about | Never |
| `first` | whole number | pulse | The first row the line holds for | Never |
| `state` | text | – | `together`, `apart` or `not known` | Never |
| `behind` | text | – | `left` or `right`: the eye that is behind (§2) | `state` is not `apart` |
| `triggers` | whole number | triggers | How many it is behind: 0 if together, 1 or more if apart | `state` is `not known` |
| `by` | text | – | What it was judged by: `arrivals`, `barcode` or `box` | `state` is `not known` |
| `why` | text | – | The same in words, for a person | Never |

**How a reader uses it.** For a row, take the lines of its count whose `first` is at or below its `pulse`. Of these, take the ones with the greatest `first`. Of these, the last in the file is the answer. **If there is no such line, the answer is "not known".** Its reader is wl-xpreproc, which pairs the eyes by it.

**When the program writes one:**

1. Once for each count, with `first` its first row. If nothing can be said within the bounded wait, the line says `not known`, and why.
2. Again wherever the comparison begins anew: after a silence of more than 250 periods, after `camera_clock_set`, and where an eye joins late. `first` is then the row of the first image after the silence, of the image at which the clock was set, or of the late eye's first image. These are the places where wl-xpreproc compares arrivals today.
3. Again with the same `first`, when a better source confirms or corrects the line. `box` and `barcode` are better than `arrivals`.

From a silence or a clock set until the new line is written, the older line still seems to hold. So the program writes a `not known` line at once, with the new `first`, and the answer follows with the same `first`.

`cameras_apart`, `trigger_unsure` and `camera_clock_set` stay as they are, with their sentences word for word. `cameras_apart` is the warning a person saw. `eyes_compared` is what a reader decides by.

### 4.4 Whose time a row carries

New column in the row, from the free bytes:

| Name | Offset | Type | Unit | Meaning | Null when |
|---|---|---|---|---|---|
| `time_of` | 83 | u8 | – | Whose image `mid_ns`, `mid_pc_ns` and `lab_ns` were taken from: 1 left, 2 right | 0: neither eye's image came, so the row has no time |

The four bytes after it stay reserved and 0. The meaning of `time_of` does not depend on `eyes_compared`. It records what was done, so it is right even if the eyes are later found apart.

| Case | `time_of` | `mid_ns` |
|---|---|---|
| Together | The eye whose camera's clock gave the smaller error; where the time is an arrival (flag bit 2), the eye whose image came first | As in version 1. It is good for both eyes |
| Known apart | The eye that is not behind; the other one if only its image came | The image's arrival (flag bit 2 on, bit 0 off), as in version 1. `mid_pc_ns` is 0 |
| Not known | As for together | As sent. It is good for the `time_of` eye only |
| Only one eye's image came | That eye | As sent |
| No sample was sent (`sent` 0), but an image came | The eye whose image came first | 0, as in version 1. `lab_ns` is that image's arrival |

So in an apart stretch, the eye behind was exposed `triggers` periods **after** the other eye in the same row, whichever eye `time_of` names.

**The row's `barcode`.** Together: as in version 1 (one camera's reading, 2 if the two differ). Known apart: the `time_of` eye's reading alone. Not known: the `time_of` eye's reading, or 2 if the other eye read something else. `left_barcode` and `right_barcode` are always what each camera read. **Rows written before a correction keep what they have**, so where a line by `barcode` or `box` changed an earlier `state`, a reader takes the `time_of` eye's own barcode column.

The live sample does not change. It has no field for this, and wl-xcon learns of it by the flags and the warning, as today.

### 4.5 Worked rows

All at 500 a second, so a period is 2 ms. Times are in ms after trigger 0. The images are taken to arrive 1 ms after their exposure begins. That is an example, not a measurement. "L 0" is the left camera's image of trigger 0. Where both images could give the time, 1 stands for the one the program took. The JSON lines are shortened: every line also has `lab_ns`, `run` and `pulse`.

**1. A clean start.** Both cameras are armed before the first trigger.

| `pulse` | Left | Right | `left_arrived` | `right_arrived` | `time_of` |
|---|---|---|---|---|---|
| 0 | L 0 | R 0 | 1 | 1 | 1 |
| 1 | L 1 | R 1 | 3 | 3 | 1 |
| 2 | L 2 | R 2 | 5 | 5 | 1 |

```json
{"event":"eyes_compared","restarts":0,"first":0,"state":"together","behind":null,"triggers":0,"by":"arrivals","why":"..."}
{"event":"eyes_compared","restarts":0,"first":0,"state":"together","behind":null,"triggers":0,"by":"barcode","why":"..."}
```

**2. One eye late at the first start.** The right camera was armed one trigger late, and nothing prevented it.

| `pulse` | Left | Right | `left_arrived` | `right_arrived` | `time_of` |
|---|---|---|---|---|---|
| 0 | L 0 | R 1 | 1 | 3 | 1 |
| 1 | L 1 | R 2 | 3 | 5 | 1 |
| 2 | L 2 | R 3 | 5 | 7 | 1 |

```json
{"event":"eyes_compared","restarts":0,"first":0,"state":"apart","behind":"right","triggers":1,"by":"arrivals","why":"..."}
{"event":"eyes_compared","restarts":0,"first":0,"state":"apart","behind":"right","triggers":1,"by":"barcode","why":"..."}
```

The two images of trigger 2 are the left eye's in row 2 and the right eye's in row 1. If the right camera was only slower, the arrivals would be the same, and the second line would say `together`, 0, `barcode`. That line wins.

With §5 in place this start is case 1.

**3a. One eye lost and back, within one count.** The right camera gives nothing from row 100, for more than 250 periods. Its next image is put in row 400, but it is of trigger 401.

| `pulse` | Left | Right | `right_came` | `time_of` | Answer for the row |
|---|---|---|---|---|---|
| 99 | L 99 | R 99 | 1 | 1 | together |
| 100 … 399 | L 100 … L 399 | none | 0 | 1 | together; there is nothing to pair |
| 400 | L 400 | R 401 | 1 | 1 | apart, right behind by 1 |
| 401 | L 401 | R 402 | 1 | 1 | apart, right behind by 1 |

```json
{"event":"eyes_compared","restarts":0,"first":0,"state":"together","behind":null,"triggers":0,"by":"barcode","why":"..."}
{"event":"trigger_unsure","eye":"right","why":"..."}
{"event":"eyes_compared","restarts":0,"first":400,"state":"not known","behind":null,"triggers":null,"by":null,"why":"..."}
{"event":"eyes_compared","restarts":0,"first":400,"state":"apart","behind":"right","triggers":1,"by":"arrivals","why":"..."}
```

**3b. One eye's camera lost for good, then back.** A lost camera comes back only when the program starts again. So recording 1 ends with rows where `right_came` is 0, and recording 2 begins as in case 4.

**4. Both restarted while the pulses run.** The program starts again. The left camera's first image is of trigger 7000 of the box, the right camera's of trigger 7003. The program first takes 32 images of each and lines them up (§5). It then begins the count at trigger 7040, the first one after that which both saw.

| `pulse` | Left | Right | `time_of` |
|---|---|---|---|
| 0 | L 7040 | R 7040 | 1 |
| 1 | L 7041 | R 7041 | 1 |

```json
{"event":"eyes_compared","restarts":0,"first":0,"state":"together","behind":null,"triggers":0,"by":"arrivals","why":"..."}
```

This is recording 2, so its `restarts` is 0. The images before trigger 7040 have no row and are not kept. If the count starts over within a recording, the same happens, with `restarts` one higher.

## 5. Preventing it

**The rule (PROPOSED): an eye enters a count only once its place in it is known.** This is a change to the tracker, not to the files. The files need `eyes_compared` all the same, for what the rule cannot catch.

| Start | What the tracker does |
|---|---|
| First start | It arms both cameras, and only then may the eye box begin its pulses. Pulse 0 is then the first trigger for both. The box must wait to be told (XY-003) |
| Restart, or a count that starts over, while pulses run | It takes 32 images of each eye, works out by arrivals (or by the box) how many triggers they differ, and begins the count at the first trigger after that which both saw. 32 images are 64 ms at 500 a second (CALCULATED) |
| One camera gives nothing | After a bounded wait the count begins with the other eye. The line says `not known`. The late eye has `came` 0 until it is placed, and then a new line says so |

This refines what was agreed. "The first trigger both saw" cannot be known at the first image, because the pulses already run and nothing says which one an image is of. So the count begins a little later, once it is known.

**What stays possible:** a camera slower by a whole period that was lined up as if it had missed one (the barcode finds it, and the line says `apart`); two cameras with different camera files, where arrivals cannot be compared; a silence within a count (case 3a).

## 6. What a reader must refuse

"Refuse" means the recording, unless the row says otherwise. Version 1's refusals stay.

| What it meets | What it does |
|---|---|
| `format` or `version` other than `xgaze-files` 2, also `xeyes-files` 1 | Refuse |
| `DONE` whose `system` is not `xgaze`, or a session folder not named `xgaze` | Refuse |
| `eyes_compared` with an unknown `state`, `behind` or `by` | Refuse |
| `eyes_compared` that contradicts itself: `apart` without `behind` or with `triggers` below 1; `together` with `triggers` other than 0; `not known` with either of them | Refuse |
| `eyes_compared` for a count the recording does not have, or with a `first` before that count's first row | Refuse |
| `time_of` above 2, or one that names an eye whose `came` is 0 | Refuse |
| `time_of` 0 in a row where an image came, or not 0 in a row where none did | Refuse |
| Rows whose answer is `not known`, or that no line covers | Do **not** refuse. Each eye is good by itself. Do not pair the two eyes |
| Rows whose answer is `apart` | Do not refuse. Shift by `triggers`, or do not pair. Never pair them as they stand |
| An event, a key, a column or a flag bit it does not know | Pass over it (§9) |

A cut last line in `events.jsonl` of a killed recording stays allowed, as in version 1. The rows it would have covered are then `not known`.

## 7. What the files cannot say yet

### 7.1 Taken in

**That P1 was chosen by a guess (weakness A3).** Where two spots look alike, one is taken, and the coarse signal may be off by the distance between them. The program knows this for each image. Version 1 does not store it.

| Name | Offset | Type | Unit | Meaning | Null when |
|---|---|---|---|---|---|
| `left_found_flags` | 263 | u8 | bits | Bit 0: this image's P1 was chosen by a guess. Bits 1 to 7: not used, 0 | 0 where no image came or nobody looked |
| `right_found_flags` | 439 | u8 | bits | The same for the right eye | The same |

The bits are named in `live.json`. Reader: wl-xpreproc, to leave these coarse samples out or to mark them. This takes each eye's last free byte. Seven bits are left for later, for example for XY-044 and XY-111.

**Four warnings that are on the console only (weaknesses A4 and A5, XY-114).** The owner's rule of 2026-12-13 is that every warning shown is recorded. Each has the form of `lamp_dim`: it begins with its own line, and `fault_over` ends it.

| Event | Fields | Written when the console warns that |
|---|---|---|
| `p1_dim` | `eye`, `why` | P1 no longer fills the camera's range in 10% or more of the images that show it |
| `p1_guessed` | `eye`, `why` | P1 was chosen by a guess in some images |
| `image_soft` | `eye`, `why` | P1 or P4 has become wider by half of the way to where it is lost |
| `eye_moved` | `eye`, `why` | The eye's place in the image moved by 0.5 mm or more |

`eye` is `left` or `right`, never null. `why` is the console's sentence, with its numbers, and is never null. Readers: wl-xpreproc, which stores such lines as notes, and a person who asks why a session went bad. The numbers get no fields of their own, because no reader computes with them.

### 7.2 Left out

| What | Why |
|---|---|
| Count of saturated P1 pixels (XY-039) | It can be counted later from the kept P1 patch: the full pixels are in `patches.bin` as they were recorded. No reader has asked for it in the row |
| The runner-up P1 (XY-039), the second P4 (XY-113) | 32 bytes a row or more, and no reader |
| The pupil's size correction (A6, XY-118) | The files hold measurements, not corrections. `pupil_mm` is in every row, so a reader can correct. XY-118 is wl-xcon's work on the live sample |
| A smeared image (XY-111) | It can be worked out from neighboring rows and `exposure_ns`. If the finder judges it one day, it gets a bit in `found_flags` |
| Mean and dark level of the image (XY-112) | No reader. It can be added as a column later (§9) |
| How far the eye moved, as numbers (XY-115) | This is the console's `state`, not the files |
| Exposure and gain on each change (XY-116) | The exposure is in every row. The gain is in the video's header. No real camera is connected yet (XY-002), so what it can report is not known. It can be added later |
| Two glints that make one patch (XY-119) | A question for the finder. It needs no field |
| Why a mark was given, as bits (XY-044) | It waits for the tuning that defines the reasons. It then goes into `found_flags` |
| A mark for the pupil's size (XY-094) | A rule does it: **use `pupil_mm` only where `judged_coarse_mark` is 0.** The contract page will say so |
| Incomplete images (XY-095) | The camera interface cannot report them yet. The row then has `came` 0, and an event can be added |
| Block sums (XY-045), pupil misfit (XY-048), lids in a blink (XY-041), P4 patches where none was found (XY-040) | No reader has asked. Each can be added later |
| XY-042, XY-046, XY-047, XY-055, XY-068, XY-069, XY-073, XY-077 | None needs a new version under §9. Each waits on its own work |

## 8. Sizes

CALCULATED at 500 images a second, both eyes together.

| File | Version 1 | Version 2 |
|---|---|---|
| `live.bin` | 440 bytes a row, 220,000 bytes a second, 0.79 GB an hour | The same |
| `patches.bin`, small patches | 2,344 bytes a row, 1,172,000 bytes a second, 4.2 GB an hour | The same |
| `exchanges.bin` | about 400 bytes a second | The same |
| `events.jsonl` | – | About 350 bytes more for each `eyes_compared` line: two in a normal count. A warning's line is of the same order |

For comparison, shape A with 8 bytes in a row would add 4,000 bytes a second. Size did not decide between the shapes. The truth being known late did.

## 9. What may be added without a version 3

Version 1 says that any new event or column is a new version. That made four warnings wait. **PROPOSED for version 2:** a new event, JSON key, column or flag bit is an addition and no new version, if a reader that does not know it still reads everything else rightly. Each is listed with its date on the contract page. A column may make the row longer: a reader takes offsets and the row's size from `live.json`, never from the page.

Everything else is version 3: a changed meaning, unit, type or name, something taken away, or anything a reader must know in order not to go wrong. A new value of `state`, `behind` or `by` is version 3.

## 10. Golden files to make

All in `tests/golden/files-v2/` unless said otherwise. Each is written by the program itself.

| Name | What it shows |
|---|---|
| `1000`, `500`, `storage`, `killed`, `pieces`, `absent`, `missed` | Version 1's cases again, with the new names, `time_of` and `eyes_compared` |
| `late-eye` | Case 2: one recording 1 trigger behind on the right, one 2 behind on the left. By arrivals, then confirmed by barcode |
| `slow-camera` | The same arrivals, but the barcode says `together`. The later line wins |
| `lost-and-back` | Case 3a in recording 1. Case 3b in recordings 2 and 3 |
| `lined-up` | Case 4: a restart while pulses run |
| `not-known` | Two cameras with different camera files and no barcode; and a recording killed before its first `eyes_compared` |
| `warnings` | `found_flags` bit 0, and the four new events, each begun and ended |
| `refused` | One small recording for each refusal in §6. These are made by changing a good one, and the folder says so |
| `tests/golden/deeper-v2/` | `deeper-v1` again with the new names: `DONE`, `recordings.json`, the storage's mark, packed video |

## 11. Open points

### For wl-xpreproc

1. Is §5 acceptable: a restarted count begins once the eyes are lined up, not at the first trigger that both happened to see?
2. Rows that are `apart`: will it shift the eye behind by `triggers`, or publish the eyes unpaired? Today it refuses the piece. The files allow either.
3. Does `eyes_compared` replace its own comparison of arrivals (its design §15.17), or does it keep that as a check?
4. Are the rules for `time_of` and for the row's `barcode` (§4.4) enough to place a piece?
5. Will it use `found_flags` bit 0? If not, the byte is left free.
6. Will it take `pupil_mm` only where `judged_coarse_mark` is 0? Today it publishes it wherever an image came.
7. Does it agree to §9?

### For the lab's owner

1. After a restart in a session, may the first gaze sample come about 32 images later (64 ms at 500 a second, CALCULATED), so that the two eyes are lined up from the first row? The other choice is samples at once, with the eyes perhaps a trigger apart for the rest of that recording. **Recommended: wait.**

### For others, once this is agreed

- wl-xcon gives `open` a `folder` that ends in `xgaze`. The control page and its golden pairs change with it.
- The eye box holds its pulses until the tracker says that both cameras are armed (XY-003).
