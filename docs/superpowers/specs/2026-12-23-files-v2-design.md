# The recording files, version 2: design

**Status: agreed with wl-xpreproc as a whole, 2026-12-23 (59f438a), with §4.6's rule and the wait at 1000 a second.** Since then one more case was simulated, inputs that delay rises and falls differently (§4.6). The rule held and did not change. §12 lists what its reviews changed. Nothing here is built.

What it changes: [the files, version 1](../../contracts/xeyes-files.md), called "the contract page" below. What is not named here stays as that page has it.

**Labels.** CALCULATED = arithmetic from the format, not measured. PROPOSED = the choice made here. SIMULATED = this repository's own code on made-up input. No timing in this document was measured.

## 1. In short

1. The stored name becomes `xgaze`. The program and the package stay `wl-xeyes` for now (§3).
2. A new event, **`eyes_compared`**, says whether the two eyes stand on one trigger, which eye is behind, by how many triggers, and from which row. **Only the barcode or the eye box can prove it.** Until then the answer is "not known" (§4).
3. The two eyes' barcode readings are compared for the whole recording, once in every barcode frame, because the eyes can also slip apart with no event (§4.6).
4. A new byte in each row, **`time_of`**, says whose image the row's time is from (§4.4). The tracker lines the two eyes up before it numbers anything, so "apart" becomes rare (§5).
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
| behind | The eye whose images are of later triggers. See the next paragraph |
| proven | Shown by the barcode or the eye box. Arrival times alone prove nothing here |
| to slip | An eye's place moves by one or more triggers against the other's, within a count |

**What "behind by k" means, exactly.** In row `p`, the eye behind has an image of a trigger k later than the other eye's. The plainest cause: its camera missed k triggers before its first image, and numbered that image 0 all the same. Counted by the other eye, whose image in row `p` is of trigger `p`, the eye behind then has trigger `p + k`. The eye behind was exposed **k periods later** than the other eye in the same row. To pair one trigger's two images, take row `p + k` of the eye that is not behind with row `p` of the eye behind. In a shifted stretch of rows, the eye behind so has no image for the first k triggers, and its last k images are of triggers past the stretch's end.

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
| After 32 images of each eye in that count | How far apart the two cameras' images arrive, in whole periods. This is a hint, not a proof. It needs both cameras to have equal camera files |
| After a barcode frame, which comes once a second | How many triggers the two eyes are apart, from the sync line that both cameras read. This decides |
| When a line is known, and later finds itself wrong | The rows are already on disk. They cannot be changed |
| The program was killed before any of these | Nothing, and it cannot say so |

**A missed trigger and a slower camera look the same by arrivals.** If one camera's images come a whole period later, it either missed a trigger or takes a period longer to deliver. Arrival times cannot tell these two apart. Three other things can:

- **The barcode.** Both cameras read the same line while they expose. A camera that is only slower shows each edge of the line in the *same* row as the other. A camera that missed k triggers shows each edge k rows *earlier*. The program compares the two readings shifted by 0 and by each candidate k, and takes the one that fits.
- **The eye box**, once built. It counts both cameras' exposures itself.
- **A measured `image_delay_ms`** for each camera. None has been measured.

How well the barcode decides (CALCULATED, by shifting about 6,000 simulated codes by 1 to 50 rows at 500 a second, at one sampling phase): within one frame, a wrong shift of k rows puts at least 4 × k rows in conflict for k up to 5, and at least 20 rows from there on. **But this holds only if both cameras read the line at the same moment.** If one always reads a little later, a frame can seem to show a shift of 1 that is not there. §4.6 has the rule that allows for it. The search stops at 50 rows, because one frame looks much like the next. Past that the answer is "not known".

### 4.2 Three shapes, and the choice

| Shape | For | Against |
|---|---|---|
| A. Columns in each row: apart or not, and by how much | Each row stands alone | The row is written before the truth is known. The barcode's answer comes after it, and a row cannot be changed. So a row could be wrong, and a reader would have to look elsewhere anyway |
| **B. One event line for each stretch of rows, written when it is known, valid from its first row** | It can speak about rows already written. A later line can correct an earlier one. It costs no bytes in the rows. It survives a kill | A reader must join events to rows |
| C. A table in `live.json`, written when the recording closes | One place to look, already sorted | A killed recording has none, and that is the case where it matters |

**B, agreed by wl-xpreproc**, with one byte in each row for the one thing that is known at the moment of writing: whose time the row carries (§4.4).

Two things are never done. **Rows of a count are never renumbered**, as wl-xpreproc agreed. And **a late discovery never starts a new count**: that would cut a session into short pieces, and wl-xpreproc cannot place a piece shorter than 2 s.

### 4.3 The event `eyes_compared`

Every event also has `lab_ns`, `run` and `pulse`, as in version 1. Here they say when the answer became known.

| Field | Type | Unit | Meaning | Null when |
|---|---|---|---|---|
| `restarts` | whole number | – | Which count of this recording the line is about | Never |
| `first` | whole number | pulse | The first row the line holds for | Never |
| `state` | text | – | `together` or `apart`: proven. `not known`: anything else | Never |
| `behind` | text | – | `left` or `right`: the eye that is behind (§2) | `state` is not `apart` |
| `triggers` | whole number | triggers | How many it is behind: 0 if together, 1 or more if apart | `state` is `not known` |
| `by` | text | – | What proved it: `barcode` or `box` | `state` is `not known` |
| `suspected_behind` | text | – | A hint by arrivals: the eye that may be behind | `state` is not `not known`, or no hint, or the hint is 0 |
| `suspected_triggers` | whole number | triggers | The hint's number. 0: by arrivals the eyes seem to be together | `state` is not `not known`, or no hint |
| `why` | text | – | The same in words, for a person | Never |

**Arrivals never give a state.** They cannot tell a missed trigger from a slower camera (§4.1). So what they show stands under another name, in a line whose state is `not known`. The other choice was `apart` with `by` set to `arrivals`, and a rule on this page not to shift by it. A reader that looked only at `state` and `triggers` would then shift a good eye wrong. Here that reader finds a null.

**What a reader may do:**

| `state` | Pair the two eyes? |
|---|---|
| `together` | Yes, row by row |
| `apart` | Yes, shifted by `triggers` (§2) |
| `not known` | No, and never shift by `suspected_triggers`. Each eye is good by itself |

**Which line holds for a row.** Take the lines of its count whose `first` is at or below its `pulse`. Of these, take the ones with the greatest `first`. Of these, the last in the file is the answer. **If there is no such line, the answer is "not known".** The reader is wl-xpreproc, which pairs the eyes by it.

**When the program writes one:**

1. **When a count begins:** `not known`, with `first` its first row, and the arrivals' hint. If 32 images of each eye do not come within the bounded wait, there is no hint.
2. **When the barcode, or the eye box, proves an answer that is new:** the answer, with `first` the first row it is proven for. By barcode, that is the first edge of the first frame of the run that proved it (§4.6), so `first` can lie well before the row at which the line is written.
3. **When the answer may no longer hold:** `not known`, with `first` the row after the last proof (§4.6). This is so after a silence of more than 250 periods, after `camera_clock_set`, where an eye joins late, when a run ends (§4.6), and when no frame comes for 2 s.
4. After a silence or a clock set, once more with a new hint, and `first` the first row the hint is about.

A frame that shows the same answer again writes nothing.

**What the start of a count costs.** Its first rows stay `not known` up to the first edge of the first barcode frame: up to about 1 s. At 1000 a second the answer is written later than that, but holds from the same row. The answer is not carried back over the rows before the first frame, because a slip before the first frame would be seen by nobody. They are good for each eye.

**A line is about the two eyes only.** It does not say which trigger of the box a row is. If the eye that is *not* behind slips, that eye's rows change their place too. So numbers of triggers must not be carried from one stretch to the next: each stretch is placed by its own barcode. Placed so, no two stretches give one trigger to two images of one eye. If they seem to, a reader refuses that piece.

`cameras_apart`, `trigger_unsure` and `camera_clock_set` stay as they are, with their sentences word for word. `cameras_apart` is the warning a person saw. `eyes_compared` is what a reader decides by.

### 4.4 Whose time a row carries

New column in the row, from the free bytes:

| Name | Offset | Type | Unit | Meaning | Null when |
|---|---|---|---|---|---|
| `time_of` | 83 | u8 | – | Whose image `mid_ns`, `mid_pc_ns` and `lab_ns` were taken from: 1 left, 2 right | 0: neither eye's image came, so the row has no time |

The four bytes after it stay reserved and 0. `time_of` records what was done, and nothing about the two eyes against each other. So it stays right whatever is found out later.

| Case | `time_of` | `mid_ns` |
|---|---|---|
| The middle of the exposure was known | The eye whose camera's clock gave the smaller error | That middle |
| It was not known, so an arrival was sent (flag bit 2). Also while the eyes are proven or suspected to be apart | The eye whose image came first; if only one came, that one | That arrival, with flag bit 0 off while apart, as in version 1 |
| No sample was sent (`sent` 0), but an image came | The eye whose image came first | 0, as in version 1. `lab_ns` is that image's arrival |

**`time_of` can change from row to row**, also in an apart stretch: where the other eye's image did not come, the time is from the eye behind. In an `apart` stretch the eye behind was exposed `triggers` periods **after** the other eye in the same row, whichever eye `time_of` names. A time of the one is turned into a time of the other by that.

**The barcode, for a reader: take one eye's column, `left_barcode` or `right_barcode`, through a whole stretch.** Never follow `time_of` from row to row, and never use the row's `barcode` where the state is not `together`: both would join two readings that are k triggers apart. The row's `barcode` keeps version 1's rule: what either camera read, 2 if the two differ.

The live sample does not change. It has no field for this, and wl-xcon learns of it by the flags and the warning, as today.

### 4.5 Worked rows

All at 500 a second, so a period is 2 ms. Times are in ms after trigger 0. The images are taken to arrive 1 ms after their exposure begins. That is an example, not a measurement. "L 0" is the left camera's image of trigger 0. The JSON lines are shortened: every line has all of §4.3's fields. In these examples barcode frames begin at rows 212, 712, 1212 and so on. A frame is decided 160 rows after it begins (§4.6).

**1. A clean start.** Both cameras are armed before the first trigger.

| `pulse` | Left | Right | `left_arrived` | `right_arrived` | Answer |
|---|---|---|---|---|---|
| 0 | L 0 | R 0 | 1 | 1 | not known |
| 1 | L 1 | R 1 | 3 | 3 | not known |
| 212 | L 212 | R 212 | 425 | 425 | together |

```json
{"event":"eyes_compared","pulse":31,"restarts":0,"first":0,"state":"not known","triggers":null,"suspected_triggers":0}
{"event":"eyes_compared","pulse":372,"restarts":0,"first":212,"state":"together","behind":null,"triggers":0,"by":"barcode"}
```

**2. One eye late at the first start.** The right camera was armed one trigger late, and nothing prevented it.

| `pulse` | Left | Right | `left_arrived` | `right_arrived` | Answer |
|---|---|---|---|---|---|
| 0 | L 0 | R 1 | 1 | 3 | not known |
| 1 | L 1 | R 2 | 3 | 5 | not known |
| 212 | L 212 | R 213 | 425 | 427 | apart, right behind by 1 |
| 213 | L 213 | R 214 | 427 | 429 | apart, right behind by 1 |

```json
{"event":"eyes_compared","pulse":31,"restarts":0,"first":0,"state":"not known","triggers":null,"suspected_behind":"right","suspected_triggers":1}
{"event":"eyes_compared","pulse":372,"restarts":0,"first":212,"state":"apart","behind":"right","triggers":1,"by":"barcode"}
```

The two images of trigger 213 are the left eye's in row 213 and the right eye's in row 212. If the right camera was only slower, the first line would be the same, and the second would say `together`, 0. With §5 in place this start is case 1.

**3a. One eye lost and back, within one count.** The last proof was in the frame at 712, at row 812. The right camera gives nothing from row 1000 on. Its next image is put in row 1400, but it is of trigger 1401.

| `pulse` | Left | Right | `right_came` | Answer |
|---|---|---|---|---|
| 812 | L 812 | R 812 | 1 | together |
| 813 … 999 | L 813 … | R 813 … | 1 | not known. They were good, but nothing proves it |
| 1000 … 1399 | L 1000 … | none | 0 | not known. There is nothing to pair |
| 1400 … 1711 | L 1400 … | R 1401 … | 1 | not known, with a hint |
| 1712 | L 1712 | R 1713 | 1 | apart, right behind by 1 |

```json
{"event":"trigger_unsure","pulse":1400,"eye":"right"}
{"event":"eyes_compared","pulse":1400,"restarts":0,"first":813,"state":"not known","triggers":null,"suspected_triggers":null}
{"event":"eyes_compared","pulse":1431,"restarts":0,"first":1400,"state":"not known","triggers":null,"suspected_behind":"right","suspected_triggers":1}
{"event":"eyes_compared","pulse":1872,"restarts":0,"first":1712,"state":"apart","behind":"right","triggers":1,"by":"barcode"}
```

If no frame can be read for 2 s while the right camera is silent, the second of these lines comes then, and not at row 1400.

**3b. One eye's camera lost for good, then back.** A lost camera comes back only when the program starts again. So recording 1 ends with rows where `right_came` is 0, and recording 2 begins as in case 4.

**4. Both restarted while the pulses run.** The program starts again. The left camera's first image is of trigger 7000 of the box, the right camera's of trigger 7003. The program first takes 32 images of each and lines them up (§5). It then begins the count at trigger 7040, the first one after that which both saw.

| `pulse` | Left | Right | Answer |
|---|---|---|---|
| 0 | L 7040 | R 7040 | not known |
| 1 | L 7041 | R 7041 | not known |
| 212 | L 7252 | R 7252 | together |

The lines are those of case 1. This is recording 2, so its `restarts` is 0. The images before trigger 7040 have no row and are not kept. If the count starts over within a recording, the same happens, with `restarts` one higher.

**5. A slip that no event tells.** The frame at 712 agreed, with its last proof at row 812. At trigger 950 the right camera misses a trigger, and its clock is set back by one period at the same moment. The program sees a normal step.

| `pulse` | Left | Right | What the program believed then | Answer in the file |
|---|---|---|---|---|
| 813 … 949 | L 813 … | R 813 … | together | not known. They were good, but nothing proves it |
| 950 | L 950 | R 951 | together | not known |
| 1212 | L 1212 | R 1213 | together | apart, right behind by 1 |

```json
{"event":"eyes_compared","pulse":1372,"restarts":0,"first":813,"state":"not known","triggers":null,"suspected_triggers":null}
{"event":"eyes_compared","pulse":1372,"restarts":0,"first":1212,"state":"apart","behind":"right","triggers":1,"by":"barcode"}
```

### 4.6 Comparing the two barcodes all the time

**Why.** wl-xpreproc ran this repository's `src/trigger_match.hpp` on made-up faults and found that an eye can slip while the matcher says "matched" and writes nothing. Run again here on this branch, its heavy mix of faults (400 sessions of 1,500 triggers, SIMULATED) gave 15 such slips. The fault rates are far above anything real. So this shows what can happen, not how often. Two patterns, one eye each:

| Pattern | How it happens | In the 15 |
|---|---|---|
| 1. The clock is set forward and read as missed triggers | The image came sooner after its exposure than the camera ever sends one, so the clock was set. But the matcher also asks that the image came when the count says. That fails where the camera missed a trigger at the same moment (6), where the image was late by half a period or more (5), or soon after another clock set (2). Then the step counts as missed triggers. **A clock set forward alone is caught** | 13 |
| 2. The camera misses a trigger and its clock is set back one period at the same moment | The step looks normal in the count and in the clock | 2 |

Pattern 1 is a fault of the tracker today: it has the sign that the clock was set, and drops it. It is filed as XY-121. For pattern 2 the camera's own data give only a hint, afterward: its images then come one period later for good. The barcode or the eye box must prove it.

**What went wrong with the first rule.** It took one frame at its word: the shift that fits is proven. wl-xpreproc found that this gives false proofs. If the right camera always reads the line a few microseconds later than the left, then an edge that falls between the two reads shows one row earlier in the right eye. The exposures drift slowly against the line, so this lasts for several frames each time the edges pass the reads. At 1000 a second, 5 ms is a whole number of rows, so *all* edges of a frame fall at the same point of the exposure. All of them then show a shift of 1, and nothing in the frame says that it is false. At 500 a second, 5 ms is 2.5 rows, so the edges fall at two points, half a period apart, and only one of them can be affected.

Reproduced here with the first rule (SIMULATED, 400 sessions of 12 s without a slip, 20 ppm between the clocks, no jitter). Sessions with a false `apart`:

| The right camera reads later by | 0 | 5 µs | 20 µs | 50 µs | 100 µs |
|---|---|---|---|---|---|
| 500 a second | 0 | 0 | 1 | 2 | 7 |
| 1000 a second | 0 | 5 | 64 | 102 | 117 |

At 500 a second how often depends on the codes in use, which is why wl-xpreproc's own numbers are higher there.

**The rule now.** A frame no longer proves by itself what it cannot tell apart. What the frames show together does.

1. **A frame** begins at the first high reading of either eye after 150 rows without one. It is decided 160 rows later. Both eyes must show the same edges, the same number and in the same order. The *shift* of an edge is its row in the one eye less its row in the other. A frame with a shift past 50 rows, or that cannot be read, shows nothing.
2. **What a frame allows.** Each frame allows one, two or three neighboring shifts:

| What the edges show | It allows |
|---|---|
| All edges have shift k, and they fall at both points of the exposure (500 a second only) | k alone. This is a proof |
| Shifts k − 1 and k + 1 are both there | k alone. The edges pass just now, and jitter, or inputs that delay rises and falls differently (below), move them both ways |
| Shifts k and k + 1 | k and k + 1 |
| All edges have shift k, and they fall at one point of the exposure (always at 1000 a second) | k − 1, k and k + 1 |
| Anything wider | Nothing |

3. **A run** is a row of frames in which the eyes did not slip. A run ends when the arrivals' offset between the eyes has moved by half a period or more since the run began, when a frame shows nothing, or when what a frame allows has nothing in common with what the run allows. The offset is the least over the 32 rows before the frame, and again over the 32 rows before its decision. **Arrivals only end a run. They never prove an answer.**
4. **A run has one answer**, proven when only one shift is left that all its frames allow, or by a *pass*: the edges moved once past the reads of both eyes. Seen in the rows, the frames show k, then something else for a while or not at all, then k again, and meanwhile each eye's frames have moved by one row, the same way. The frames that showed k must be at least 4 times as many as the pass was long. A false shift lasts only while the edges are between the two reads, so it cannot fill that.
5. **A proven answer holds for the whole run, from the first edge of its first frame.** So at 1000 a second it is written late, but few rows are lost.
6. **A proven run also ends** when its frames show another shift, all edges alike, for more than twice as long as the pass that proved it (with none, more than 2 frames). The new run then begins at the first of those frames.
7. **The last proof** is the last edge of the run's last frame. `first` of the `not known` line is the row after it. It cannot be later than a slip: a slip before that edge would have moved the arrivals in the 32 rows before the decision, and the run would have ended a frame earlier. (The first rule needed the last edge but one. wl-xpreproc's own proposal was this one.)

The numbers of rows in point 1 are for 500 a second and double at 1000, except the 50.

**wl-xpreproc's suggestion** was: a change by one trigger also needs the arrivals to have moved by one period, and a count's start needs several frames. Checked against the cases where arrivals mislead (SIMULATED, one hour each, 30 sessions for each case, read offsets of 50 and 100 µs, ±20 µs jitter; for the start, three clear frames alike):

| Case | The suggestion | The rule now |
|---|---|---|
| A camera always slower by a period, so that lining up put the count apart | False answers in 4 of 60 sessions at 1000 a second, all from the start. None at 500 | None |
| A camera becomes slower by a period in mid-session, with no slip | False `apart` in 60 of 60 at 1000, 26 of 60 at 500: the arrivals did move, and the next false shift passes | None |
| A burst of images half a period late | False in 1 of 60 at 1000, from the start | None |
| The clock set back at a missed trigger | A true slip. The arrivals move, and it is found | Found |
| A slip and a change of the same camera's delay at the same moment, so that the arrivals do not move | Not found, or answers false for long | See below |

So arrivals are good for saying *that something changed*, not *what the answer is*. That is how they are used now.

**A delay carried forward (§5)** comes from a proven answer and the arrivals. A false proof would have been carried with it, so it is now learned only from a run proven by this rule. It still changes no state, only the hint and the lining up.

**Before and after** (SIMULATED: for each rate 240 sessions of an hour without a slip and 240 with four slips each; read offsets of 0, 20, 50 and 100 µs either way; without jitter and with ±20 µs; clocks up to 50 ppm apart; 1 image in 100 late by 0.3 to 1.2 periods). Counted are sessions with any false answer, and all false frames, one a second:

| Rate | Read offset | First rule: false `apart` | First rule: false `together` | Suggestion: false, both kinds | Rule now, both kinds |
|---|---|---|---|---|---|
| 500 | 0 | 0 of 120 | 0 of 120 | 0 | **0** |
| 500 | 20 to 100 µs | 130 of 360, 534 frames | 15 of 360, 53 frames | 15 frames | **0 of 360** |
| 1000 | 0 | 0 of 120 | 0 of 120 | 0 | **0** |
| 1000 | 20 to 100 µs | 324 of 360, 49,993 frames | 79 of 360, 3,687 frames | 2,009 frames | **0 of 360** |

The last column has 1,295,640 frames with a read offset at each rate.

| How long until a slip is proven | First rule | Rule now |
|---|---|---|
| 500 a second, 960 slips | 957 proven. Median 0.8 s, 9 in 10 within 1.3 s, most 96 s | 957 proven. Median 0.9 s, 9 in 10 within 1.3 s, most 113 s |
| 1000 a second, 960 slips | 960 proven, some to a false number for a while. Median 0.8 s, 9 in 10 within 1.3 s, most 21 s | 911 proven. Median 26 s, 9 in 10 within 104 s, most 1,111 s |

These are times in the simulated session, not running times. Once proven, the answer reached back to 0.5 s after the slip (median) and at most 1.1 s, at both rates. The rows in between stay `not known`. In all, 99.96% of the frames in sessions with slips had an answer at 500 a second, and 99.2% at 1000. The first rule's weak point, edges that stay on the reads, is gone at 500: such frames no longer break a run.

**The price is at 1000 a second.** The answer needs a pass, so it comes the later the closer the two clocks run: with 20 ppm between them, about 27 to 39 s (median), and at most 58 s. With 2 ppm, 200 to 364 s, and 5% to 8% of the frames had no answer. **With no drift at all it never comes**, and the state is `not known` throughout. That is right: nothing in the readings could tell. At 500 a second a slip was typically proven in about 1 s even then (at most 205 s). The eye box's own count (XY-003) does away with the wait.

**The one case left** is a slip and a change of that camera's delay by the same whole period at the same moment, so that the arrivals do not move. SIMULATED, once in each of 90 one-hour sessions: at 500 a second 5 sessions had a false `together`, 48 frames in all; at 1000, 14 had a false `together`, 184 frames, and 3 a false `apart`, 2,813 frames. It takes two faults at once, and the frames find it later.

**Inputs that delay rises and falls differently.** The planned camera, the Blackfly S BFS-U3-04S2, reads the barcode on Line 0, an opto-isolated input. Such an input passes a rise and a fall on after different delays, and two cameras need not have the same ones. So for a moment the rises can show one shift and the falls another, even in opposite directions. Teledyne's figures for this camera's input ([Input Timing Characteristics](https://softwareservices.flir.com/BFS-U3-04S2/latest/40-Installation/TimingInput.htm), page dated 2022-10-21, read 2026-12-23):

| Delay | At 5 V, 1 kΩ | At 3 V, 200 Ω |
|---|---|---|
| Low to high | 20.9 µs | 19.7 µs |
| High to low | 5.6 µs | 16.7 µs |

The page gives no spread between cameras and no change with temperature. So the simulation has the published figures, and beyond them a sweep: each camera's delay for each direction drawn from 0 to 100 µs. The delays that move in mid-session are made up too, from one draw to another over the middle half hour.

SIMULATED, sessions of an hour, as above: with and without ±20 µs jitter, with and without four slips, 120 sessions for each line and rate. False sessions are `apart` / `together`. The times are from the slip to its proof: median, 9 in 10, most.

| Delays | First rule, false at 500 | At 1000 | Rule now, false at both | Slips proven at 500 | At 1000 |
|---|---|---|---|---|---|
| Published, both cameras alike | 0 / 0 | 0 / 0 | **0 / 0** | 240 of 240: 0.9, 1.3, 3.2 s | 232 of 240: 19, 63, 246 s |
| Published, one at 5 V and one at 3 V | 0 / 0 | 0 / 0 | **0 / 0** | 240: 0.9, 1.3, 2.9 s | 229: 21, 70, 1,189 s |
| Published, alike, and a read offset of 50 µs | 40 / 5 | 120 / 37 | **0 / 0** | 240: 0.9, 1.3, 7.9 s | 225: 26, 108, 732 s |
| Sweep | 5 / 1 | 25 / 9 | **0 / 0** | 240: 0.9, 1.3, 4.2 s | 233: 24, 89, 344 s |
| Sweep, and a read offset of 100 µs | 46 / 6 | 119 / 25 | **0 / 0** | 240: 0.9, 2.4, 35 s | 220: 29, 114, 1,193 s |
| Opposite: one camera's rises 100 µs late, the other's falls | 0 / 0 | 0 / 0 | **0 / 0** | 240: 0.9, 1.2, 2.2 s | 225: 14, 58, 1,308 s |
| Sweep, moving in mid-session | 15 / 1 | 54 / 9 | **0 / 0** | 240: 0.9, 1.3, 8.7 s | 229: 22, 84, 345 s |

The rule now gave no false answer in 3,023,160 frames at each rate, and it is not changed. The reason: whatever the delays, each edge shows the true shift or one beside it, so what a frame allows always holds the true shift. If the rises show one more and the falls one less, the one between is the true one. And a pass needs the frames' first edge, a rise, to have moved past both reads, while a false shift that all edges share needs that same rise to lie between them.

The simulation works on frames and edges, not on images, and the slips are put in by hand. That the real matcher makes such slips was shown above. Its limits: no reading is lost, no read offset is above 100 µs (with the inputs' delays, 200 µs), and the jitter and the late images are made up. A read offset near a quarter of a period would need another look. **The rule is final only once a real line has been seen.**

**What it cannot catch:**

- Both eyes slipping by the same number at the same time. The two still agree. Only the place against the sync box shows it, which wl-xpreproc checks.
- A slip that goes back before the next frame, such as one or two images with a wrong stamp.
- A slip after the recording's last whole frame. **The last rows of a count, up to about 660, are taken to be as before, not proven.**
- More than 50 rows. The frame then shows nothing.
- At 1000 a second, anything for as long as the two clocks do not drift against each other.
- Anything at all if a camera does not read the line. The state is then `not known`, and the hint is all there is.

**Where it runs, and what it costs.** In the recorder's thread, which already gets both cameras' readings for each row and writes the events. It is not the thread that pairs the eyes and sends the samples, and no image waits for it. For each row and eye it compares the reading with the one before, and keeps the row's number where it changed. Once a frame it takes the differences of at most 34 edges, and two least values over 32 rows. Of a run it keeps, for each of at most three shifts, how often it was seen, where last, and its shortest pass. So memory is fixed, well under 4 KiB, and the work is a few hundred operations a second beyond a few for each row (CALCULATED). Nothing allocates. **Its time is not measured,** and it is measured before it is switched on. To the live path it gives one number, whether the eyes are proven apart, which the pairing thread reads without waiting. Without an open recording there is no comparison, and the live path judges by arrivals as today.

## 5. Preventing it

**The rule (PROPOSED): an eye enters a count only once its place in it is known.** This is a change to the tracker, not to the files. The files need `eyes_compared` all the same, for what the rule cannot catch.

| Start | What the tracker does |
|---|---|
| First start | It arms both cameras, and only then may the eye box begin its pulses. Pulse 0 is then the first trigger for both. The box must wait to be told (XY-003) |
| Restart, or a count that starts over, while pulses run | It takes 32 images of each eye, works out by arrivals (or by the box) how many triggers they differ, takes off the delay it has learned (below), and begins the count at the first trigger after that which both saw. 32 images are 64 ms at 500 a second (CALCULATED). **Our call: the count waits for this**, so the first sample after a restart comes that much later. wl-xpreproc agrees |
| One camera gives nothing | After a bounded wait the count begins with the other eye. The line says `not known`. The late eye has `came` 0 until it is placed, and then a new line says so |

The two bounds are in `live.json`, as `lining_up`: `images` (32, whole number) and `wait_ms` (number, ms; its value is set when this is built). Neither is ever null. wl-xpreproc asked for them, to tell a normal start from one with a lost eye.

This refines what was agreed. "The first trigger both saw" cannot be known at the first image, because the pulses already run and nothing says which one an image is of. So the count begins a little later, once it is known.

**What stays possible:** a camera slower by a whole period that was lined up as if it had missed one, until its delay is learned; two cameras with different camera files, where arrivals cannot be compared; a silence or a slip within a count (cases 3a and 5). The barcode finds each.

### A camera that is always slower

If one camera's images always come a whole period later, lining up by arrivals would put every count apart. The barcode shows the true offset, so what remains of the arrivals' offset is that camera's delay. **Once proven, it is carried into the later counts** and taken off the arrivals' hint and the lining up.

| Question | Answer (PROPOSED) |
|---|---|
| What proves it | A run proven by §4.6. The delay is that run's arrivals' offset less the proven shift, a whole number of periods, 1 or more. One frame, or two alike, is not enough: a false shift can last for many |
| Where it is kept | In the tracker, and in what `xeyes-run` keeps for a restart. Not in a settings file |
| Where it is recorded | The event `camera_delay`, below: when it is proven or forgotten, and among the first lines of each recording that begins with one |
| When it is forgotten | Another camera file, another rate, another camera (by its serial number), a program started afresh, or a proven run that shows another delay |
| After a restart by `xeyes-run` | It is kept. This is where it is needed most, since each restart lines up anew. The cameras are opened again, so it may have changed: until a proven run confirms it, the event says `kept` |
| What if it is wrong | The hint is wrong, and the count may begin apart. No state is wrong, because only the barcode or the box gives one. The next proven run says `apart`, a reader shifts, and the delay is forgotten |

| Field of `camera_delay` | Type | Unit | Meaning | Null when |
|---|---|---|---|---|
| `eye` | text | – | `left` or `right`: the slower camera | Never |
| `periods` | whole number | periods | How much later its images come than the other's | Never |
| `state` | text | – | `proven`, `kept` (from before a restart, not confirmed yet) or `forgotten` | Never |
| `why` | text | – | In words | Never |

Its reader is wl-xpreproc, as a note. Its own check by barcode does not need it.


## 6. What a reader must refuse

"Refuse" means what the fault touches, and nothing more: the recording for its format and names, and only that count, or that piece of it, for a fault within it. Version 1's refusals stay.

| What it meets | What it does |
|---|---|
| `format` or `version` other than `xgaze-files` 2, also `xeyes-files` 1 | Refuse the recording |
| `DONE` whose `system` is not `xgaze`, or a session folder not named `xgaze` | Refuse the session |
| `eyes_compared` with an unknown `state`, `behind` or `by` | Refuse the count |
| `eyes_compared` that contradicts itself: `apart` without `behind` or with `triggers` below 1; `together` with `triggers` other than 0; either of them without `by`, or with a `suspected_` field; `not known` with `behind`, `triggers` or `by` | Refuse the count |
| `eyes_compared` for a count the recording does not have, or with a `first` before that count's first row | Refuse the recording |
| `time_of` above 2, or one that names an eye whose `came` is 0 | Refuse the piece |
| `time_of` 0 in a row where an image came, or not 0 in a row where none did | Refuse the piece |
| The reader's own comparison of the barcodes is clear and contradicts a line by `barcode` or `box` | Refuse the piece |
| That comparison is clear, and the state is `not known` or there is no line (a killed recording) | Do **not** refuse. The reader may go by its own, and notes it |
| Two stretches, each placed by its own barcode, that give one trigger to two images of one eye | Refuse the piece |
| Rows whose answer is `not known` | Do **not** refuse. Each eye is good by itself. Do not pair the two eyes |
| Rows whose answer is `apart` | Do **not** refuse. Shift by `triggers`. Never pair them as they stand |
| One of §7.1's four warnings, or `camera_delay`, with an unknown `eye` | Do **not** refuse. Keep it as a note |
| An event, a key, a column or a flag bit it does not know | Do **not** refuse. Keep an event as a note, pass over the rest (§9) |

A cut last line in `events.jsonl` of a killed recording stays allowed, as in version 1. The rows it would have covered are then `not known`.

## 7. What the files cannot say yet

### 7.1 Taken in

**That P1 was chosen by a guess (weakness A3).** Where two spots look alike, one is taken. The program knows this for each image. Version 1 does not store it.

| Name | Offset | Type | Unit | Meaning | Null when |
|---|---|---|---|---|---|
| `left_found_flags` | 263 | u8 | bits | Bit 0: this image's P1 was chosen by a guess. Bits 1 to 7: not used, 0 | 0 where no image came or nobody looked |
| `right_found_flags` | 439 | u8 | bits | The same for the right eye | The same |

The bits are named in `live.json`. Reader: wl-xpreproc, which will mark these samples and leave them out of its calibration fits.

**A wrong guess can spoil both signals, coarse and fine, by the whole distance between the two spots, with both marks good.** The finder looks for P4 at a place worked out from each P1 candidate, within a circle (`p4()` in `src/finder.cpp`). Where the two spots are near each other, both searches find the *same* P4. P4 then cannot tell which spot is P1, and fine, P1 − P4, is wrong by what P1 is wrong by. SIMULATED with this repository's reference finder and judge (`wl_xeyes/finder.py`, `validity.py`), a second spot like P1 beside a clear P4:

| Second spot's distance | Where it lies nearer the pupil's center than P1 | On P1's other side |
|---|---|---|
| 0.3, 0.4 and 0.5 mm | It was taken for P1. Fine and coarse were both off by 0.3, 0.4 and 0.5 mm, both marked good, bit 0 on | P1 was taken. Both were right, bit 0 on |
| 0.6, 0.7 and 1.0 mm | P4 told them apart. Fine was right | Fine was right |

These distances are for one simulated eye at one gaze angle. Where no spot has a P4, the choice is a guess at any distance, but then there is no fine number at all. **So where bit 0 is on, mark both signals of that eye.** The bit says "may be wrong", not "wrong". The live sample carries such a fine number as good too, and today's warning speaks of the coarse signal only: XY-122.

This takes each eye's last free byte. Seven bits are left for later, for example for XY-044 and XY-111.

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
| A mark for the pupil's size (XY-094) | A rule does it. See below |
| Incomplete images (XY-095) | The camera interface cannot report them yet. The row then has `came` 0, and an event can be added |
| Block sums (XY-045), pupil misfit (XY-048), lids in a blink (XY-041), P4 patches where none was found (XY-040) | No reader has asked. Each can be added later |
| XY-042, XY-046, XY-047, XY-055, XY-068, XY-069, XY-073, XY-077 | None needs a new version under §9. Each waits on its own work |

**The rule for `pupil_mm`,** by `judged_coarse_mark`:

| Mark | `pupil_mm` |
|---|---|
| 0, good | Use it |
| 2, P1 lost | Measured, but not checked. Leave it out, or keep it marked as such. Never mix it with the first kind |
| Any other | Do not use it |

The pupil's edge is traced without P1, so losing P1 does not spoil the measurement itself. But P1 is what tells the pupil from another dark place: the finder prefers a dark place with a P1 in it. SIMULATED, P1 taken out of the image, 60 eyes with pupils of 2 to 7 mm:

| Scene, mark 2 only | Images | Off by more than 0.1 mm | Most |
|---|---|---|---|
| Nothing else dark, P1 seen just before or never | 240 | 0 | 0.017 mm |
| A second dark place, P1 seen just before | 83 | 16 | 2.7 mm |
| A second dark place, P1 never seen | 177 | 96 | 2.7 mm |

The second dark place was a made-up disk of 1.2 to 2.7 mm radius beside the pupil. How often a real image has one is not known.

## 8. Sizes

CALCULATED at 500 images a second, both eyes together.

| File | Version 1 | Version 2 |
|---|---|---|
| `live.bin` | 440 bytes a row, 220,000 bytes a second, 0.79 GB an hour | The same |
| `patches.bin`, small patches | 2,344 bytes a row, 1,172,000 bytes a second, 4.2 GB an hour | The same |
| `exchanges.bin` | about 400 bytes a second | The same |
| `events.jsonl` | – | About 400 bytes more for each `eyes_compared` line: two in a normal count, and two more for each slip. A warning's line is of the same order |

For comparison, shape A with 8 bytes in a row would add 4,000 bytes a second. Size did not decide between the shapes. The truth being known late did.

## 9. What may be added without a version 3

Version 1 says that any new event or column is a new version. That made four warnings wait. **For version 2, agreed by wl-xpreproc:** a new event, JSON key, column or flag bit is an addition and no new version, if a reader that does not know it still reads everything else rightly. A column may make the row longer: a reader takes offsets and the row's size from `live.json`, never from the page.

**`revision`**, a whole number in `live.json`, never null, says which additions the program could write. It is 1 for this design and goes up by 1 with each release that adds something. The contract page lists each addition with its date and its revision. Without it, a file with no `p1_dim` line could not say whether P1 was never dim or the program could not say so yet. A reader never refuses a revision it does not know.

Everything else is version 3: a changed meaning, unit, type or name, something taken away, or anything a reader must know in order not to go wrong. A new value of `eyes_compared`'s `state`, `behind` or `by` is version 3.

## 10. Golden files to make

All in `tests/golden/files-v2/` unless said otherwise. Each is written by the program itself.

| Name | What it shows |
|---|---|
| `1000`, `500`, `storage`, `killed`, `pieces`, `absent`, `missed` | Version 1's cases again, with the new names, `time_of` and `eyes_compared` |
| `late-eye` | Case 2: one recording 1 trigger behind on the right, one 2 behind on the left. A hint, then proven by barcode |
| `slow-camera` | The same arrivals, but the barcode says `together`. `camera_delay` is proven, and the next count begins with the hint right |
| `lost-and-back` | Case 3a in recording 1. Case 3b in recordings 2 and 3 |
| `lined-up` | Case 4: a restart while pulses run |
| `silent-slip` | Case 5, both patterns, once each. The matcher writes no event, and the barcode finds the slip. Pattern 1 is in it only until XY-121 is fixed; then pattern 1 shows `camera_clock_set` |
| `arrivals-only` | A stretch apart by arrivals, with no barcode to prove it: `not known` with a hint of 1, to the end |
| `apart-one-eye` | A proven apart stretch, where in some rows only the behind eye's image came. `time_of` changes from row to row, and one eye's barcode column still reads as one line |
| `read-offset` | No slip. The right camera always reads the line 50 µs later than the left, and the clocks drift until the edges have passed both reads. Once at 500 and once at 1000 a second. The state is `not known`, then `together`, and never `apart`, though many frames show a shift of 1 at 1000 a second. Then the same again with the published input delays (§4.6) added, the left at 5 V and the right at 3 V: in some frames the rises then show a shift that the falls do not, and still never `apart` |
| `jitter` | Timing jitter in `camera_ns`, `arrived_ns` and where the line is read, some of it at the line's edges. The amounts are made up and stated in the folder. No camera of ours has been measured, so a golden with real jitter must wait for one (XY-002) |
| `not-known` | Two cameras with different camera files and no barcode; and a recording killed before its first `eyes_compared` |
| `warnings` | `found_flags` bit 0, and the four new events, each begun and ended |
| `refused` | One small recording for each refusal in §6. These are made by changing a good one, and the folder says so |
| `tests/golden/deeper-v2/` | `deeper-v1` again with the new names: `DONE`, `recordings.json`, the storage's mark, packed video |

## 11. Open points

### For wl-xpreproc

None. Answered 2026-12-23: §4.6's rule is used on both sides, since wl-xpreproc refuses a piece where the two differ; the wait at 1000 a second, minutes at times and endless without drift, is accepted until the eye box counts; the `suspected_` form is good; a count's first second or so may stay `not known`; each stretch can be placed by its own barcode **if it is at least 2 s long and holds two whole barcodes**. wl-xpreproc leaves shorter ones out, with a note. It marks both signals where P1 was guessed, and takes `pupil_mm` at mark 0 only.

### For the lab's owner

None. Whether a restart waits until the eyes are lined up was our call: it waits (§5).

### For others, once this is agreed

- wl-xcon gives `open` a `folder` that ends in `xgaze`. The control page and its golden pairs change with it.
- The eye box holds its pulses until the tracker says that both cameras are armed (XY-003).

## 12. What wl-xpreproc's review changed

| It asked for | Taken in | Where |
|---|---|---|
| A. Compare by barcode all the time | Yes | §4.6, case 5 |
| B. Only `barcode` or `box` permits a shift | Yes, and arrivals no longer give a state at all | §4.3 |
| C. Carry a proven delay forward | Yes, also through a restart by `xeyes-run` | §5 |
| 1. The bounded wait in `live.json` | Yes, `lining_up` | §5 |
| 2. State that two stretches never claim one trigger for one eye | Only if each is placed by its own barcode. Counted on from the stretch before, they can, if the eye that is not behind slips. Example: left is behind by 1, then right slips by 2 and is now behind by 1. Row numbers now count from the left eye, one trigger later | §4.3 |
| 4. One eye's barcode column through a stretch | Yes | §4.4 |
| 5. Does a wrong P1 spoil the fine signal? | Yes, it can. Mark both | §7.1 |
| 6. Is `pupil_mm` good with P1 lost? | Usually, but nothing checks it | §7.2 |
| 7. `revision` | Yes | §9 |
| Refuse only the count or piece; unknown eye in a warning is a note | Yes | §6 |
| Four golden files | Yes. Jitter is made up until a camera is measured | §10 |
| The rule for the barcode decision | A draft, simulated | §4.6 |
| Second review: a fixed read offset gives false proofs | Yes, reproduced. The rule is new | §4.6 |
| Second review: let the arrivals confirm a change of one | In part. They end a run, but prove nothing, since they mislead when a camera's delay changes | §4.6 |
| Second review: several frames at a count's start | Yes, and for every answer at 1000 a second: a whole pass, not a number of frames | §4.6 |
| Third review: rises and falls delayed differently, and differently in the two cameras | Simulated with Teledyne's figures and a sweep. No false answer, so the rule stays. Added to the golden `read-offset` | §4.6, §10 |
