# The eye box's control link, byte by byte and state by state (version 1)

What the tracker program and the box in the booth say to each other over one pair of fibers, and what the box does with it. **WELFARE
item 2 (the lamps); `relay` and `move` are item 4 (the motors near the face).** Nothing here approves light on an animal: the PI sees every
part as built first. Provisional until the first board answers.

- **Both sides are built from this file alone:** the box in Rust (`firmware/`), the tracker in C++. The reference is `wl_xgaze/eyebox.py`,
  written from this file and never from either.
- **Examples:** `tests/golden/box-v1/`. `cases.json` has whole frames with what they say, `bad.json` frames that must be refused and the
  name of the fault, `records.json` one pulse's 32 bits. `tools/make_golden_box.py` writes them; `--check` compares.
- **The tables are read by `tests/test_eyebox.py`.** A table and the reference cannot disagree.
- From the approved design, [its changes of 2026-12-24](../superpowers/specs/2026-12-24-eye-box-basler-changes.md), and
  [the plan](../superpowers/plans/2026-12-25-eye-box.md) with the PI's answers of 2026-12-25 ("Call N" is the plan's).
- **[dark]** marks a place where those left something open or did not agree, and this file took the choice that leaves a lamp dark.
  **[ours]** marks a gap filled here that lights nothing. All of them are listed [at the end](#what-the-sources-left-open).

## 1. The line and its frames

8 data bits, no parity, 1 stop bit, 1 000 000 baud. Dark is idle, so a pulled fiber is silence. Everything is little-endian.

**A body** is `version` u8 (1), `kind` u8, `seq` u8, the payload, and `crc` u16: at most **300** bytes, at least 5.
The CRC is CRC-16/IBM-3740 over all that is before it: polynomial 0x1021, start 0xFFFF, not reflected, no final XOR; 0x29B1 for the ASCII
text `123456789`.

**On the wire** a body is COBS-coded, which leaves no zero in it, and ended by one `0x00`. At most 302 bytes and the `0x00`. An encoder adds
no empty group after a full one (254 bytes without a zero) that ends the body; a decoder takes such a group all the same.

**What is refused.** A reader tells these faults apart, in this order, and takes nothing from such a frame:

| Fault | What is wrong |
|---|---|
| `long` | more than 302 bytes before the `0x00`, or a body of more than 300 |
| `cobs` | a zero inside, or a group that runs past the end |
| `short` | a body under 5 bytes |
| `crc` | the CRC does not fit |
| `version` | a version other than 1 |
| `kind` | kind 0x40, whose answer would look like a batch: it is never used |
| `length` | a payload that has not the length of its kind |
| `status` | an answer with a status that is not in the list |

The box gives such a frame **no answer** and adds one to `bad_frames`. It does the same with a frame of kind 0x80 or above **[ours]**. The tracker
treats such a frame as one that did not come. An empty run (a `0x00` right after a `0x00`) is nothing: not answered and not counted **[ours]**. So a
program that opens the line throws away what is unsent and unread, and sends one `0x00` first, which ends whatever an earlier one left half sent.

## 2. Requests and answers

**The box speaks only when asked; only batches come unasked.** An answer's kind is the request's with bit 7 set, and it carries the request's
`seq`. The box answers in the order it was asked. A batch may come between a request and its answer, and delays it by one frame at most.
- The tracker has one request open at a time, and gives each a new `seq`, one that is sent again as well **[ours]**: so a late answer to the first try
  is never taken for the answer to something else. The box draws nothing from `seq`.
- **An answer to `report`** is the report (part 4). **An answer to `records`** is a batch (part 5) if it can be given, else one status byte. Every other
  answer is **one status byte**:

| Status | Name | Means |
|---|---|---|
| 0 | `ok` | done, or it was so already |
| 1 | `session_open` | a session is open |
| 2 | `out_of_range` | a value that is not allowed |
| 3 | `not_now` | not now |
| 4 | `bad_image` | not a firmware image that may be loaded |
| 5 | `unknown_kind` | a kind the box does not know |
| 6 | `not_confirmed` | no confirmation in force that allows it |
| 7 | `another_session` | the session named is not the one that is open |

**The requests.** `u8` to `u64` are unsigned, `i32` signed, one after the other without padding:

| Kind | Name | Payload | Can be refused with |
|---|---|---|---|
| 0x01 | `report` | none | never |
| 0x02 | `train` | `rate_hz` u16, `body_every` u8 | 1, 2 |
| 0x03 | `eye` | `eye` u8, `what` u8, `at` u32 | 2, 3 |
| 0x04 | `records` | `run` u8, `first` u32, `n` u8 | 2, 3 |
| 0x10 | `head_fixed` | `confirm` u64 | 1, 6 |
| 0x11 | `dark` | none | never |
| 0x12 | `lamp` | `mv` u16 | 1, 2, 6 |
| 0x13 | `session_open` | `session` u64, `head` u8, `confirm` u64, `lamp_mv` u16, `lamps` u8, `flash_delay_us` u16, `flash_us` u16 | 1, 2, 6 |
| 0x14 | `session_resume` | `session` u64, `head` u8, `confirm` u64, `lamp_mv` u16, `lamps` u8, `flash_delay_us` u16, `flash_us` u16 | 2, 6, 7 |
| 0x15 | `session_confirm` | `session` u64, `head` u8, `confirm` u64 | 2, 6, 7 |
| 0x16 | `session_close` | `session` u64 | 7 |
| 0x17 | `lamp_alive` | `confirm` u64 | 6 |
| 0x18 | `no_animal` | `confirm` u64 | 1, 6 |
| 0x19 | `behavior_lamps` | `lamps` u8, `flash_delay_us` u16, `flash_us` u16 | 1, 2, 6 |
| 0x20 | `relay` | `on` u8 | 1, 2 |
| 0x21 | `move` | `slide` u8, `steps` i32 | 1, 2, 3 |

0x30 `load_begin`, 0x31 `load_chunk` and 0x32 `load_commit` are kept for firmware loading. The plan's Task 9 writes their payloads and golden cases
here; until then the box answers them 5 and a reader reads them as unknown. What `load_begin` does to the lamps is settled already (part 7).

**Sent twice.** A request that asks for what already is so is answered 0 and changes nothing, before any refusal is looked at: neither a level, nor the
60 s, nor the 30 minutes. So each may be sent again when its answer is lost. A confirmation that has ended is never "already so".
**`move` is the exception: sent twice, it moves twice.** It is never sent again; when its answer is lost, a person looks **[ours]**.

**A refused request changes nothing, but for the five that carry a confirmation:** `head_fixed`, `no_animal`, `session_open`, `session_resume` and
`session_confirm` (part 6). A value outside its list is 2 wherever it stands.

## 3. The pulses, the eyes, the relay and the slides

- **`train`:** `rate_hz` is 0 (stop), 500 or 1000, `body_every` 1 (a body trigger with every face trigger) or 2 (with every second one). A face trigger
  comes on pulses 0, N, 2N ..., N = 5 at 500/s and 10 at 1000/s. In a session a running train is not changed or stopped (1); a stopped one may be started.
  - Each start, and each change, is a new `run`: `run` goes up by one (after 255 comes 1; 0 is "none since the start of the box"), the pulses begin at 0, and
    the eyes' totals at 0.
  - **An eye that was released is held from there on, and a change that waited is dropped [ours]:** the pulse it named was the old run's, and which
    image belongs to which pulse is proved only by a new start. Off and held stay.
  - The train runs on through silence, a restart of the tracker, the opening and the close of a session, and `dark`.
- **`eye`:** `eye` 0 left, 1 right; `what` 0 off, 1 hold, 2 release; from pulse `at` of the present run on.
  - **Off**, as after a reset: no trigger, and edges on its exposure line are ignored. **Held:** no trigger, and an edge is a fault. **Released:** triggered.
  - 3 if `at` has begun already, or is more than 10 s ahead: counted from the pulse whose period is under way, modulo 2^32, `at` is 1 to 10 × `rate_hz` later.
    3 as well while another change of the same eye waits **[ours]**: a release that took the place of a waiting hold would lose the hold.
  - The same `what` and `at` as the last one taken for that eye in this run is "already so", also when `at` has gone by **[ours]**.
  - Without a running train, `off` and `hold` take effect at once whatever `at` says, and `release` is 3 **[ours]**.
  - The other eye, the behavior cameras and the numbers go on.
- **`records`:** `n` is 1 to 64. Pulses `first` to `first` + `n` − 1 of `run`, all of them or none: 3 if one is no longer kept, not whole yet, or of another run.
- **`relay`** (item 4): `on` 0 opens, 1 closes. **Opening is never refused.** Closing is refused in a session (1), in every state of the head. It opens by
  itself when a session is opened or resumed, at `load_begin`, at a reset, and after 1 s without a whole request, refused ones included.
- **`move`** (item 4): `slide` 0 focus left, 1 focus right, 2 sideways. 1 in a session; 2 for steps beyond the most, which the plan's Task 7 sets; 3 with the
  relay open or no plate.

## 4. The report

72 bytes. "Taken at one instant": all of it is as the box stands when it answers.

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | u8 | `fw_major` | the firmware's version, three numbers. **255.255.255 is the bench image: a tracker opens nothing and lights nothing with it** |
| 1 | u8 | `fw_minor` | |
| 2 | u8 | `fw_patch` | |
| 3 | u32 | `boot_count` | raised by one at each start and kept without power: a higher one is a restart, silence is not |
| 7 | u8 | `reset_cause` | 0 unknown, 1 power on, 2 watchdog, 3 held break, 4 firmware loaded, 5 brown-out |
| 8 | u32 | `uptime_ms` | since the start; wraps |
| 12 | u16 | `train_hz` | 0 stopped |
| 14 | u8 | `body_every` | as last set; 0 before the first train |
| 15 | u8 | `run` | 0 before the first train |
| 16 | u32 | `pulse` | the newest whole one: its period is over. 4294967295, "the one before 0", until pulse 0 is whole |
| 20 | u8 | `left_what` | left eye: 0 off, 1 held, 2 released, at that pulse |
| 21 | u32 | `left_sent` | triggers sent to it in this run, up to `pulse` |
| 25 | u32 | `left_exposures` | exposures counted in this run: the sum of the records' counts, so "three or more" adds 3 |
| 29 | u32 | `left_wrong` | pulses of this run whose count was not 1 when sent, or not 0 when held |
| 33 | u8 | `right_what` | right eye, the same |
| 34 | u32 | `right_sent` | |
| 38 | u32 | `right_exposures` | |
| 42 | u32 | `right_wrong` | |
| 46 | u8 | `setup` | the plate's setup number, 1 to 15; 0 not read |
| 47 | u8 | `plate` | 1 a plate is connected |
| 48 | u8 | `head` | 0 unknown, 1 free, 2 fixed, 3 no animal |
| 49 | u8 | `dark_why` | why the eye lamp is dark: part 7 |
| 50 | u8 | `lamps_why` | why the behavior lamps are dark: part 7 |
| 51 | u8 | `released` | which modes of the behavior lamps the PI has released for sessions: 0 none, 1 flash, 2 steady, 3 both |
| 52 | u16 | `setup_left_s` | what is left of the 30 minutes of a setup or of "no animal", in s, rounded up; else 0 |
| 54 | u64 | `session` | the open session's number; 0 none is open |
| 62 | u16 | `lamp_mv` | the eye lamp's level as it is set now; 0 dark |
| 64 | u8 | `lamps` | the behavior lamps as they are now: 0 dark, 1 flash, 2 steady |
| 65 | u8 | `relay` | 1 closed |
| 66 | u16 | `barcode_age_ms` | since the barcode line last changed; 65535 that or more, or not since the start |
| 68 | u16 | `faults` | bits, below |
| 70 | u16 | `bad_frames` | since the start; stops at 65535 |

**The report shows no confirmation, in any form.** A value that is not in its list, a `head` above 3 say, is never taken for the one that was expected.
Pulse numbers and the eyes' totals wrap at 2^32: compare differences.

| Bit of `faults` | Set while |
|---|---|
| 0, 1 | the supply of the left, the right exposure isolator is out |
| 2 to 6 | the power of a behavior camera is out: face left, face right, front, body left, body right **[ours: the order]** |
| 7 | the eye lamp driver's supply is out |
| 8, 9 | a behavior lamp's supply or line is at fault, first and second |
| 10 | the motors' supply is out |
| 11 | the setup number changed in this session; until it closes |
| 12 | the plate was lost in this session; until it closes |
| 13 | no barcode for 2 s |
| 14 | the eye lamp's level read back is not the level set. **It only warns: the lamp stays as it is (the PI, 2026-12-25)** |
| 15 | never set |

## 5. The record of every pulse

**One pulse is 32 bits:**

| Bits | Field | Meaning |
|---|---|---|
| 0 | `barcode` | the barcode line's level at the pulse |
| 1 | `face` | the pulse triggered the face and front cameras |
| 2 | `body` | the pulse triggered the body cameras; never without `face` |
| 3 | `left_sent` | the left eye was sent a trigger |
| 4-5 | `left_exposures` | exposures that began in this pulse's period; 3 means three or more |
| 6-16 | `left_delay` | µs from the pulse to the first of them, rounded down; 2046 means that or more, 2047 none began |
| 17 | `right_sent` | the right eye, the same |
| 18-19 | `right_exposures` | |
| 20-30 | `right_delay` | |
| 31 | | written 0, ignored when read |

A delay of 2047 and a count of 0 always come together. A reader that finds one without the other treats the pulse as one whose count is wrong **[ours]**.
Of an eye that is off, a record says: not sent, 0, 2047. **The barcode here is the box's one reading. It is never written into an eye's `barcode` field.**

**A batch** (kind 0xC0) has 26 bytes and then `n` records of 4:

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | u32 | `boot_count` | the box's |
| 4 | u8 | `run` | |
| 5 | u32 | `first` | the first record's pulse |
| 9 | u8 | `n` | 1 to 64 |
| 10 | u32 | `left_exposures` | the eye's total in this run up to and with the last record of this batch, as in the report |
| 14 | u32 | `left_wrong` | |
| 18 | u32 | `right_exposures` | |
| 22 | u32 | `right_wrong` | |

- **It goes out** after 10 whole pulses since the last one, and at once, with what there is, when the train stops or a hold takes effect; with nothing to say,
  none goes. 10 records are 73 bytes on the wire.
- An unasked batch has a `seq` of its own count, up by one each time, and no reader needs it. An answer to `records` has the request's `seq` and kind 0x84, and
  is otherwise the same: the totals are those up to *its* last record.
- **The box keeps the last 8192 records** of the present run, also after the train stopped, until the next one starts.

**When a batch is missing.** Within one `boot_count` and one `run` the next `first` is the last `first` + `n`. If it is more:
1. Ask for what is missing with `records`, 64 at most at a time, once it has been missing for 50 ms. A record is a pulse's only once: one that comes twice is dropped.
2. Without it after 1 s, or if the box answers 3, the records are gone. **Nothing is made up.** The totals of the next batch say what happened in between: if
   `left_wrong` is what it was before the gap, but for the wrong counts in this batch's own records, nothing slipped for the left eye. Else its pulses are unknown until it is
   started again. The same for the right eye.
3. Another `boot_count` or `run` is another count: nothing of the old one is asked for, and nothing is compared across it.

## 6. Confirmations

**A confirmation** is a random number of 64 bits, never 0, made by the tracker at the moment a person confirms something, for that alone. The box lights nothing without
one in force, and remembers of which kind it is:

| Kind | Made when a person | Sent in | Allows |
|---|---|---|---|
| fixed, for a setup | confirms that the head is fixed, before a session | `head_fixed` | the eye lamp, 30 minutes at most |
| fixed, for a session | opens a session as head-fixed, or confirms it again after the lamps went dark in one | `session_open`, `session_resume`, `session_confirm` with `head` 2 | the eye lamp at the session's own level, and the behavior lamps once released |
| free | opens a session with a free head, or says in one that the head is free | `session_open`, `session_resume`, `session_confirm` with `head` 1 | the behavior lamps once released; **never the eye lamp** |
| no animal | confirms that no animal is in the booth | `no_animal` | both, 30 minutes at most; **never a session** |

One kind is never taken for another, before it has ended or after. "Free" exists in a session only: outside one, "the head is free" is `dark`.

**In `session_open` "free" says "no eye lamp in this session", and not where the head is.** So a session without eye tracking (`without_eyes`, Call 40) is opened with
`head` 1 and `lamp_mv` 0, whatever the person said of the head. The box needs no field and no state for it; the tracker alone knows the rest.

**What ends a confirmation.** Everything here makes both lamps dark at the same moment, and the box never takes that number again:
1. `dark`.
2. `session_close`, but for one that names another session than the open one.
3. 60 s without a `lamp_alive` that carries it: at 60 000 ms, not at 59 999.
4. 30 minutes since it was given, for a setup and for "no animal". A change of level, or the same confirmation again, does not lengthen them.
5. A change of state: another confirmation that is taken in its place, `session_open` out of a setup among them.
6. **A refused `session_open`**, out of a setup or out of "no animal", unless the refusal is 1.
7. A refused `session_resume`, for any reason.
8. A refused `head_fixed`, `no_animal` or `session_confirm`, unless the refusal is 1 **[dark]**.
9. `load_begin`, unless a session is open.
10. A restart of the box, which forgets everything but its boot count.

**A refusal also ends the confirmation that the request carried**, so that the same request sent again is refused too: said of `session_open` by Call 4, and of the
other four here **[dark]**. **Refusal 1 leaves the open session as it is**, and its confirmation if that is the one carried; any other that it carried is ended all the same.

The box keeps the last 64 that ended, until it restarts: first the one that was in force, then the one carried; one that is there already keeps its place, and 0 is never one.
**After a restart it cannot know that a number has ended.** The tracker keeps that from mattering: it forgets a confirmation before it sends what ends it (part 8).

**Only `lamp_alive` moves the 60 s.** They begin when a confirmation comes into force and run while one is. No `report`, `records`, `eye`, `lamp` or anything else
counts, and no refused `lamp_alive`; the same `session_resume` again does not either.

## 7. The head's state, and what each lamp does

The box looks at its clock before it looks at a request. If the 60 s and the 30 minutes have both run out since it last looked, the one that ran out first counts, and
the 60 s if both did at once.

**The states.** `head` and `session` are what the report says. "Unknown" is one word in the report and four states here:

| State | `head` | `session` | Eye lamp | Behavior lamps |
|---|---|---|---|---|
| START: the box has started, and has had no confirmation, no session and no `session_close` since | 0 | 0 | dark | dark |
| NONE: unknown, no session | 0 | 0 | dark | dark |
| SETUP: fixed, for a setup | 2 | 0 | dark until `lamp` | dark |
| EMPTY: no animal | 3 | 0 | dark until `lamp` | dark until `behavior_lamps` |
| FIXED: fixed, in a session | 2 | open | the session's level | the session's mode, if released |
| FREED: free, in a session that was opened as fixed | 1 | open | dark | the session's mode, if released |
| FREE: free, in a session opened as free | 1 | open | dark | the session's mode, if released |
| LOST: unknown, in a session that was opened as fixed | 0 | open | dark | dark |
| LOST-FREE: unknown, in a session opened as free | 0 | open | dark | dark |

- **Every way into a state goes through dark:** both lamps are dark first, and then what the new state gives comes on, in the same step.
- **A box that restarted knows a session only as it was resumed.** Resumed as free, it is one opened as free, whatever it was before: "fixed" is then refused in it, and
  the session has to be closed and opened again.
- **"The session's" level and mode** are the ones it was opened or resumed with. `session_confirm` gives back these and no others.
- **To light the eye lamp:** level 0, then the driver's supply, then the level. To go dark: all at once. The supply is on only while the level is above 0.
- **The flash** follows the face trigger, so it needs the train running, also in EMPTY. Steady does not.

**Every request and every event in every state.** A cell has the answer and the state after it. **`=`: nothing changes** in what the report says of the head and the lamps, and the
60 s and the 30 minutes run on. A cell with a state name goes dark first, also when it names the state it is in. "–" is an event without an answer. "New" is a confirmation never
seen; "the last" is the one given last, which is in force in SETUP, EMPTY, FIXED, FREED and FREE, has ended in NONE, LOST and LOST-FREE, and is from before the restart in START.
"Its session" is the open one, else the one that was open last. FIXED and FREE are here as `session_open` made them.

| Event | START | NONE | SETUP | EMPTY | FIXED | FREED | FREE | LOST | LOST-FREE |
|---|---|---|---|---|---|---|---|---|---|
| `head_fixed`, new | 0 SETUP | 0 SETUP | 0 SETUP | 0 SETUP | 1 = | 1 = | 1 = | 1 = | 1 = |
| `head_fixed`, the last | 0 SETUP | 6 = | 0 = | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = |
| `head_fixed`, 0 | 6 = | 6 = | 6 NONE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = |
| `no_animal`, new | 0 EMPTY | 0 EMPTY | 0 EMPTY | 0 EMPTY | 1 = | 1 = | 1 = | 1 = | 1 = |
| `no_animal`, the last | 0 EMPTY | 6 = | 6 NONE | 0 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `no_animal`, 0 | 6 = | 6 = | 6 NONE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = |
| `lamp`, another level above 0 | 6 = | 6 = | 0 that level | 0 that level | 1 = | 1 = | 1 = | 1 = | 1 = |
| `lamp`, 0 | 0 = | 0 = | 0 eye lamp dark | 0 eye lamp dark | 0 eye lamp dark | 0 = | 0 = | 0 = | 0 = |
| `lamp`, above 5000 | 2 = | 2 = | 2 = | 2 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `behavior_lamps`, another mode or flash | 6 = | 6 = | 6 = | 0 that mode | 1 = | 1 = | 1 = | 1 = | 1 = |
| `behavior_lamps`, dark | 0 = | 0 = | 0 = | 0 behavior lamps dark | 0 behavior lamps dark | 0 behavior lamps dark | 0 behavior lamps dark | 0 = | 0 = |
| `behavior_lamps`, out of range | 2 = | 2 = | 2 = | 2 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, fixed, new | 0 FIXED | 0 FIXED | 0 FIXED | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, free, new | 0 FREE | 0 FREE | 0 FREE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, another session with the last | 0 FIXED | 6 = | 6 NONE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, confirmation 0 | 6 = | 6 = | 6 NONE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, out of range | 2 = | 2 = | 2 NONE | 2 NONE | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, the one that opened its session, again | 0 FIXED | 6 = | 6 NONE | 6 NONE | 0 = | 1 = | 0 = | 1 = | 1 = |
| `session_resume`, its session, the last | 0 FIXED | 6 = | 6 NONE | 6 NONE | 0 = | 0 = | 0 = | 6 = | 6 = |
| `session_resume`, its session as free, new | 0 FREE | 6 = | 6 NONE | 6 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = |
| `session_resume`, its session as fixed, new | 0 FIXED | 6 = | 6 NONE | 6 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = |
| `session_resume`, another session, new | 0 FIXED | 6 = | 6 NONE | 6 NONE | 7 LOST | 7 LOST | 7 LOST-FREE | 7 = | 7 = |
| `session_resume`, out of range | 2 = | 2 = | 2 NONE | 2 NONE | 2 LOST | 2 LOST | 2 LOST-FREE | 2 = | 2 = |
| `session_confirm`, its session, fixed, new | 7 = | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 0 FIXED | 6 = |
| `session_confirm`, its session, free, new | 7 = | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 0 FREED | 0 FREE |
| `session_confirm`, its session, the last | 7 = | 7 = | 7 NONE | 7 NONE | 0 = | 0 = | 0 = | 6 = | 6 = |
| `session_confirm`, another session, new | 7 = | 7 = | 7 NONE | 7 NONE | 7 LOST | 7 LOST | 7 LOST-FREE | 7 = | 7 = |
| `session_close`, its session | 0 NONE | 0 = | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE |
| `session_close`, 0 | 0 NONE | 0 = | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE |
| `session_close`, another session | 0 NONE | 0 = | 0 NONE | 0 NONE | 7 = | 7 = | 7 = | 7 = | 7 = |
| `dark` | 0 = | 0 = | 0 NONE | 0 NONE | 0 LOST | 0 LOST | 0 LOST-FREE | 0 = | 0 = |
| `lamp_alive`, the last | 6 = | 6 = | 0 60 s anew | 0 60 s anew | 0 60 s anew | 0 60 s anew | 0 60 s anew | 6 = | 6 = |
| `lamp_alive`, another or 0 | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = |
| `load_begin` | 0 NONE | 0 = | 0 NONE | 0 NONE | 1 = | 1 = | 1 = | 1 = | 1 = |
| 60 s without `lamp_alive` | – = | – = | – NONE | – NONE | – LOST | – LOST | – LOST-FREE | – = | – = |
| 30 minutes since the confirmation | – = | – = | – NONE | – NONE | – = | – = | – = | – = | – = |
| the box restarts | – START | – START | – START | – START | – START | – START | – START | – START | – START |
| any other request | – = | – = | – = | – = | – = | – = | – = | – = | – = |

Read with it:
- **`lamp` and `behavior_lamps` put out in any state and are never refused for it [dark]:** Call 4 refuses them with 1 in a session, Call 22 lets anything put a lamp out. What was put
  out so in a session comes back only through `dark` and a new `session_confirm`. For `behavior_lamps` with `lamps` 0 the two times are not looked at.
- **A level or a mode that is already so is 0** in every state, in a session too. "Already so" for `session_open` and `session_resume` means every number of the payload: for
  `session_resume` the session's own level with `head` 2, and `lamp_mv` 0 with `head` 1. **A resume of the open session with its confirmation but another number is 6, and dark [dark].**
- **The order of the reasons:** "already so" and what is never refused first, then a refusal 1. Then: for `session_open` range, then the confirmation and the state; for `session_resume` range, then the session (7),
  then the confirmation (6); for `session_confirm` range, then the session, then state and confirmation; for `lamp` and `behavior_lamps` range, then the state.
- **Out of range (2)** for `session_open` and `session_resume`: `session` 0; `head` not 1 or 2; `lamp_mv` above 5000, or above 0 with `head` 1; `lamps` above 2; `flash_delay_us` above 500 or
  `flash_us` above 1050, in every mode; `flash_us` 0 with `lamps` 1 **[ours]**. For `behavior_lamps` the last three alike. For `session_confirm`, `head`.
- **A second `head_fixed` in a setup, with a new confirmation, is taken, and the lamp is dark until the next `lamp` [dark].** So is `no_animal` in EMPTY. Each begins its own 30 minutes.
- **`session_close` answered 0 always means that all lamps are dark [dark]:** with no session open it ends a setup and "no animal" too, whatever session it names. In START it also ends the
  chance to resume. **`dark` in START does not**, for the tracker sends `dark` until it is answered, and after that a person may still confirm again for the session that is open on its side.
- **`session_resume` lights in two cases only:** in START, and where nothing changes since it is lit already. The tracker must hold it back without its signs of life (part 8).
- `load_begin` goes dark and opens the relay before it looks at the image, so also when it is then refused with 2 or 4; in a session it is 1 and changes nothing.

**Why a lamp is dark.** `dark_why` is the eye lamp's, `lamps_why` the behavior lamps':

| Number | Means |
|---|---|
| 0 | nothing holds it dark: it is lit, or may be lit and nobody has asked for a level or a mode |
| 1 | the box has started |
| 2 | the session was closed |
| 3 | 60 s of silence |
| 4 | the 30 minutes are over |
| 5 | asked: by `dark`, by a request that put it out or changed the state, by a refused request, by `load_begin` |
| 6 | another session was named |
| 7 | the head is free |
| 8 | the behavior lamps' light has not been released |

It is written at these moments and stays until the next one:

| When | `dark_why` | `lamps_why` |
|---|---|---|
| the box starts | 1 | 1 |
| a confirmation ends by a close, or an open session is closed | 2 | 2 |
| a confirmation ends by 60 s of silence | 3 | 3 |
| a confirmation ends by its 30 minutes | 4 | 4 |
| a confirmation ends by `dark`, a change of state, a refusal but 7, or `load_begin` | 5 | 5 |
| a confirmation ends by a refusal 7 | 6 | 6 |
| SETUP begins | 0 | stays |
| EMPTY begins | 0 | 0 |
| FIXED begins | 0 | 0, or 8 |
| FREE or FREED begins | 7 | 0, or 8 |
| `lamp` 0 puts the eye lamp out | 5 | stays |
| `lamp` sets a level | 0 | stays |
| `behavior_lamps` 0 puts the behavior lamps out | stays | 5 |
| `behavior_lamps` sets a mode | stays | 0 |

**The release.** Until the PI has seen the behavior lamps' light where the eyes can come nearest, and released them, **they are dark in every session**, with a fixed head too: 8. The
release is compiled into the box and names the modes and the longest flash. No request, setting or file changes it. A session whose mode is not released, or whose flash is
longer than the longest released, is opened all the same, with these lamps dark. A session opened with `lamps` 0 has 0 there. EMPTY needs no release: this is how the light is measured.

## 8. What the tracker keeps to

The box cannot see any of this, and a lamp could stay lit without it. (Calls 21 to 23, 33, 34, 41; the plan's Tasks 14 to 16.)

1. **`lamp_alive` goes out once a second**, only while the tracker itself holds the confirmation, its console's thread gave a sign under 5 s ago, and so did `xgaze-run`. No sign is an old
   sign. It stops too when a close that `xgaze-run` marked as on its way has waited for over 5 s.
2. **A confirmation is forgotten first, and what ends it is sent then**: before a `session_close`, a `dark` or a "free"; when an `open` fails or is refused by anybody; when a `lamp_alive` is refused;
   when a report asked for after it was given shows another state or another session; after 60 s without a `lamp_alive` answered 0.
3. **`session_close` and `dark` are sent again every 100 ms until they are answered.** Until then **nothing that lights is sent**, and the console says: "The lamps may still be on."
   So neither can arrive late and meet the next session.
4. **`head_fixed`, `no_animal`, `lamp`, `behavior_lamps`, `session_open` and `session_confirm` are tried three times, 50 ms each.** Without an answer they have failed: the confirmation is dropped, and
   `session_close` (after an open) or `dark` is sent until it is answered. A person confirms again.
5. **`session_resume` is the tracker's to hold back.** It gives the box a fresh 60 s, so the first one and every repeat go out only while both signs of point 1 are under 5 s old and no end is on
   its way. The box cannot tell. It is sent after a restart of the box, or by a tracker that was started again, with the session's own confirmation, if its last `lamp_alive` answered 0 is under 60 s
   old; it is repeated until it is answered or those 60 s are over.
6. **After a `dark` or a silence a person confirms again, with a new number.** If the report names the session, it goes in `session_confirm`; if the box restarted and the report names none, in
   `session_resume`, with the session's own numbers, for which point 5's two signs are needed and no earlier `lamp_alive`. To the wrong one the box answers 6 or 7, that number has ended, and a person confirms once more.
   **A session is resumed as fixed only if it was opened as fixed and nobody has said since that the head is free.** A box that restarted cannot check it and would light the eye lamp: the tracker refuses "fixed" there,
   and the session is closed and opened again.
7. **A head said to be free in a session** is `dark`, until answered, then `session_confirm` with `head` 1. If it is fixed again: `dark`, then `session_confirm` with `head` 2, which a box that
   restarted in between refuses (6): close the session and open it again.
8. **What lights is refused by the tracker** when it is over 5 s old, of unknown age or from the future, looked at just before the box is asked. What puts out is never refused for age.
9. **`session` is a random number, new at each `session_open`**, never 0, also when the same session is opened again. The box cannot check it, and a close that is late is harmless only by it.
   `session_close` 0 is sent only by a program that holds no session itself.
10. **Before anything else it reads a report**, and with `fw` 255.255.255 opens and lights nothing. A `session_resume` by a tracker started again goes before any other request but that one **[ours]**.
11. **One program holds the line at a time.** No other one keeps a lamp lit, and `xgaze-box` has no word that lights one.

**When somebody falls silent:**

| Who falls silent | What the lamps do | After it |
|---|---|---|
| wl-xcon | **They stay lit until the session is closed (the PI, 2026-12-25).** Said in `xgaze-run`'s terminal and in `state` after 10 s | A person closes, or wl-xcon comes back and joins |
| The tracker, or its console thread | Dark within about 65 s. A restart within 60 s takes the session up | A person confirms again |
| `xgaze-run` | Dark within about 65 s | A person confirms again |
| The link to the box, in one direction or both | Dark after 60 s, about 65 s at most | A person confirms again |
| The box itself: a reset, a hang, no power | Dark within 50 ms, by circuit. Back within 60 s, it takes the session up | Later than that, a person confirms again |

These times are what the rules add up to, not measurements; the 50 ms is a TARGET until the bench has shown it.

## 9. The reference and the golden files

- **`wl_xgaze.eyebox`**: `encode_request`, `encode_reply`, `encode_batch` and `decode`; `pack_record` and `unpack_record`; and `HeadState`, parts 6 and 7 on a clock it is given.
- **A golden case** is `name`, `direction` ("to box" or "from box"), `seq`, `message` and `wire` in hex. In `message`, `kind` and `status` are by name and every other field is the number of
  the tables; an answer has the request's name as its `kind`, an unasked batch has "batch". A frame of a kind not in the table is `kind` "unknown" with its `number` (without bit 7) and, in a request, its
  `payload` in hex. `records` is a list of the 32-bit words. **Confirmations and sessions use all 64 bits**: a JSON reader that makes them floating-point numbers reads them wrong.
- **A case whose name ends in "largest"** holds each field's largest number, whether or not the box would take or say it: the codec carries every number that fits.
- **A bad case** is `name`, `wire` and `error`, a word of part 1's table.

## 10. Changing it

Any change to a size, an offset, a list, a state or a meaning takes a new version, new golden files in a new directory, and both sides' agreement. `version`, `kind`, `seq` and the CRC stay where they are, so that
each side can tell. A box and a tracker of different versions do not hear each other: no lamp is lit. Two changes stay in version 1, since no board exists: Task 9's `load_*` payloads, and
whatever the PI changes on seeing the lamps' rules as built.

## What the sources left open

**For the PI's review as built, with the lamps' rules (all [dark]):**

| | Left open, or not in agreement | Written here |
|---|---|---|
| 1 | `lamp` 0 and `behavior_lamps` 0 in a session: refused with 1 (Call 4), or always allowed (Call 22) | always allowed; it does not come back without a new confirmation |
| 2 | A second `head_fixed` with a new number while the lamp is lit in a setup: taken (Call 4), or refused (a test's name in Task 6) | taken, and dark at once, until the next `lamp` |
| 3 | What a refused `head_fixed`, `no_animal` or `session_confirm` does to a lamp that is lit: only `session_open` and `session_resume` are described | dark, unless the refusal is 1 |
| 4 | Whether a refusal ends the number carried in the four others than `session_open` | it does |
| 5 | `session_resume` of the open session, right confirmation, another level, mode or flash | 6, and dark |
| 6 | `session_close` naming a session while none is open, in a setup or in "no animal" | 0, and dark |
| 7 | Whether a box that has just started may still take a resume after a `session_close` | no; after a `dark`, yes, or a person's new confirmation could not reach a box that restarted during a silence |

**Gaps that light nothing (all [ours]):** what the box does with frames of kind 0x80 and above, with empty runs and with kind 0x40; a new `seq` for each try; that `move` is never repeated; what a new train does to the eyes; a second change of an eye
while one waits, the same one again, and one without a train; the order of the cameras' fault bits; a record that contradicts itself; a flash of 0 µs; status 2 where Call 4's rows do not name it (`eye`, `records`, `relay`, `session_confirm`);
reason 5 for a refusal and for `load_begin`; `pulse` before the first whole one; that a tracker started again asks for one report before its resume, which Call 23 calls its first request, so that the bench
image is never lit.
