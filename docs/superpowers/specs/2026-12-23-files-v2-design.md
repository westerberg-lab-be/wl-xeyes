# The recording files, version 2: design

**Status: agreed with wl-xpreproc as a whole, 2026-12-23 (59f438a), with §4.6's rule and the wait at 1000 a second.** Since then one more case was simulated, inputs that delay rises and falls differently (§4.6). The rule held and did not change. §12 lists what its reviews changed. Nothing here is built.

**Extended 2026-12-25, and reviewed by wl-xsavefile** (wl-xpreproc's name now) the same day: yes to all five questions, with changes that §26 lists. An independent review followed; §27 lists what that changed. Part 2, sections 13 to 27, takes in the approved storage design, the eye box's needs, and images that came incomplete. In sections 1 to 12 only the notes marked **[new 2026-12-25]** are new.

What it changes: [the files, version 1](../../contracts/xeyes-files.md), called "the contract page" below. What is not named here stays as that page has it.

**Labels.** CALCULATED = arithmetic from the format, not measured. PROPOSED = the choice made here. SIMULATED = this repository's own code on made-up input. No timing in this document was measured.

## 1. In short

1. The stored name becomes `xgaze`. The program and the package stay `wl-xeyes` for now (§3). **[new 2026-12-25]** They have since been renamed too, to `wl-xgaze` (§3).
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

**When the package is renamed,** the program names in the second table change as text. No reader may decide anything by them, so that is no new version. **[new 2026-12-25]** This has happened: version 2 begins with `program.name` `wl-xgaze` and the programs `xgaze-copy`, `xgaze-track` and `xgaze-run`. Where this page says `xeyes-run`, read `xgaze-run`; for `wl_xeyes/`, `wl_xgaze/`.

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

The four bytes after it stay reserved and 0. **[new 2026-12-25]** The first two of them, 84 and 85, are now `left_in_doubt` and `right_in_doubt` (§22). `time_of` records what was done, and nothing about the two eyes against each other. So it stays right whatever is found out later.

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

**[new 2026-12-25] Put off, not dropped (wl-xsavefile agrees, 2026-12-25).** The planned cameras do not read the barcode's line, and the eye box proves each image's pulse. So nothing would ever feed this rule. It is built if a camera comes that reads the line. The event `eyes_compared` stays with all its fields, and so does its reader. Without the box the state is `not known` throughout; with it, `by` is `box` (§22). The value `barcode` stays allowed.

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

**[new 2026-12-25] Lining up by arrivals is put off too.** With the eye box, an eye is started at a named pulse (the eye box plan's Tasks 13 and 18), which gives its place at once. So nothing here changes what happens after a restart. `lining_up` in `live.json` is null, and `cameras_apart` warns as today. What follows holds if §4.6 is ever built.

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

**[new 2026-12-25] Put off with §4.6,** which it rests on: no `camera_delay` is written.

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

**[new 2026-12-25] The guess is gone, so its bit gets another meaning.** Since 2026-12-23 the tracker no longer chooses between two spots alike: it gives no signal (the owner's choice), and the row says that P1 was lost. Bit 0 would never be on. PROPOSED instead, for the same byte:

| Bit | Meaning: P1 is not given for this image, because |
|---|---|
| 0 | Two spots could each be it (`p1_two` in the finder) |
| 1 | The spot that would be it is too dim beside what P1 was (`p1_too_dim`) |

A reader has nothing to mark by them, since the eye's mark is already not good. They say why. The paragraphs above on a wrong guess stay as the record of what led to this.

This takes each eye's last free byte. Seven bits are left for later, for example for XY-044 and XY-111.

**Four warnings that are on the console only (weaknesses A4 and A5, XY-114).** The owner's rule of 2026-12-13 is that every warning shown is recorded. Each has the form of `lamp_dim`: it begins with its own line, and `fault_over` ends it.

| Event | Fields | Written when the console warns that |
|---|---|---|
| `p1_dim` | `eye`, `why` | P1 no longer fills the camera's range in 10% or more of the images that show it |
| `p1_guessed` | `eye`, `why` | P1 was chosen by a guess in some images |
| `image_soft` | `eye`, `why` | P1 or P4 has become wider by half of the way to where it is lost |
| `eye_moved` | `eye`, `why` | The eye's place in the image moved by 0.5 mm or more |

**[new 2026-12-25]** For the same reason `p1_guessed` is replaced by two events of the same form: **`p1_two`** (two spots look alike, and there is no signal until one is gone) and **`p1_too_dim`** (the one spot in view is too dim to be believed). So there are five.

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
| Exposure and gain on each change (XY-116) | The exposure is in every row. The gain is in the video's header. No real camera is connected yet (XY-002), so what it can report is not known. It can be added later. **[new 2026-12-25]** Taken in as an event, `camera_set` (§22) |
| Two glints that make one patch (XY-119) | A question for the finder. It needs no field |
| Why a mark was given, as bits (XY-044) | It waits for the tuning that defines the reasons. It then goes into `found_flags` |
| A mark for the pupil's size (XY-094) | A rule does it. See below |
| Incomplete images (XY-095) | The camera interface cannot report them yet. The row then has `came` 0, and an event can be added. **[new 2026-12-25]** It can report them now, and the event is taken in: `image_incomplete` (§22) |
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

**[new 2026-12-25]** `late-eye`, `slow-camera`, `lost-and-back`, `lined-up`, `silent-slip`, `arrivals-only`, `apart-one-eye`, `read-offset` and `jitter` are put off with §4.6. `not-known` stays. `together` and `apart` are shown by `box` (§24).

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
| `warnings` | `found_flags` bit 0, and the four new events, each begun and ended. **[new 2026-12-25]** Bits 0 and 1, and five events (§7.1) |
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

---

# Part 2: new since the agreement (2026-12-25)

**Status: reviewed by wl-xsavefile 2026-12-25 (at 96abb7c), its changes taken in (§26), then by an independent reviewer (§27). Nothing of it is built, and nothing in it was measured.** The plan: [the files, version 2](../plans/2026-12-25-files-v2.md). Sections 1 to 12 are as agreed on 2026-12-23, but for the notes marked **[new 2026-12-25]**. The lab's owner approved the storage design that this follows, and told us to go ahead with the tracker's share ([decisions](../../decisions.md#recording)). "The storage design" below is wl-xsavefile's, of 2026-12-25; its decisions are cited as D3, D11 and so on.

More labels: ASSUMED = a number nobody has measured. TARGET = what we want of a speed. All sizes are CALCULATED for images of 1200 x 478 pixels at 8 bits with their 72-byte header (573,672 bytes), 1000 a second, two eyes. 1 GB is 10^9 bytes.

## 13. In short, and words

1. **During a session** each eye's every 4th image goes to the drive as it comes. The other three quarters wait 30 seconds in memory, and only those near a blink or a loss, or in a regular check, are written (§14, §21).
2. **After the session** the rig makes a small lossy video of the 4th images and a very small one, each with a table that names every frame's row (§15). It checks each against the 4th images (§16), and only then may remove those.
3. **Measurements go first, under `DONE`.** Video and whole images follow, outside the session's folder, under a marker of their own, `VIDEO_DONE` (§17).
4. **New files:** the pupil's outline (§18), one whole image a second (§19), the eye box's record of every pulse (§22). The iris strip is left out until a real eye shows texture (§19).
5. **The setting** `eye_video` comes with `open`. If it is missing or not understood, everything is kept, and it is said (§20).
6. **An image that came incomplete** is told from one that never came, and a row says how far its pulse number was in doubt (§22).

| Word | Meaning |
|---|---|
| 4th image | The image of a row whose `pulse` is divisible by 4: 250 a second at 1000 |
| original | Any other image that is kept as the camera sent it: near a blink or a loss, in a regular check, at the start and the end |
| whole image | The first 4th image that came in each second of pulses. It is kept forever, without loss |
| small copy, very small video | Lossy videos made from the 4th images after the session |
| the one-time test | The storage design's comparison on real images of several animals (its section 4). Until it has passed, no image is deleted anywhere |

The storage design counts the 4th images apart from "originals". So does this page.

**What an old reader refuses on.** `version` 2 in `live.json`, beside the new `format`. Either alone is enough. Checked 2026-12-25 on a copy of a version 1 golden recording: with `version` 2 alone, with the new `format` alone, and with both, our version 1 reader (`files.open`, `recordings`, `whole`) refuses the recording. What the tests show of this today:

| Program | Refuses another version? | Shown by |
|---|---|---|
| `wl_xgaze/files.py` | Yes | `test_what_is_not_such_a_session_is_refused`, with version 7 and with another format. Not with 2 |
| `xgaze-retrack` | Yes, in `src/record_again.cpp` | **No test** |
| `xgaze-copy` | **No. It never looks at the format or the version** | – |

So the first test to write is one that gives a version 2 recording to all three as they are now. An old `xgaze-copy` must not handle a version 2 session: it would write a `DONE` by version 1's rules.

## 14. Every 4th image, during the session

**The rule (PROPOSED).** The image of an eye is a 4th image if it has a row and that row's `pulse` divided by 4 leaves 0. Both eyes follow the same rule, so the two images of a row are kept together. The 4 is `video.every_nth` in `live.json`, and a reader takes it from there. At 500 a second the 4th images are 125 a second, not 250.

| Case | What holds |
|---|---|
| The pulse number is unproved (§22) | The number the row was written with decides. A later proof moves nothing, because rows are never renumbered |
| A count starts over | The rule begins again at the new count's pulse 0. Across the border, two 4th images may lie closer together or further apart than 4 periods. A reader takes times from `live.bin` and never counts in fours |
| The 4th image did not come, or came incomplete | A gap. **No neighbor takes its place** |
| An image came twice | Only the first is a 4th image. The second is treated as an original |
| An image has no row (`no_row`) | It is never a 4th image. It is an original if it lies in a kept stretch. **Nobody has to correct this afterward:** no image goes to the drive before its row is settled, about 0.3 s after it came, and the recorder's thread sorts it then |
| `full` video | The same files. "Full" only means that every other image is kept too |

**Files.** 4th images: `video/left-fourth-0001.ximg` and its `.json`, a minute each, a new file where a count starts over, as version 1's files. Originals: `video/left-0001.ximg`, as in version 1, **without the 4th images**. So no image is held twice. Version 1's file for one image every 100 ms (`left-every-0001.ximg`, `condensed_every_ms`) goes away: the 4th images hold more than it did.

**A kept stretch stays gapless.** The 4th images in it are in the 4th file only. So before a 4th file is replaced, `xgaze-copy` copies those images out unchanged, into `left-kept-0001.ximg` and its `.json`, with the number of the 4th file (kind `kept`). An image is copied if the recording's rule (§21), worked out again from `live.bin` and `live.json`, keeps its row, **or** if an original up to 3 pulses from it is in a file. Either is enough, so a doubt keeps it. Each image is read back and compared with its sum in the 4th file. If a file has none in a kept stretch, that is written in the small copy's description (`kept`: 0). A `kept` file is an original to everybody after: packed, sent, and deleted by the lab's storage when the originals are.

**One call for a reader**, in `wl_xgaze/files.py`: `images(eye, fourth=True)` hands out every 4th image in the order of the rows, wherever it lies. **It looks for each in this order and takes the first: the 4th file, raw or packed; the `kept` file; the whole images; the small copy.** So an exact one is always taken before a lossy one, and none comes twice. It finds the files by `video.json`, or by their names before there is one, and an image in them by its `restarts` and `pulse`. With each comes its row and `exact`, true for the camera's own pixels and false for a decoded lossy frame. `exact=True` as an argument refuses the lossy ones. `images(eye)` hands out all that is kept, originals and 4th images woven together by `restarts` and `pulse`. Nobody else needs to know which file holds what. wl-xsavefile accepts AV1 on the condition that this one call decodes it. The call starts dav1d's own program, `dav1d -i FILE.ivf --muxer yuv -o -`, which writes the frames to a pipe, and takes the rows from the table. (Read in dav1d 1.5.5's source, `tools/output/yuv.c` and `tools/dav1d_cli_parse.c`, 2026-12-25; not tried.) So a reader's machine needs that program, and none of ours.

| | |
|---|---|
| Missing | No 4th files and no small copy: the call says so by §20's rule. **If the caller gave no video folder, the answer is "not known"**, never "lost" |
| After a kill | Every whole image in the file still reads. The file has no `.json`, as in version 1. What waited in memory for the drive is gone |
| The drive is too slow | A 4th image goes to the drive before any original that waits. What does not fit is dropped, never waited for, and counted in `video_lost` |

**A change to an event.** `video_lost` gets `kind` (`original` or `fourth`), `restarts`, `first` and `last` (pulses) beside its `count`, so that a reader can tell which images were lost and not only how many.

## 15. After the session: two lossy videos

`xgaze-copy` makes them. As today it does nothing while a session is being recorded.

| | Small copy | Very small video |
|---|---|---|
| Made from | Every 4th image | Every 10th of the 4th images (`pulse` divisible by 40) |
| Images a second, an eye | 250 | 25 |
| Size | As recorded, 1200 x 478 | Half in each direction, the mean of 2 x 2 pixels |
| Both eyes, an hour | 9 to 18 GB, ASSUMED: 5 to 10 kB an image | The storage design has 1.6 GB for seven cameras together, ASSUMED |
| Made at | `original`, `small` | Always |
| Files, for example | `left-small-0001.ivf`, `.rows`, `.json` | `left-tiny-0001.ivf`, `.rows`, `.json` |

**One 4th file makes one small and one very small file, with the same number, and nothing else goes into them.** So a program that was stopped loses at most one file's work, each file is checked and trusted by itself, and several can be made at once.

**The table, `.rows`.** Bare records, one for each frame of the video, in the same order. Frame number n of the video belongs to record number n.

| Offset | Type | Name | Meaning |
|---|---|---|---|
| 0 | u64 | `row` | Which row of `live.bin`, from 0 |
| 8 | u64 | `pulse` | That row's pulse |
| 16 | u32 | `run` | That row's run |
| 20 | u32 | `restarts` | That row's count |

24 bytes a frame, 0.04 GB an hour for the small copies of both eyes. **At `minimal`, where no small copy is made, the table of the 4th file is written and sent alone** (`left-fourth-0001.rows`). It is the only thing that says which 4th images there had been. **A missing image has no record and no frame**: a reader sees it as a jump in `pulse`. No frame is ever repeated to fill a gap. Each frame's own time stamp in the video is its `row`, so a player shows it at the right moment, but **the table decides**.

**The description, `.json`, is written last.**

| Field of `xgaze-small-video`, `version` 1 | Type | Meaning |
|---|---|---|
| `format`, `version`, `recording` | text, number, text | As in the other files |
| `eye`, `kind` | text | `left` or `right`; `small` or `tiny` |
| `made_from` | `{file, bytes, blake3}` | The 4th file |
| `video`, `rows` | `{file, bytes, blake3}` | The `.ivf` and the `.rows` |
| `frames` | number | How many, in both |
| `first`, `last` | `{restarts, pulse}` | Of the first and the last frame, **both included** |
| `width`, `height`, `padded_width`, `padded_height`, `shrink` | numbers | Before and after padding; `shrink` 1 or 2 |
| `bits_in`, `bits` | numbers | The camera's, and the video's: 8 |
| `encoder` | `{name, version, settings}` | `settings` as the encoder was given them, in the order of their names |
| `kept` | number | How many of the 4th file's images were copied out unchanged (§14). Null: not looked at |
| `checked` | `{passed, why, images, um_per_px, limits, largest, median}` | §16's result. `limits`, `largest` and `median` have `pupil_percent`, `fine_x_um`, `fine_y_um`, `coarse_x_um`, `coarse_y_um`; for `tiny` only `gray`. Null: not worked out |

| | |
|---|---|
| Missing | The 4th file is there: read that. It is not: "lost", or "not kept by choice" where `video.json` says so (§17) |
| After a kill | A video or a table without its description is no copy. The next run removes and makes it again. The 4th file is still there, because nothing is removed before §17's rule allows it |

### Which codec and container (PROPOSED)

**AV1, written by SVT-AV1, read by dav1d, in an IVF file.** All read on the projects' own pages, 2026-12-25, but IVF's:

| | What for | License | Read in |
|---|---|---|---|
| [SVT-AV1](https://gitlab.com/AOMediaCodec/SVT-AV1), 4.3.0, 2026-11-02 | Encoding | BSD 3-Clause Clear, and the Alliance for Open Media Patent License 1.0, which is free of charge and must go with any copy we give away | Its `LICENSE.md` and `PATENTS.md` |
| [dav1d](https://code.videolan.org/videolan/dav1d), 1.5.5, 2026-11-17 | Decoding, for the check and for readers | BSD 2-Clause | Its `COPYING` |
| IVF | The container: a 32-byte header, then 12 bytes before each frame | A layout, not a library. We write it ourselves | [A wiki's description](https://wiki.multimedia.cx/index.php/Duck_IVF), not the maker's. SVT-AV1's own program writes IVF too |

- **Gray images.** SVT-AV1's page of parameters says that only 4:2:0 color is supported, so our images go in with both color planes at 128. What that costs in size is not known. It takes 8 or 10 bits. We give it 8, the bits the finder sees; 4th images, originals and whole images keep the camera's own depth.
- **Settings:** no film grain, no change of size, a key frame at each file's start and once a second. The quality number and the speed preset come from measurement.
- **Sizes and time stamps come back as they were given** (tried with SVT-AV1 4.3.0 and dav1d 1.5.5, 2026-12-25): sizes not divisible by 8, and odd ones (601 x 240), and in the library time stamps with gaps between them and above 2^32. `tools/measure_after.py` looks at both in every file it makes, and §16's check looks at the rows. **SVT-AV1 refuses a stated rate above 240 images a second**, so it is told 60: a frame is known by its row, never by that rate.

| Not chosen | Why |
|---|---|
| x264, x265 | GPL version 2 (their `COPYING`, read 2026-12-25): needs the owner's yes. They are the fallback if SVT-AV1 is too slow |
| A video card's own encoder | A closed library and a card to buy: needs the owner's yes. It is the other fallback |
| libaom | BSD 2-Clause (its `LICENSE`, read 2026-12-25). UNVERIFIED: that it takes gray alone, and that it is slower than SVT-AV1 |
| Matroska, MP4 | They bring a library or more code of our own, for what the table already does |

The two libraries are named in [the dependencies](../../dependencies.md#expected-by-the-plan-not-used-yet) as expected. They go into `wl.yaml` with the code that uses them. Only `xgaze-copy` gets them, never the program that tracks.

**To be measured before anything is bought:** the size at which §16's limits hold, on simulated eyes first and then on real ones; and how long the tracker PC takes. An 8-hour day has 14.4 million 4th images. To be ready 14 hours later, it must encode, decode and check about 290 images a second, both eyes together, **besides** packing and sending the originals (TARGET). Whether a given processor does that is unknown. **What is held against the 14 hours is all of it at once with every 4th image packed and sent too**: so it is until the one-time test has passed, and always at `original`.

## 16. Checking each copy

After a small file is made, and before its description is written:

1. **Every frame decodes**, and there are as many as the table has records.
2. **The table matches `live.bin`**, both ways. Each record's `row` has that `pulse`, `run` and `restarts`, and that eye's `came` is 1. And every image in the 4th file has a record, and every record an image there.
3. **On one image a second, our finder agrees with itself.** The images are §19's whole images. Those are kept forever, so anybody can repeat the check later. The finder looks at the original and at the decoded frame, with the recording's settings, and without the image before in both cases.

| Compared | May differ by at most |
|---|---|
| Whether each of the pupil, P1 and P4 is found | Not at all |
| The pupil's size | 1 % (D11) |
| Fine position, P1 less P4 | 0.1 degrees (D11) |
| Coarse position, the pupil's center less P1 | 0.1 degrees (D11) |

**Degrees without a calibration.** The rig has none: the maps are wl-xcon's. So a shift in the image becomes degrees by the size of a macaque's eye as our simulated eye has it (0.85 of a person's, ASSUMED). One degree moves fine by 0.122 mm and coarse by 0.076 mm at the eye. Up and down an angled camera sees less of it, so there the limit is 0.8 of that.

| 0.1 degrees is | Sideways | Up and down | Sideways at 30 µm a pixel |
|---|---|---|---|
| Fine | 12.2 µm | 9.8 µm | 0.41 pixels |
| Coarse | 7.6 µm | 6.1 µm | 0.25 pixels |

The limits stand in µm in the description, with each file's largest and median difference. With a calibration, wl-xsavefile can repeat the check in that animal's own degrees. If µm per pixel is not known, the check has not passed.

**How many images may miss the limits? None, at first (PROPOSED).** D11 gives limits and no share. One blurred image at a blink's edge may then fail a good file. That costs only space, since the 4th images then stay. The one-time test will show how often it happens, and only then can a share be chosen.

**The very small video** gets points 1 and 2 with its own images, and no finder: at half size D11's limits mean nothing. Instead, on the same images, the mean difference in gray levels between the frame and the shrunken original is written down. Its limit comes from the one-time test, by a rule of its own (below).

**On failure** the 4th file stays and is sent, packed without loss. The failed copy is kept too and marked `"passed": false`. The session is listed in `video.json` (§17), on the console and by `xgaze-copy`, which ends with 1.

**Until the one-time test has passed, every 4th image and every original of every session is kept and sent**, whatever the checks and the setting say.

### What the one-time test leaves behind

A file that a person puts on the rig, `copy_test.json`. Two parts pass or fail apart, **`small`** and **`tiny`**.

| Field | Type | Meaning |
|---|---|---|
| `format`, `version` | text, number | `xgaze-copy-test`, 1 |
| `report`, `who`, `date` | text | What it rests on, who put it there, when |
| `draft` | true or false | A tool writes true. A person sets false. **Only false counts** |
| `small`, `tiny` | object or null | Null: not passed |
| in each: `encoder` | `{name, version, settings}` | Exactly the same as the copy's |
| `width`, `height`, `bits` | numbers | Of the camera's images, **its bit depth too**. Exactly the same |
| `um_per_px` | `{from, to}` | **Both ends included** |
| `tested_um_per_px` | list of numbers | Every distance that was tested, and passed |
| in `small`: `may_miss` | number | The part of the images that may miss D11's limits. 0 until the test gives a reason |
| in `tiny`: `gray_limit` | number | The largest mean difference in gray levels, itself still allowed |

A file, a part or a field that is missing, damaged, unknown or about something else means "not passed". **Outside the range, or with another encoder, the 4th images are kept and sent.** `video.json` notes the sum of the `copy_test.json` that was used.

**How the range follows from the test.** Order the tested distances by µm per pixel. The range runs from the smallest to the largest of neighboring distances that all passed, both included. One that failed ends it. **It never reaches past what was tested.** One distance alone covers exactly that µm per pixel. So the test should be made at the nearest and the farthest place the camera will stand.

**The very small video has its own pass.** At `minimal` it is all that stays beside the whole images, so passing for the small copy alone is not enough. Its test: a person looks at the very small videos of the test's sessions beside the 4th images and says which are good enough to tell an open eye, a blink, the lid and the direction of gaze. `gray_limit` is the largest mean difference among those called good. **Without a passed `tiny` part no 4th file goes at `minimal`.** At `small` and `original` the small copy stays, and the very small video could be made again from it, so there the `small` part is enough.

## 17. Two markers

| | Measurements | Video and whole images |
|---|---|---|
| Where, on the lab's storage | The session's folder, `<session>/xgaze/` | `video/<session>/xgaze/`, outside it |
| Holds | `live.json`, `live.bin`, `events.jsonl`, `settings.jsonl`, `exchanges.bin`, **`patches.bin`, `outline.bin`, `pulses.bin`** | `<n>/storage.json`, `<n>/video/…` |
| Its list | `recordings.json` | `video.json`: every recording and **whether it is `full`, `condensed` or `none`**, every 4th file and what became of it, each check's result, the setting |
| Its marker, written last and once | `DONE` | **`VIDEO_DONE`** |

`VIDEO_DONE` has exactly `DONE`'s form, wl-xsavefile's DoneMarker version 1: every file of its folder but itself, with size and BLAKE3, and `system: xgaze`. So one piece of code writes both, and one reads both.

**Two changes to version 1.** `patches.bin` moves from the storage root into the session's folder, at the rig too, because it is a measurement and `DONE` must list it. It is 8.4 GB an hour. And `DONE` no longer waits until the video is on the lab's storage. It asks only that wl-xcon has said the session is over, that nobody is writing in the folder, and that every file of it is on the drive and summed. What a killed program left is synced before it is summed, since nobody else did. `recordings.json` loses `stored`, which is now in `video.json`.

**Who is writing: a lock, not a word.** `closed: null` can mean "killed" or "still being written", and version 1's locks lie on the video's side only. So whoever writes in the session's folder `<session>/xgaze/` shares a lock on **that folder** as long as it does: a recorder from before its first file until after its last, and the writers of `session_over.json` and of the lamp band's file. The system takes the lock away when the program is gone, however it went. `DONE` is written only by a program that has the lock alone, taken before the first sum and kept until `DONE` has its name. One lock for the folder does for all recordings, and nobody can begin one in between.

**After `DONE` the folder is closed.** `open` refuses a session folder that holds a `DONE`, and says to use a new session id. `session_over.json` and the lamp band's file are not written there either: the word is not needed any more, and a change of the band still holds for the warning, but is not recorded, and the answer says so. Each looks for `DONE` once it shares the lock.

**While another session records,** this step alone may run (`xgaze-copy --measurements`), because the lock is per session. It reads the files at a stated rate, 200 MB a second at most (ours, not measured), so that it does not take the drive from the recording: about 8 minutes for an 8-hour day. Everything about video still waits.

**What a reader makes of the states:**

| `DONE` | `VIDEO_DONE` | Means |
|---|---|---|
| no | no | The session goes on, or the measurements are not ready. Touch nothing |
| yes | no | The measurements are complete. **Video is still to come: neither lost nor "not kept"** |
| yes | yes | All that was handed over. For what is missing now: §20's table |
| no | yes | The two sets travel apart, so video can be there first. **The measurements are not here yet: wait.** Never refuse for it |

`video.json` says for each recording what kind of video it has, so that nobody has to open `live.json` for it: `full` if any stretch of it was recorded so, `none` if there is none. A session without any video still gets a `VIDEO_DONE`, with a `video.json` that says why. So "none" is never mistaken for "not yet".

**Nothing is ever added under `DONE` or `VIDEO_DONE`,** nor changed. Each lists every file of its folder, so a file that came later is none of the set. A reader passes over it, with a note.

**A listed file may be gone later.** The lab's storage deletes by choice (originals after two weeks) and does not change the marker. So a listed file that is absent, or whose size or sum is wrong, **refuses only itself**. About one that is absent the reader says **"handed over; ask the lab storage's record"**. That record will come as a plain list: the session, the file as `VIDEO_DONE` lists it, when, and why, as a code (wl-xsavefile, 2026-12-25; its shape follows). The reader takes it as an optional argument, and then says what the record says: deleted by choice, and when, or else lost there.

**Measurements read again later** (`xgaze-improved`, by `xgaze-retrack`) therefore get a folder of their own on the lab's storage: `improved/<session>/xgaze/<n>/<k>/`, with `n` the recording and `k` which re-read it is. It holds `improved.json`, `rows.bin` and, beside them in the same folder, written last and once, **`IMPROVED_DONE`**, again in `DONE`'s form. Each re-read is a set by itself, and the next one takes the next `k`. A folder without the marker is no result. What was made on the rig is sent there by `xgaze-copy` (XY-034). Where `improved/` lies is wl-xsavefile's to say; beside `video/` is our proposal.

**The order, and what a stop or a power loss leaves.** Every file is written under another name, synced, and then given its name. Every step can be done again.

| Step | If stopped here |
|---|---|
| 1. `recordings.json`, then `DONE` | No `DONE`: the next run does it again |
| 2. For each 4th file: its CRC-32 against its description, then whole images, small copy, very small video, check; the images of kept stretches, where the file is to be replaced; description | The unfinished one is made again |
| 3. Pack originals, whole images, and the 4th files that stay | As version 1 |
| 4. Send each file to `video/<session>/xgaze/`, read it back, compare its sum | A `.part` there is no file, and is sent again |
| 5. `video.json`, which says what became of each video file | No marker, so nothing was promised |
| 6. `VIDEO_DONE`, read back | No marker: steps 5 and 6 again |
| 7. The rig deletes | It goes on deleting. The marker already allows it |

**What `video.json` says** (`xgaze-video-list`, `version` 1):

| Field | Type | Meaning |
|---|---|---|
| `session`, `eye_video`, `eye_video_from`, `eye_video_sent` | text | §20 |
| `copy_test` | `{blake3, covers_small, covers_tiny}` or null | The `copy_test.json` that was looked at. Null: there was none |
| `recordings` | list | One for each number, as in `recordings.json` |
| in each: `number`, `recording`, `video` | number, text, text | `video` is `full`, `condensed` or `none`: `full` if any stretch was recorded so |
| `hold` | true or false | Whether a hold stood when this was written |
| `fourth` | text | What became of its 4th images: `kept` (every file `sent`, or `damaged` or `lost`), `replaced` (at least one), or `none` (there were none) |
| `settled_lab_ns` | number | When that was settled. After it, no 4th image can be brought back |
| `files` | list | **Every video file the recorder wrote**, and every one made from them |
| in each: `file`, `eye`, `kind` | text | `kind`: `original`, `fourth`, `kept`, `whole`, `small`, `tiny` |
| `restarts`, `first`, `last` | numbers | The pulses of its first and last image, **both included** |
| `images`, `bytes`, `blake3` | numbers, text | As recorded, before packing |
| `fate` | text | `sent`, `replaced`, `damaged` or `lost` |
| `stored_as`, `by`, `why` | text or null | The file on the lab's storage; the copy that replaces it; words, and for `lost` who said it |

| `fate` | Means |
|---|---|
| `sent` | It is on the lab's storage, read back |
| `replaced` | A 4th file that stays behind and will be deleted. `by` is its checked copy |
| `damaged` | It does not match its CRC-32, or does not read to its end. **It is sent as it is**, byte for byte, unpacked. No copy is made from it |
| `lost` | It is gone from the rig, or cannot be read at all. **Only a person can say so** (`xgaze-copy --lost FILE --who NAME`). Until then the run ends with 1 and names the file |

Without the last two, one bad file would keep `VIDEO_DONE` away for good, and with it everything the rig waits to delete.

**When the rig may delete.** An original, a whole image or a video: once it has been read back from the lab's storage and its sum is right, as in version 1. **A 4th file is decided on twice.**

| | At the promise, before `video.json` is written | At the deed, before the file is deleted |
|---|---|---|
| What is asked | Its copy passed §16 (at `minimal`: its very small video). `copy_test.json` covers it: the `small` part, **at `minimal` the `tiny` part**. The setting was given and understood, **and is not `original`**. The recording is not `full`. There is no hold. **Every image of it that lies in a kept stretch is in its `kept` file, compared with its sum** (at `minimal` there are no kept stretches) | **Physical facts only.** `VIDEO_DONE` is on the lab's storage and was read back; `video.json` has the sum the marker lists, and calls this file `replaced`. The copy, the whole images and the `kept` file, if there is one, are there, with their sizes and sums. The file is still the one that was promised, by its size and BLAKE3. There is no hold |
| If not | `sent`: it goes to the lab's storage | It stays on the rig, and that is said |

The second look does not ask `copy_test.json` again. Whoever changed it meanwhile would otherwise leave files that were neither sent nor deleted. **Whatever is missing or cannot be read means no.** `video.json` is the record of the deletion that the storage design asks for.

**A hold.** A file `hold.json` beside a recording's `storage.json` on the rig keeps every image of that recording. That it is there is enough: one that is empty or damaged holds too. While it is there, 4th files are `sent` and none is deleted. A person sets and lifts it (`xgaze-copy --hold`, `--release`, both with `--who`). One that comes after the promise keeps the files on the rig until it is lifted. A `full` recording needs none: it is held by being `full`.

**Full-quality sessions keep every 4th image unchanged** (the lab's owner, 2026-12-25: "Yes, keep them"), for the whole session, about three sessions an animal. Two things carry it, by when the choice is made:

| Chosen | Carried by | Why |
|---|---|---|
| Before the session opens | **`eye_video` `original`.** Every 4th file is `sent` | It is already in `open`, in `live.json` and in `video.json`. The rule is one more condition at the promise, and no person has to remember anything |
| After it opened, before the rig clears it | **A hold** on each of its recordings, set by a person | `live.json` is never changed afterward, and `eye_video` cannot change during a session |
| Later | **Nothing. It cannot be done** | The 4th images are gone. What the lab's storage raises to `original` afterward keeps the originals only |

**Until when is said, not left to be found out.** The limit is the promise: the moment `video.json` is written. It has no fixed hour, since it depends on when `xgaze-copy` gets there. So `state` lists the sessions that can still be kept whole (`storage.can_keep_fourth`), and the console shows for each: "Every 4th image can still be kept, until this session's video is handed over." `video.json` says how it ended: `fourth` is `kept` or `replaced`, and `settled_lab_ns` is when. A hold that comes after that is refused a promise it cannot keep: the answer says that the 4th images were not handed over, and that those still on the rig stay there until the hold is lifted.

As before, nobody else removes anything at the rig: wl-xsavefile's software does not (its answer, 2026-12-25).

**The session's folder stays at the rig until `VIDEO_DONE`.** **No program clears it. A person does,** by wl-xsavefile's list, which waits for `VIDEO_DONE` (settled with wl-xcon and wl-xsavefile, 2026-12-25). The check needs `live.bin`, and so does a table. If the folder is not there, no copy passes and nothing is deleted.

**No real session is recorded between the plan's Tasks 13b and 26a.** In that time `DONE` is written, but no program can finish the video. There is no camera yet either.

## 18. The pupil's outline: `outline.bin`

The finder looks for the pupil's edge in 64 directions. Version 1 keeps the ellipse and drops the points.

A file of its own beside `live.bin`, one record for each row in which a pupil was found in either eye, as `patches.bin` does it. In the row, its 288 bytes would make each row 65 % longer for every reader, most of whom do not want it.

| Offset, left / right | Type | Name | Unit | Meaning |
|---|---|---|---|---|
| 0 | u64 | `row` | – | Which row of `live.bin` |
| 8 / 152 | f32 x 2 | `from` | px | The point in the image from which the distances are measured. NaN: no outline of this eye |
| 16 / 160 | u64 | `used` | bits | Bit k: the final ellipse was fitted to direction k |
| 24 / 168 | u16 x 64 | `distance` | 1/64 px | From `from` to the edge in direction k. 65535: no edge found |

296 bytes, 1.07 GB an hour at most. The storage design has 0.9, for the distances alone.

- **Direction k** points along (cos, sin) of k x 360/64 degrees, with x to the right and y **down** in the image.
- `from` is the center the finder started from. It is not the ellipse's center in the row, which is found afterward. Without it the distances could not be placed.
- **"Found" is a distance below 65535. "Used" is the bit.** An edge can be found and not used, where a lid or a reflection cuts the pupil: it is then too far from the ellipse. Whoever wants the pupil's shape takes the used ones, and whoever studies lids takes the others too.
- A u16 in 1/64 pixel reaches 1023 pixels, in steps far below what an edge can be found to. A f32 would double the file.
- The number of directions is in `live.json` (`outline.directions`, 64). The setting `pupil_rays` allows 16 to 256 today. **A recording takes 64 only**, and `set` refuses another during a session.

| | |
|---|---|
| Missing | The ellipse in the row still stands. It can be found again only from kept images. `live.json` says whether the program wrote one |
| After a kill | Whole records read. It ends where `live.bin` ends, or a little before |

## 19. One whole image a second, and the iris strip

**Whole images.** The first 4th image of each eye that came in each second of pulses (`pulse` divided by the rate, without the remainder). They are copied out of the 4th files after the session, so during a session nothing is written twice. Packed without loss as version 1 packs video: `left-whole-0001.ximz` and its `.json`. 4.1 GB an hour before packing, for both eyes. If no 4th image came in a second, there is none for it. If the program was killed, they are made from the 4th files that are there.

**The iris strip is left out (PROPOSED).** It would nearly double the measurements (10 GB an hour beside 11), and nobody knows yet whether an eye at this scale shows enough texture to follow. A format made now would fix the strip's shape and place without having seen one. Nothing is lost by waiting: until the one-time test has passed, every 4th image is kept, and the strip can be cut from those. When an hour of a real eye shows texture, it is an addition under §9, with no version 3.

## 20. The setting `eye_video`

wl-xcon sends two fields with `open`, from its own record of the session:

| Field | Values | Where it is kept |
|---|---|---|
| `eye_video` | `original`, `small`, `minimal` | `live.json`, `video.json` |
| `eye_video_from` | Text: where wl-xcon has it from | The same |

| `eye_video` | During the session | After it, once the one-time test has passed |
|---|---|---|
| `original` | 4th images and originals | Small copy and very small video. **Originals and every 4th image are sent, unchanged** (§17) |
| `small` | The same | Small copy and very small video. Originals are sent, **gapless, with the 4th images of their stretches** (§14); 4th files are replaced. How long the lab keeps the originals is wl-xsavefile's to decide |
| `minimal` | 4th images only, once the test's `tiny` part has passed | Very small video, whole images. No small copy, no originals |
| Missing, or anything else | As `original` | As `original`, and the rig deletes only what is on the lab's storage |

- **Missing or not understood is never refused.** It is recorded as `original`, with `eye_video_from` "not given" and what was sent, if anything, in `eye_video_sent` (cut at 64 bytes). It is a warning on the console and in `state`, for as long as the session is open, and the event `eye_video_not_given`. This is an exception to the control page's rule that an unknown value refuses the whole command.
- **Before the one-time test has passed, `minimal` records and sends originals as `small` does.** The storage design says that every original of every session is kept until then, and wl-xsavefile confirms this reading. **That is until `copy_test.json` has a passed `tiny` part that covers the camera's image**, which can be known when the session opens. The answer to `open` and `state` say so.
- **It cannot change during a session.** After a restart `xgaze-run` hands it on. If the recordings of one session differ, the one that keeps the most counts for all.
- **`video`, `full` or `condensed`, stays a separate choice**, for short bursts. A recording made with `full` keeps every image as an original, also at `minimal`: a person asked for them. **It is held until a person releases it, whatever the setting.** So the rig sends its 4th images too, and never calls them "replaced", though it makes the lossy copies all the same. Holding and releasing it on the lab's storage is wl-xsavefile's.

**"Not kept by choice", or "lost"?** For an image that is in no file it can open, a reader asks in this order, and the first yes is the answer. If it was given no video folder, the answer is "not known".

| | Question | Answer |
|---|---|---|
| 1 | Is `came` 0? | It never came whole (§22) |
| 2 | Does a `video_lost` line of its `kind` cover its pulse, or a `video_stopped` line? | Lost |
| 3 | Is there no `VIDEO_DONE` yet? | Still to come |
| 4 | Is it a 4th image in a file that is `replaced`, **and does that file's table have its row**? | Not kept by choice. At `small` its lossy frame is in the copy. At `original` no file is ever `replaced`. **If the rule keeps its row and the `kept` file is absent now: handed over, as in question 5** |
| 5 | Would it be in a file that is `sent`, by its `kind` and pulses, and is that file absent now? | Handed over; ask the lab storage's record (§17) |
| 6 | **Is it no 4th image**, and outside every stretch that the recording's rule keeps (§21)? | Not kept by choice |
| 7 | Anything else | Lost |

So a 4th image that is neither in a file nor in a table is always lost: the rig meant to keep every one. The table for question 4 is the small copy's, or at `minimal` the one that is sent alone. Question 5 cannot tell whether the image really was in the absent file, only that it would have been there.

A killed recording's last 30 seconds are a stretch that the rule would have kept. So its originals that are missing there count as lost.

## 21. Thirty seconds in memory

**The last 30 seconds of a recording are kept in full** (D18), instead of 2 minutes. The first 2 minutes stay. Nobody knows which seconds are the last, so version 1 wrote every image to the drive and removed most of them 2 minutes later. Now they wait in memory, and the drive gets only what is kept. The files "for now" go away.

**What is kept as originals** is otherwise version 1's rule: 0.5 s around every blink, loss or row without a sample, 2 s of each minute as a check, the start, and everything at `full`.

| Memory (CALCULATED) | An eye | Both eyes |
|---|---|---|
| Every image for 30 s | 17.2 GB | 34.4 GB |
| **Without the 4th images, which leave once their row is settled** | **12.9 GB** | **25.8 GB** |
| With 1 s of every image on top, for a drive that pauses | 13.5 GB | 27.0 GB |

**The 26 GB in the storage design is right only because the 4th images do not wait.** With the system and the programs beside it, a PC with 32 GB would be tight. We plan with 64 (PROPOSED).

**The rules of the path from camera to sample stay:** nothing on the threads of the cameras or of the pairing allocates, waits or writes. The receiving thread copies an image into the next free place and goes on. If there is none, the image is dropped from the video and counted. **The sample goes out all the same.** Whether copying 1.15 GB a second into so large a memory delays a sample is unknown, and is measured before this is switched on.

**Taking the memory never lengthens a restart (welfare item 1).** `xgaze-run` starts the tracker again when it stands still, and waits for its first sign of life, 10 s at most. That sign comes only when the cameras are open and the console's thread runs. So:

1. The program starts with a **small block that is ready at once**: 2 s of images. It is all that the 0.5 s rule needs.
2. A thread of its own takes the rest, in steps of 64 MB (ours), while the cameras already run. Each step is allocated, written to and locked by that thread, and then handed over by one pointer. No other thread ever touches memory for the first time.
3. **The held stretch grows with it.** For the first seconds or minutes after a start, a recording that ends has a shorter end in full. That is said.
4. How much: what the system calls available, less a reserve of 8 GB (a setting, PROPOSED), asked again before each step. A lock that is refused ends it there. Less is less, not a fault.

The code does not speak against this: the memory belongs to the program, not to a recording, and today's ring of images is already filled by one thread and emptied by another. **Two things nobody has measured, so a trial comes first:** whether taking memory step by step disturbs the running threads, and **how long the system needs to take 27 GB back from a program that was killed**. `xgaze-run` starts the next one only when the last is gone, so that time does lengthen a restart, whatever the start does. If it is long, `xgaze-run` has to own the memory and lend it, as it does today with the 64 KiB it keeps.

The sign of life itself is changed by one plan only, the eye box's Task 16.

**The true length is written.** `video.condensed.end_s` in `live.json` is what the rule asks for, 30. `closed.end_s` has, for each eye, how many seconds before the end really were kept in full. A killed recording has none.

**Under pressure the held stretch shrinks.** In a steady state the 30 s are full, and only about 1 s of places is free. If the drive stands still, images that are to be written pile up. Then the oldest images that nobody has decided to keep are let go early, and give their places. **What was decided is never given up for what might be the end.** Only when no undecided image is left is a new one dropped, 4th images last.

| Both eyes, 27 GB (CALCULATED) | The drive may stand still for |
|---|---|
| In quiet looking: 4th images and 21 % losses, 43 % of all | about 55 s |
| In the first 2 minutes, in a long blink, at `full`: every image | about 23 s |

After such a time the end is shorter until the memory has filled again.

**If there is less than 2 s,** the program records 4th images only and says that no originals are kept. It never refuses to track.

**At the end** the held seconds are written out, up to 25.8 GB. `state` says `closing` until then, and **`open` goes on refusing**, as today: "the session before is still being closed". A person who asks for a restart or stops the program waits for this too. Today it is ended after 30 s (`close_within_s`), which may be too short. The limit is set from the measurement. A program that stands still is ended after 2 s, as today, and loses what was held.

**A crash** loses every original that was not yet written: up to 30 s of them, also those around a blink in the last second or so. It also loses the 4th images of the last 0.3 s or so, and those on their way to the drive. **A power loss** takes besides what the system had been given and had not put on the drive yet. So each finished video file is synced before its description is written (XY-061). How much an unfinished one loses depends on the system, and is not known. **Measurements are lost as in version 1, about 0.3 s.** A camera that is lost loses nothing: the program goes on and writes.

## 22. What came, and which pulse it is

**An image that came incomplete (XY-138).** New event `image_incomplete`, one line for all such images of an eye within up to 1 s, so that a bad cable cannot flood the file:

| Field | Type | Meaning | Null when |
|---|---|---|---|
| `eye` | text | `left` or `right` | Never |
| `count` | whole number | How many came incomplete | Never |
| `restarts` | whole number | The count they came in | Never |
| `after`, `before` | whole number | The pulses of the last whole image before them and the first one after | None came, or it is of another count |
| `why` | text | What the camera's software said | Never |

An incomplete image's own number cannot be trusted, so the line names the stretch, not the rows. **In rows between `after` and `before` where `came` is 0, `count` of the images came incomplete. If there are more such rows, the rest never came.** Where no line covers a row, no image came. If the program was killed, the last second's line may be missing, and that cannot be told.

**The eye box's record of every pulse: `pulses.bin`** (the eye box plan's Task 21). The planned cameras put nothing on an image but a 16-bit frame number. So the barcode, and the proof of which pulse an image is of, come from the box. 16 bytes for each pulse, in the order of the pulses, 0.06 GB an hour:

| Offset | Type | Name | Meaning |
|---|---|---|---|
| 0 | u32 | `box_pulse` | The box's number of this pulse, as in the row |
| 4 | u32 | `said` | The box's 32 bits as sent: the barcode's level; whether the face and body cameras were started; and for each eye whether it was triggered, how many exposures began, and how long after the pulse. The bits are below, and named in `live.json` |
| 8 | u32 | `box_boot` | The box's count of its own starts |
| 12 | u8 | `box_run` | Its run of pulses |
| 13 | u8 | `have` | 1: the record came. 0: asked for again, and given up after 1 s. `said` is then 0 and means nothing |
| 14 | u8 x 2 | `reserved` | 0 |

| Bits of `said` | Meaning |
|---|---|
| 0 | The barcode's level at the pulse |
| 1, 2 | The face cameras, the body cameras were started by it |
| 3 / 17 | Left / right: the trigger was sent. 0: held |
| 4 and 5 / 18 and 19 | How many exposures began in its period; 3 means three or more |
| 6 to 16 / 20 to 30 | How long after the pulse the first one began, in µs. 2046: that or more. 2047: none began |
| 31 | 0 |

(The eye box plan's Call 6. The box's own contract page, once written, decides.)

- **The barcode is stored here, once.** The rows' three barcode columns stay 2, "not known", and `live.json` says where it is (`barcode.in`: `pulses.bin` or `live.bin`). With cameras that read the line themselves, all stays as in §4.
- A record can come up to 1 s late, and a row is held for only about 0.3 s. That is why the record is not in the row. A gap is said and never guessed.
- **Missing:** `live.json`'s `eye_box` is null, and there was none. **After a kill** it ends up to about 1 s before `live.bin`. Those pulses count as `have` 0.

**A new event, `box_run`,** says where each of the box's runs begins: `restarts`, `pulse` (the row's), `box_boot`, `box_run`, `box_pulse` (its first, usually 0). One stands at the start of a recording too. **`pulse` = the event's `pulse` + a record's `box_pulse` less the event's `box_pulse`**, for all records of the same boot and run up to the next event. Without it nobody could join `pulses.bin` to the rows after the box began a new run.

**What `pulse` means with the box:** the box's own number, counted on over its runs. `live.json` says `pulse_from`: `box` or `camera`. wl-xsavefile agrees (2026-12-25).

**A pulse number in doubt (XY-146).** Two of the row's four reserved bytes:

| Name | Offset | Type | Meaning |
|---|---|---|---|
| `left_in_doubt` | 84 | u8 | By how many periods the image's pulse might be wrong. 0: proved. 1 to 252: so many. 253: that or more, or no bound known. **254: no image of this eye came. 255: nobody checks it** |
| `right_in_doubt` | 85 | u8 | The same for the right eye |

- **0 means both:** the number was known when the sample was sent, and the box's record had proved it when the row was written, about 0.3 s later. Anything else is marked, also a number that was sent as known and whose record had not come.
- **255 is right only where `live.json` says `pulse_from: camera`.** With `box`, a reader takes 255 in a row that has an image as unproved, with no bound. The two meanings have two values, since the byte had room: "no image" is never mistaken for "not checked".

Whether it was proved later cannot stand in the row, which is written by then. The event **`pulses_judged`** says it: `eye`, `restarts`, `first`, `last` (pulses), `state` (`right`, `wrong` or `not known`), `off` (whole periods, null unless `wrong`, never 0) and `why`. Of several lines for one row, the last holds. **Rows in doubt that no line covers were never proved.** Rows are not renumbered.

**The sign of `off`: true pulse = the row's `pulse` + `off`.** With `off` 1, the image in row 1000 is of pulse 1001. It is above 0 if triggers were missed and not noticed, and below 0 if there was an exposure too many.

**The time of a moved eye's image** is the time of the row that holds its true pulse, in the same count. If there is no such row, it has none. One thing to watch (ours): that row's own time must be of its own pulse. It is not if `time_of` there names an eye whose number is wrong in that row; then too there is no time. To make this rare, the tracker takes a row's time from the eye that is proved if only one is (PROPOSED, an addition to §4.4).

**How `off` and `eyes_compared` fit.** Both count the same way: an eye that is behind by k has an image of a trigger k later than its row says (§2). So where the numbers of both eyes are judged, **`triggers` = the `off` of the eye behind less the `off` of the other**, with `off` 0 for an eye that is right.

*Example, with the eye box, at 1000 a second.* The right camera misses trigger 1000. The capture card's times are spread just then, so the tracker places the next images one row too early and marks them as in doubt by 1. The box's record settles it after row 1009.

| `pulse` | Left | Right | `right_in_doubt` | Right's true pulse | Its time is that of row |
|---|---|---|---|---|---|
| 999 | L 999 | R 999 | 0 | 999 | 999 |
| 1000 | L 1000 | R 1001 | 1 | 1000 + 1 | 1001 |
| 1009 | L 1009 | R 1010 | 1 | 1009 + 1 | 1010 |
| 1010 | L 1010 | none | 254 | – | – |
| 1011 | L 1011 | R 1011 | 0 | 1011 | 1011 |

```json
{"event":"pulses_judged","eye":"right","restarts":0,"first":1000,"last":1009,"state":"wrong","off":1}
{"event":"eyes_compared","restarts":0,"first":1000,"state":"apart","behind":"right","triggers":1,"by":"box"}
{"event":"eyes_compared","restarts":0,"first":1011,"state":"together","behind":null,"triggers":0,"by":"box"}
```

Both ways of pairing give the same. By `off`: the right eye's image in row 1000 is of pulse 1001, and so belongs with the left eye's in row 1001. By §2: with the right eye behind by 1, trigger 1001 is in row 1000 + 1 of the left eye and in row 1000 of the right. Row 1010 lies in the `apart` stretch and has no right image, so nothing is paired there. **A reader uses one of the two, never both on top of each other.** `eyes_compared` is enough to pair the eyes. `pulses_judged` also says which of the two moved, and so gives each its time.

This fits the eye box plan's Task 21: its mark is `in_doubt`, its "whether it was proved later" is `pulses_judged`. One word differs. The task's test says that every row *sent* unproved is marked and no other; here a row whose record had not come when it was written is marked as well, as that plan's Call 14 asks.

`eyes_compared` stays what it was, about the two eyes against each other. With these cameras it has `by: box`: `together` from the first row at which both eyes are proved.

**Other events the box needs** (PROPOSED names, each with `why`):

| Event | Fields | When |
|---|---|---|
| `eye_pulses` | `eye`, `state` (`started` or `held`), `box_pulse` | One eye's triggers are held or let go |
| `box_check` | `eye`, `sent`, `box_exposures`, `camera_triggers`, `camera_exposures`, `images`, `agree` | At each check of the five numbers. `images` is those received and those known to be lost |
| `head_state` | `state`, as the box's own contract names it | At the start, and when it changes |
| `camera_set` | `eye`, `exposure_us`, `gain_db`, `black_level`; null where the camera does not say | At the start, and when any changes |

**Which back end read each camera (XY-143).** `program.back_ends` in `live.json` lists the camera back ends that the program was built with, each `{name, commit}`; an empty list if none. Each eye's `camera_read.back_end` is the one that read it, in the same form, or null for a built-in camera. The words that stood at the end of `camera_read.read` go.

`camera_set` is XY-116's event, and §7.2 left it out. It is taken in now, because the only other place for the gain is the header of an image that may be deleted. The gain in each row is still left out: no reader, and a change has its line.

## 23. Drives

An 8 TB drive for each eye, instead of 4 (the storage design's section 11). **Both drives make one volume of 16 TB**, and the programs know one place for video, as today. What that costs: **if one drive fails, that day's video of both eyes is lost**, as far as it was not sent. The measurements are not, because they lie on another drive. Two separate places would save one eye, and would need a second root in every program. CALCULATED, before packing:

| Blinks and losses take | Images kept: originals and 4th | An eye, an hour | An 8-hour day | Hours in 8 TB |
|---|---|---|---|---|
| 21 % (ASSUMED, as the console has it) | 42.7 % | 0.88 TB | 7.06 TB | 9.0 |
| 35 % | 52.9 % | 1.09 TB | **8.74 TB: does not fit** | 7.3 |

How 42.7 % comes about: originals would be 21 % and the regular checks 2 s in each 60 of the rest, 23.6 % in all. The 4th images are a quarter of what remains. The storage design had 7.3 TB for the day, by a slightly different sum. It takes ours, 7.06. The start's 2 minutes and the end's 30 s add under 0.1 TB. The drive's file system takes some too, not counted here.

- **Hours left on the console.** `condensed` in `hours_left` is reckoned by this rule: the losses' share as assumed, later as seen in the session, plus a quarter of the rest. At `minimal`, a quarter of everything.
- **Two long days in a row are a limit on scheduling until the one-time test has passed.** After one 8-hour day about 0.9 TB an eye is free: one more hour. So the first day must be off the drive before the second begins. Before the one-time test has passed that means sending everything, 14.1 TB for both eyes before packing: 13 hours at the 0.3 GB a second that the 2026-12-12 design asks of the lab's storage. After it, 7.8 TB of originals, gapless: 23.6 % of all images, of which 17.7 are the recorder's originals and 5.9 the 4th images copied out of their stretches (§14), at 21 % lost (0.98 TB an hour for both eyes; about 1.05 in the storage design, with the start and the end), 7.2 hours, besides making the copies. **A session at `original` sends everything also after the test:** about 0.8 TB an hour beyond the gapless originals, for both eyes, before packing. The 4th files as a whole are 1.03. **At that rate the first weeks cannot have two 8-hour days in a row unless packing helps**, and how much it helps on real images is unknown.
- `check` with `what: storage` and `hours` already answers "does it fit" before a session. The console asks it when a session is opened. **It must name this limit where it shows the hours left**: `hours_left` counts only room that is free now, and beside it stand the hours that would be left once the files in `waiting_for_nas` are gone (`hours_left.once_sent`), with the sentence: "Yesterday's video is still on this drive: about X hours fit now, Y once it is sent."
- **As the video drive fills,** the recorder gives up "full", then originals, then the 4th images. **As the measurements' drive fills**, patches go first, then the outline, never rows: about 11 GB an hour. Each drive is judged by its own room. If both are one, the order is all of these in a row. Version 1 judged patches by the video's drive, which would be wrong now.

## 24. What part 2 adds to refusals, sizes, golden files

**Refusals** (added to §6's table):

| What a reader meets | What it does |
|---|---|
| `VIDEO_DONE` whose `system` is not `xgaze`, or that cannot be read | Refuse the video, not the measurements |
| A listed file whose size or sum is not as listed | Refuse that file |
| A listed file that is absent | Do **not** refuse. "Handed over; ask the lab storage's record" (§17) |
| `VIDEO_DONE` without `DONE` | Do **not** refuse. Wait for the measurements |
| An unknown `fate` | Take the file as neither kept nor lost: "not known" |
| A table whose number of records is not the number of frames, whose rows do not rise, or that does not match `live.bin` | Refuse that file |
| A copy with `"passed": false` | Do **not** refuse. Use the 4th images, which are there |
| An `outline.bin` record whose `row` does not exist | Refuse the file |
| `left_in_doubt` or `right_in_doubt` from 1 to 253, or 255 with `pulse_from: box` and an image in the row | Do **not** refuse. The position is good, its time may be off by that many periods, or by an unknown number. Mark it |
| 254 where the eye's `came` is 1 | Take that eye as unproved |
| `pulses_judged` that is `wrong` with `off` null or 0, or another `state` with an `off` | Refuse the count |
| A file in a marked folder that its marker does not list | Pass over it, with a note |
| `pulses_judged` with an unknown `state` or `eye` | Refuse the count |
| An `eye_video` it does not know | Treat it as `original`. **Delete nothing** |

**Sizes an hour**, both eyes at 1000 a second (CALCULATED unless marked): `live.bin` 1.58 GB; `patches.bin` 8.4; `outline.bin` 1.07; `pulses.bin` 0.06; whole images 4.1 before packing; small copy 9 to 18 ASSUMED. Under `DONE` about 11 GB an hour, so 89 for an 8-hour day.

**Golden files**, beside §10's, all on simulated eyes and all small:

| Name | What it shows |
|---|---|
| `fourth` | 4th images and originals, no image in both; a missing 4th image; a count that starts over at a pulse not divisible by 4 |
| `small` | A small copy and a very small video with their tables, one gap, checked and passed; the reader's one call gives the same rows from the 4th files and from the copy |
| `small-failed` | A copy that is spoiled on purpose: the 4th file stays, and `video.json` lists it |
| `markers` | The same session at each of §17's states, and stopped at each of its steps |
| `eye-video` | `small`, `minimal`, missing, and a value nobody knows. One image for each answer of §20's last table |
| `outline` | A round pupil, one cut by a lid, one not found |
| `box` | One missed trigger, one hidden edge, one lost batch; rows in doubt that are proved later, that prove **`wrong` with `off` 1 (§22's example, row for row)**, that prove `wrong` with `off` −1 (an exposure too many), and that nobody judges |
| `improved` | A re-read in its own folder with `IMPROVED_DONE`; one without the marker |
| `full` | A `full` recording at `minimal`: every image sent, `video.json` says `full` |
| `incomplete` | Incomplete images beside ones that never came |

**What is settled when.** The measurements' files and events settle with the plan's Task 15b. **Everything under `video/` is marked "not settled" on the contract page until Task 29.** Until then its bytes may change without a new version.

**The order of building (PROPOSED):** the names and sections 4 to 7; then `DONE`, the setting, the outline and the box's records, which a first real session needs; then the 4th images and the memory; then the copies, their check and `VIDEO_DONE`. Until the last step, the 4th images are simply sent.

## 25. Open points of part 2

**For wl-xsavefile:** the shape of its removal record. It agrees to version 2, to putting off §4.6 and the learned delay, to "wait" where `VIDEO_DONE` comes first, and to dav1d on its machines (2026-12-25). It had answered yes to all five questions (2026-12-25): `patches.bin` and `outline.bin` in the session's folder; `VIDEO_DONE` in `DONE`'s form; the outline as it stands; `pulse`, `in_doubt` and `pulses_judged`; and `minimal` before the test.

**Open on its side: its reader for version 2 still needs the owner's yes on how two eyes are lined up.** Until then it cannot read a real version 2 session. That holds up nothing that is built here, only the first real session.

**For the lab's owner:** nothing that stops the work. Full-quality sessions are answered (§17). A share of images that may miss §16's limits, and whether GPL software or a video card is wanted if SVT-AV1 is too slow, are questions only once there are measurements.

**For wl-xcon:** `open` with `eye_video` and `eye_video_from`, and the warning shown where the session is opened.

**To be measured first,** in this order: how long the tracker PC takes to make, check and send a day (§15); the size at which the small copy holds §16's limits; blinks and losses in real sessions (§23); whether 27 GB of memory slows the path to the sample, and how long a restart takes with it (§21); the drives' speed when half full.

**Left out, and why:**

| What | Why |
|---|---|
| The iris strip | §19 |
| One table for a whole session, or the table inside the video file | One for each file is checked and trusted by itself. A table inside needs a container with a library |
| The gain in every row | §22 |
| A finder check of the very small video | §16 |
| Making copies during a session | It would compete with tracking for the processor |
| A way to raise a closed session at the rig | wl-xsavefile has it, for what it holds |

## 26. What wl-xsavefile's review of part 2 changed (2026-12-25)

| It asked for | Taken in | Where |
|---|---|---|
| A. The sign of `off` | Yes, with an example that uses `eyes_compared` too. Added by us: that row's time must be of its own pulse | §22 |
| B. 255 in `in_doubt` meant two things | Yes: 254 is "no image came", 255 "nobody checks", 253 "that or more" | §22 |
| C. The one-time test covers a range of µm per pixel | Yes, only as far as it was tested (§27). Outside it: kept | §16 |
| D. The very small video needs a limit of its own before a 4th file goes at `minimal` | Yes: `copy_test.json` has two parts | §16, §17 |
| E. A later re-read adds nothing under a marker | Yes: a folder of its own with `IMPROVED_DONE` | §17 |
| F. `full` recordings are held until a person releases them; the kind of video in `video.json` | Yes. Their 4th images are sent too | §17, §20 |
| G. What an old reader refuses on | `version` 2. Checked. `xgaze-retrack`'s refusal has no test, and `xgaze-copy` does not look | §13 |
| AV1 | Accepted, if the one call decodes it | §14 |
| Two long days in a row before the test | Named where the console shows the hours left | §23 |
| 7.06 TB for a long day | Its number becomes ours | §23 |

## 27. What the independent review changed (2026-12-25, at 0664f1f)

| It found | Changed | Where |
|---|---|---|
| A file that the lab deletes by choice would refuse the whole video, or read as lost | It refuses only itself. The reader may be given the lab's record | §17, §20, §24 |
| A lost 4th image could read as "not kept by choice" | The table of questions is new. At `minimal` the 4th file's table is kept | §15, §20 |
| `DONE` could be written over a recording that is still being written | A lock on the session's `xgaze/` folder. One lock for the folder rather than one a recording: it also stops a recording from beginning meanwhile | §17 |
| A recording after `DONE` would never be listed | `open` refuses, and nothing else is written there | §17 |
| Patches are judged by the wrong drive once moved | Each drive by its own room; the outline after patches, never rows | §23 |
| Taking 27 GB lengthens a restart, and 30 s to close may be too short | Taken step by step while the cameras run. Limits from a measurement. **Found on the way: giving the memory back at a kill lengthens a restart as well** | §21 |
| 30 s of room for a slow drive was wrong: it was about 1 s | The held stretch shrinks under pressure | §21 |
| "As much as it gets" was no rule | What is available less a reserve; a refused lock means less | §21 |
| One bad file blocks `VIDEO_DONE` for good | Fates `damaged` and `lost` | §17 |
| Video can arrive before the measurements | Wait, never refuse | §17 |
| The second look before deleting asked for opinions | Physical facts only | §17 |
| No way to hold a recording at the rig | `hold.json` | §17 |
| What is settled at the end of phase A | Only the measurements | §24 |
| No join from `pulses.bin` to the rows over a new run | `box_run` | §22 |
| Fields without tables | Tables for `video.json`, `copy_test.json`, `xgaze-small-video`, the bits of `said`; which ends are included | §15 to §17, §22 |
| One volume or two | One, and what that costs | §23 |
| The barcode rule and the learned delay have nothing to feed them | Put off; the event and its reader stay | §4.6, §5 |
| A program of ours to decode, 5 % past the tested range, a recording while the last one closes | All three dropped | §14, §16, §21 |
| Whether full-quality sessions keep their 4th images was open | They do: `original`, or a hold set in time (the owner and wl-xsavefile's answers, 2026-12-25) | §17, §20 |
| Found while taking in the answers: at `small`, one image in four of a kept stretch would have become lossy | It is copied out unchanged first, and `may_delete` asks for it | §14, §17, §20 |
