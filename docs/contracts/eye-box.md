# The eye box's control link, byte by byte and state by state (version 1)

What the tracker program and the box in the booth say to each other over one pair of fibers, and what the box does with it. **WELFARE
item 2 (the lamps); `relay` and `move` are item 4 (the motors near the face).** Nothing here approves light on an animal: the PI sees every
part as built first. Provisional until the first board answers.

- **Both sides are built from this file alone:** the box in Rust (`firmware/`), the tracker in C++. The reference is `wl_xgaze/eyebox.py`,
  written from this file and never from either.
- **Examples:** `tests/golden/box-v1/`. `cases.json` has whole frames with what they say, `bad.json` frames that must be refused and the
  name of the fault, `records.json` one pulse's 32 bits, `stream.json` runs of bytes with what a reader finds in them, `traces.json` requests, times and restarts with
  what the box answers, shows and puts out, and `restarts.json` the tracker's count of the box's restarts. `tools/make_golden_box.py` writes them; `--check` compares.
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
| `kind` | kind 0x40, whose answer would look like a batch: it is never used. And a frame that went the wrong way: 0x80 or above at the box, below it at the tracker **[ours]** |
| `length` | a payload that has not the length of its kind |
| `status` | an answer with a status that is not in the list |

The box gives such a frame **no answer** and adds one to `bad_frames`. The tracker treats such a frame as one that did not come. **A run that is too long is one
fault**, however long it is: a reader keeps no more than 302 bytes and drops the rest up to the next `0x00`. What has had no `0x00` yet is not judged. An empty run (a `0x00` right after a `0x00`) is nothing: not answered and not counted **[ours]**. So a
program that opens the line throws away what is unsent and unread, and sends one `0x00` first, which ends whatever an earlier one left half sent.

## 2. Requests and answers

**The box speaks only when asked; only batches come unasked.** An answer's kind is the request's with bit 7 set, and it carries the request's
`seq`. The box answers in the order it was asked. A batch may come between a request and its answer, and delays it by one frame at most.
- The tracker has one request open at a time, and gives each a new `seq`, one that is sent again as well **[ours]**. **An answer counts only if its `kind` and its `seq`
  are both those of the request that is open**; any other is dropped. A program that opens the line starts `seq` at a random number, so that a late answer to the program before it
  is not taken for its own. The box draws nothing from `seq`.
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
| 7 | `another_session` | the session named is not the one that is open, or none is |
| 8 | `not_kept` | the box could not write its note, or cannot count its starts (part 6): nothing is lit |

**The requests.** `u8` to `u64` are unsigned, `i32` signed, one after the other without padding:

| Kind | Name | Payload | Can be refused with |
|---|---|---|---|
| 0x01 | `report` | none | never |
| 0x02 | `train` | `rate_hz` u16, `body_every` u8 | 1, 2 |
| 0x03 | `eye` | `eye` u8, `what` u8, `at` u32 | 2, 3 |
| 0x04 | `records` | `run` u8, `first` u32, `n` u8 | 2, 3 |
| 0x10 | `head_fixed` | `confirm` u64 | 1, 6, 8 |
| 0x11 | `dark` | `silence` u8 | 8 |
| 0x12 | `lamp` | `mv` u16 | 1, 2, 6, 8 |
| 0x13 | `session_open` | `session` u64, `head` u8, `confirm` u64, `lamp_mv` u16, `lamps` u8, `flash_delay_us` u16, `flash_us` u16 | 1, 2, 6, 8 |
| 0x14 | `session_resume` | `session` u64, `head` u8, `confirm` u64, `lamp_mv` u16, `lamps` u8, `flash_delay_us` u16, `flash_us` u16 | 2, 6, 7, 8 |
| 0x15 | `session_confirm` | `session` u64, `head` u8, `confirm` u64 | 2, 6, 7, 8 |
| 0x16 | `session_close` | `session` u64 | 7, 8 |
| 0x17 | `lamp_alive` | `confirm` u64 | 6 |
| 0x18 | `no_animal` | `confirm` u64 | 1, 6, 8 |
| 0x19 | `behavior_lamps` | `lamps` u8, `flash_delay_us` u16, `flash_us` u16 | 1, 2, 6, 8 |
| 0x1A | `behavior_return` | `session` u64, `number` u64 | 6, 7, 8 |
| 0x20 | `relay` | `on` u8 | 1, 2 |
| 0x21 | `move` | `slide` u8, `steps` i32 | 1, 2, 3 |

**`dark` is never refused, and all lamps go dark, whatever `silence` says.** 1 is the tracker's own, after 60 s without an answer (part 8, point 2): the box does as if its own 60 s had run out, so the behavior lamps keep their right to come back (part 6). **With 0, and any other number, it ends everything.** The 1 is
needed for a link that carries our requests and loses the answers: without it the lamps would stay lit for up to 60 s more, and with 0 they could not come back. **[ours]**

0x30 `load_begin`, 0x31 `load_chunk` and 0x32 `load_commit` are kept for firmware loading. The plan's Task 9 writes their payloads and golden cases
here; until then the box answers them 5 and a reader reads them as unknown. What `load_begin` does to the lamps is settled already (part 7).

**Sent twice.** A request that asks for what already is so is answered 0 and changes nothing, before any refusal is looked at: neither a level, nor the
60 s, nor the 30 minutes. So each may be sent again when its answer is lost. A confirmation that has ended is never "already so".
**`move` is the exception: sent twice, it moves twice.** It is never sent again; when its answer is lost, a person looks **[ours]**.

**A refused request changes nothing, but for the five that carry a confirmation:** `head_fixed`, `no_animal`, `session_open`, `session_resume` and
`session_confirm` (part 6), and `behavior_return`, whose number is treated the same. A value outside its list is 2 wherever it stands. **If more than one refusal fits, the answer is the first of 1, 2, 7, 3, 6, 8**, after "already so"
and after what is never refused. So `relay` with `on` 2 is 1 in a session and 2 outside one. A length that is wrong was refused before all this (part 1).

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

74 bytes. "Taken at one instant": all of it is as the box stands when it answers.

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | u8 | `fw_major` | the firmware's version, three numbers. **255.255.255 is the bench image: a tracker opens nothing and lights nothing with it** |
| 1 | u8 | `fw_minor` | |
| 2 | u8 | `fw_patch` | |
| 3 | u32 | `boot_count` | the count of the box's starts, kept without power, and the upper 32 bits of every confirmation made for this start (part 6). A higher one is a restart, silence is not. **0: the box cannot count its starts, and lights nothing: a tracker opens nothing with it** |
| 7 | u8 | `reset_cause` | 0 unknown, 1 power on, 2 watchdog, 3 held break, 4 firmware loaded, 5 brown-out. **Only 2 is bridged** (part 6) |
| 8 | u32 | `uptime_ms` | since the start; wraps after 49.7 days. **The box's own 60 s and 30 minutes run on a clock that does not wrap** (64 bits), and so does the tracker's |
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
| 48 | u8 | `head` | 0 unknown, 1 free, 2 fixed, 3 no animal. After a restart 0, until a resume or a person says |
| 49 | u8 | `dark_why` | why the eye lamp is dark: part 7 |
| 50 | u8 | `lamps_why` | why the behavior lamps are dark: part 7 |
| 51 | u8 | `released` | which modes of the behavior lamps the PI has released for sessions: 0 none, 1 flash, 2 steady, 3 both |
| 52 | u16 | `setup_left_s` | what is left of the 30 minutes of a setup or of "no animal", in s, rounded up; else 0 |
| 54 | u64 | `session` | the open session's number, also after a restart; 0 none is open |
| 62 | u16 | `lamp_mv` | the eye lamp's level as it is set now; 0 dark |
| 64 | u8 | `lamps` | the behavior lamps as they are now: 0 dark, 1 flash, 2 steady |
| 65 | u8 | `relay` | 1 closed |
| 66 | u16 | `barcode_age_ms` | since the barcode line last changed; 65535 that or more, or not since the start |
| 68 | u32 | `faults` | bits, below |
| 72 | u16 | `bad_frames` | since the start; stops at 65535 |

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
| 15 | **the box's note is not in order** (part 6): the last one could not be written, or what was found at the start could not be read. Until one is written |
| 16 | **the box needs a restart soon:** there is room for fewer than 64 more notes **[ours]**. Nothing is wrong yet |
| 17 to 31 | written 0, ignored when read |

Bit 15 and a `boot_count` of 0 mean that nothing can be lit, or could not a moment ago: the box is looked at. With bit 16 alone all goes on, and **the box is restarted between two sessions, after the `session_close` was answered**: with
a session open it makes no room, since nothing is erased then.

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

**A confirmation** is a number of 64 bits, never 0, made by the tracker at the moment a person confirms something, for that alone. **Its upper 32 bits are the box's `boot_count`** from the newest
report, its lower 32 are random. The box lights nothing without one in force, and remembers of which kind it is:

| Kind | Made when a person | Sent in | Allows |
|---|---|---|---|
| fixed, for a setup | confirms that the head is fixed, before a session | `head_fixed` | the eye lamp, 30 minutes at most |
| fixed, for a session | opens a session as head-fixed, or confirms it again after the lamps went dark in one | `session_open`, `session_resume`, `session_confirm` with `head` 2 | the eye lamp at the session's own level, and the behavior lamps once released |
| free | opens a session with a free head, or says in one that the head is free | `session_open`, `session_resume`, `session_confirm` with `head` 1 | the behavior lamps once released; **never the eye lamp** |
| no animal | confirms that no animal is in the booth | `no_animal` | both, 30 minutes at most; **never a session** |

One kind is never taken for another, before it has ended or after. "Free" exists in a session only: outside one, "the head is free" is `dark`.

**In `session_open` "free" says "no eye lamp in this session", and not where the head is.** So a session without eye tracking (`without_eyes`, Call 40) is opened with
`head` 1 and `lamp_mv` 0, whatever the person said of the head. The box needs no field and no state for it; the tracker alone knows the rest.

**A new number is taken only if it was made for this start of the box.** With other upper bits, from an earlier start or for one to come, it is refused with 6, whatever else is known of it. Only the one that
waits after a restart (below) may be older, and only a `session_resume` brings it back. So a number from before a restart never lights anything, also when the note that knew its end is lost. If the box restarts
between the report and the request, the request is refused, and a person confirms again.

**What ends a confirmation.** Everything here makes both lamps dark at the same moment, and the box never takes that number again:
1. `dark`.
2. `session_close`, but for one that names another session than the open one.
3. 60 s without a `lamp_alive` that carries it: at 60 000 ms, not at 59 999; or a `dark` with `silence` 1. The behavior lamps keep their right to come back.
4. 30 minutes since it was given, for a setup and for "no animal". A change of level, or the same confirmation again, does not lengthen them.
5. A change of state: another confirmation that is taken in its place, `session_open` out of a setup among them.
6. **A refused `session_open`**, out of a setup or out of "no animal", unless the refusal is 1.
7. A refused `session_resume`, for any reason. If nothing is in force, after a restart or a silence, the behavior lamps keep their right to come back.
8. A refused `head_fixed`, `no_animal` or `session_confirm`, unless the refusal is 1 **[dark]**.
9. `load_begin`, unless a session is open.
10. `lamp` 0 in a session, if the confirmation gives an eye lamp level above 0; and `behavior_lamps` 0 in one, if the behavior lamps are lit or may come back, **also while their mode is not released** **[dark]**. Both are then the same as `dark` with 0, so all lamps go out: no note is written beside a lit lamp. In a session that was opened with `lamps` 0, `behavior_lamps` 0 finds all as it asks and changes nothing, and the eye lamp stays lit.
11. A restart of the box, for a setup and for "no animal"; **and for a session too, unless the box's own program restarted without a loss of power.** Then it waits (below).
12. A note that cannot be written, for the confirmation that it was to hold, and for one that a resume was to bring back.

**A refusal also ends the confirmation that the request carried**, so that the same request sent again is refused too: said of `session_open` by Call 4, and of the
other four here **[dark]**. **Refusal 1 leaves the open session as it is**, and its confirmation if that is the one carried; any other that it carried is ended all the same, in the box's memory. **A request
refused with 1 neither writes nor wipes a note**, since a lamp may be lit beside it: the next note has that number, and after a restart it is of an earlier start.

The box keeps the last 64 that ended, also over a restart: first the one that was in force, then the one carried; one that is there already keeps its place, and 0 is never one.

**Only `lamp_alive` moves the 60 s.** They begin when a confirmation comes into force and run while one is. No `report`, `records`, `eye`, `lamp` or anything else
counts, and no refused `lamp_alive`; the same `session_resume` again does not either.

### The behavior lamps after a restart or a silence

**"Behavior lamps come back alone" (the PI, 2026-12-25), and later that day "Come back at any time":** "As long as the session is open, the behavior lamps come back by themselves, even after an hour without power", **and "Come back in these cases too":** "The behavior lamps come back by themselves after every restart in an open session. Only the eye lamp waits for a person." **And after our PC program was itself away for 60 s or more, "Behavior lamps come back too":** "When the PC program is running again and the session is still open, the behavior lamps come on by themselves. Only the eye lamp waits for a person." **The box cannot tell a cable from a program, so it is one rule for every silence; for the cable alone the PI has not said so himself [ours, for his next review].** So they light up without anyone having looked, also after hours, and again and again if the box keeps restarting. The eye lamp is not touched by it: its rules are those of the note, below.
- **The box lights nothing by itself.** The tracker that holds this very session open asks for it with **`behavior_return`**: the `session` and a `number`. It carries no head, no level and no mode. The box gives the behavior lamps what the session was opened with, if it is released, and the eye lamp nothing.
- **It is taken after a start of any cause and after a silence, at any time after it and any number of times, if all of this is so:** the note is whole and names this very session; it says that the behavior lamps may come back; `number` was made for this start; `boot_count` is not 0; and a new note was written and read back first. Else it is dark, and refused with 7, 6 or 8. It may take the place of a `session_resume`: a confirmation that waits has ended then.
- **The note says so from the moment a confirmation, "fixed" or "free", is given in a session that has a behavior mode, until these lamps are put out:** by `dark`, by `behavior_lamps` 0, by `lamp` 0 where that ends the confirmation, by a close, or by a refusal that darkens. **So a person's 0 stays 0**, over any number of restarts, until a person confirms the head again.
- **A restart and a silence do not end it:** no cause of a restart, no time after one, no refused `session_resume` while nothing is in force, no 60 s that ran out, for a confirmation or a `number` in force or for one that waits, and no `dark` with `silence` 1. Each confirmation and each `number` has ended by it all the same, for good. **Nor does a `behavior_return` with this session and a number of an earlier start:** it is refused with 6, all is dark, and the right is as it was. Any other refused `behavior_return` ends it.
- **A box that restarts some hundreds of times in one session runs out of notes and stays dark**, with 8, until the session has been closed and the box started again: nothing is erased while a session is open.
- **A note that is lost or damaged leaves these lamps dark:** the box cannot tell then which session it was. The session is closed and opened again.
- **`number` is no confirmation.** It is made like one, new, with this start's `boot_count` in its upper 32 bits (so nothing sent before a restart lights these lamps after it), and is used for one thing: `lamp_alive` with it keeps the behavior lamps lit, and 60 s without it are dark, as ever. It is among the numbers that ended as soon as it is given. No request takes it for a confirmation: it is refused with 6, and all is dark.
- **The head stays unknown**, 0 in the report, with `dark_why` 1. What needs a confirmed head is refused as before.

### The note that outlives a restart

**"Back on by itself, with memory" (the PI, 2026-12-25), and "only after a restart" of the box's own program, not after a loss of power (the PI, the same day). The behavior lamps come back after every restart, when they are asked for (above).** The box keeps one note in its flash, and after a restart lights only what that note still allows. So a tracker or a
restarter that forgets wrongly cannot light the eye lamp on a head that was said to be free, once the box has answered that. What is left is listed [at the end of this part](#what-is-left).

**What is in it:** its version; the `boot_count` of the start that wrote it; the open session as it was opened (every number of `session_open`); the confirmation in force in that session and its kind, "fixed" or "free", which with the
session's own numbers gives the level, the mode and the flash; whether the behavior lamps may come back; and the last 64 confirmations that ended. **A setup's and "no animal"'s confirmation is written among those that ended as soon as it is
given [dark]**: a restart ends it, and it must not be taken again after one. How it lies in the flash is the firmware's own matter and never on the wire.

**When it is written:** at a change of any of that, **and before a resume lights**: that note says what the old one said, but for the `boot_count`, so the box has proved that it can still write. Never for `lamp_alive`, a report, a
level in a setup, a resume that finds all lit already, or a request refused with 1.

**The order is always the same: the outputs go dark, then the note is written and read back, then a lamp may light, then the answer goes out.** So an answer 0 means that the note says so too. **No note is written or wiped while a
lamp is lit**, and one that fails therefore leaves all dark.

**The count of the starts** has a place of its own in the flash, not in a note. It is raised first of all at each start, before any answer, and read back.
- **It never says a number that it said before.** A count that was begun is used up, whole or not: after a cut half way the next start says one more.
- **If the box cannot read it, or cannot raise it, or it is 4294967295 already, `boot_count` is 0** for as long as that start lasts. The box never begins again at 1 by itself and never takes a number from elsewhere.
  With 0 it takes no confirmation: what would light is answered **8**, all is dark for reason 9, and the one that waits ends when it is asked for. What puts out is done as ever.
- **The first count is written on the bench**, together with the first firmware, and after a repair again: the seconds since 1970 at that moment **[ours]**. So it is above every count the board ever had, without anybody knowing that one: a
  box does not start once a second. The bench image has no part in it, and no request changes it.

**After a restart** all is dark, and the box reads its note:
- **The session is still open**, with `head` 0 and reason 1. What a session forbids stays forbidden: `relay`, `move`, `load_begin`, a setup.
- **The confirmation that was in force is not in force. If the restart is bridged (the table below), it waits**, for 60 s from the start of the box, for one thing only: a `session_resume` that matches the note in **every** number. That brings back what it
  gave, the eye lamp only if it is "fixed". A resume never brings a number that the box does not hold.
- **After any other restart it has ended**, with reason 1, and the box writes that into its note before it answers anything. So a restart that follows cannot bridge the power cut before it.
  The session stays open, and a person's `session_confirm` lights it. The behavior lamps may come back before that, when `behavior_return` asks for it (above); all are dark until then.
- **A person's new confirmation goes by `session_confirm`**, here as everywhere, and ends the one that waits.
- All that ends a confirmation in force ends one that waits, and with the same reasons. **After its 60 s only the behavior lamps may still come back.** `session_confirm` with the number that waits is refused with 6 and ends it **[dark]**: only a resume brings it back.
- A second restart changes nothing: it waits again, for 60 s from that start, for the third time as for the first. **The box cannot know how long it was away.** The limit over the whole outage is the tracker's (part 8, point 5).

| `reset_cause` | Means | What the RP2350 says of it (`POWMAN` `CHIP_RESET`) | Bridged |
|---|---|---|---|
| 0 | the box cannot tell: no flag, more than one, one that is not named here, or 2 without its marker | none, or `HAD_GLITCH_DETECT`, `HAD_SWCORE_PD`, the debugger's three, and so on | no |
| 1 | the power came on | `HAD_POR` | no |
| 2 | the watchdog ended a program that hung or crashed; the power was there throughout | one `HAD_WATCHDOG_RESET_...` flag alone, `WATCHDOG` `REASON` says `TIMER`, **and the marker is there** | yes |
| 3 | the PC held its break, or RUN was low for another reason | `HAD_RUN_LOW` | no |
| 4 | new firmware was loaded, and it restarted the box itself | as 2, but `REASON` says `FORCE`. It cannot happen in a session | no |
| 5 | brown-out | `HAD_BOR` | no |

- **Why 3 is not bridged:** the chip says only that RUN was low, and RUN may be held low to make the first start longer, so a loss of power can look the same. **Any doubt about the cause counts as a loss of power** (the PI, 2026-12-25). It is about the eye lamp only: the behavior lamps do not ask for the cause.
- **The marker** is the `boot_count` in one of `POWMAN`'s scratch registers. A power-on, a brown-out and RUN clear those registers and a watchdog's reset does not, so it is a second witness. **Each start reads it and sets it to 0 first of all**, and writes its own once its note is
  written and read back. **If the note that this start owes was not written and read back, or `boot_count` is 0, no marker is written and the register is set to 0. A start that owes no note writes it after its count.** A note is owed when the restart is not bridged and something waited. So a loss of power that could not
  be noted is not forgotten at the next restart, and what follows a start that hung before its note is not bridged either **[ours]**. Where the marker is missing, `reset_cause` says 0 and not 2. **The register is also set to 0 whenever the box could neither write a note nor make the old ones unreadable**, so with every `dark` that is answered 8, and stays 0 until the next start: that restart is not bridged, whatever the old note says.
- Read 2026-12-25 in the RP2350 data sheet, release 9, build 19/11/2026: the flags in §6.4 (pp. 426 to 428), what each reset clears in §7.3.1 to §7.3.3 (Table 560, pp. 451 to 453), `REASON` in §12.9. **What this chip really reports for each cause on this
  board is UNVERIFIED until Task 30 has shown it.**

**Any doubt is dark.** If the newest note is damaged, half written, of another version, or longer or shorter than its own count of numbers says, the box does not go back to the one before it: it has no session, no confirmation that waits, and no number that ended,
and says so with `faults` bit 15. So it is with no note at all, but without the bit. A session that was open can then only be closed and opened again. No number
of an earlier start is taken then either. **Zeros are such a doubt too:** something was there.

**If a note cannot be written**, or does not read back as it was written, the box makes the notes that are there unreadable; flash can always be written over with zeros, without an erase.
Nothing is lit, and what was asked fails:
- `head_fixed`, `no_animal`, `session_open`, `session_confirm`, `behavior_return` **and a `session_resume` that was to light** are answered **8**, all is dark for reason 9, and the number has ended. After `session_open` no session is open; after the
  last three it still is. **With `boot_count` 0 a `session_resume` leaves the behavior lamps' right for the next start; a `behavior_return` is not sent then (part 8, point 4), and ends it.**
- **`dark`, `session_close`, and `lamp` 0 and `behavior_lamps` 0 that end a confirmation, put out all the same.** They are answered 0 if the notes there are unreadable now, for then a restart lights nothing. If that failed too they
  are answered **8 [dark]**: dark now, but the old note is still there. The next one tries again, and no restart is bridged meanwhile (the marker, above). **In a session `lamp` 0 and `behavior_lamps` 0 are then the same as `dark` with 0, whatever is lit:** 8 each time, until it is stored.
- Any other refusal but 1 keeps its own status, and is dark. 1 needs no note.
- The start's own note, after a restart that is not bridged: the notes are made unreadable, and all stays dark. Then no session is open after the next start, unless a request has written a new note before it. If that failed too, the old note is still there, and the missing marker keeps the next restart from being bridged.

**A cut of the power at any moment** leaves the old note, whole, if nothing of the new one was written; a note in doubt; or the new note. Never a mixture. What was asked was never answered. **After the cut nothing waits, whichever of the three it is**, and the number that the request carried is of an
earlier start: a person confirms again. The behavior lamps may come back if that newest note is whole and says so.

### What is left

The note, the count of the starts and the two answers of the PI leave these cases, each **only together with a tracker or a restarter that forgets wrongly** (part 8 forbids each of them):

| Case | Is it still open |
|---|---|
| A "free" that the box never answered: the link was dead, or the box hung before it had written the note | **Yes.** If the box is then restarted by its watchdog, the old confirmation waits for 60 s. A cut of the power is no longer such a case for the eye lamp |
| Anything that ended the behavior lamps' right and could not be stored: a `dark`, `lamp` 0, `behavior_lamps` 0 or a close that was answered 8 or never, or a refusal that darkens; and then a restart and a flash that works again | **Yes, for the behavior lamps only**, if a `behavior_return` is sent although an end is on its way or these lamps are no longer known as lit, which part 8, points 2, 3 and 5, forbid. The eye lamp cannot come back so after an 8, which takes the marker away; without an answer it is the case above |
| A number that the box never saw: a "fixed" never got out, "free" was answered, and then the old request is sent, all in one start of the box | **Yes, if a `dark` was answered in between, and also after a silence (60 s, or a `dark` with 1).** While the "free" is in force the old "fixed" is refused (6), and its number has ended. Part 8, points 4 and 8, forbid it: nothing old is sent, and no number that was given up |
| A number that ended more than 64 numbers ago, in the same start | **Yes.** The box remembers the last 64. Part 8, point 2, forbids it: what has ended is forgotten |
| A long time without power, and a tracker whose clock is wrong | No: a loss of power is never bridged. The behavior lamps come back after any time, by design. For a box that was held in a hang, the watchdog ends that within its own time |
| The note lost, cut half way, or wiped with the flash full, and an old number sent again | No: a number of an earlier start is not taken |
| A flash that stays dead | No: a resume needs a note, and a start needs its count |

## 7. The head's state, and what each lamp does

The box looks at its clock before it looks at a request. If the 60 s and the 30 minutes have both run out since it last looked, the one that ran out first counts, and
the 60 s if both did at once.

**The states.** `head` and `session` are what the report says. "Unknown" is one word in the report and ten states here:

| State | `head` | `session` | Eye lamp | Behavior lamps |
|---|---|---|---|---|
| NONE: unknown, no session | 0 | 0 | dark | dark |
| SETUP: fixed, for a setup | 2 | 0 | dark until `lamp` | dark |
| EMPTY: no animal | 3 | 0 | dark until `lamp` | dark until `behavior_lamps` |
| FIXED: fixed, in a session | 2 | open | the session's level | the session's mode, if released |
| FREED: free, in a session that was opened as fixed | 1 | open | dark | the session's mode, if released |
| FREE: free, in a session opened as free | 1 | open | dark | the session's mode, if released |
| LOST: unknown, in a session that was opened as fixed | 0 | open | dark | dark |
| LOST-FREE: unknown, in a session opened as free | 0 | open | dark | dark |
| KEPT-FIXED: restarted out of FIXED without a loss of power, its confirmation waits; the behavior lamps may come back without it | 0 | open | dark | dark |
| KEPT-FREED: the same out of FREED, its confirmation waits | 0 | open | dark | dark |
| KEPT-FREE: the same out of FREE, its confirmation waits | 0 | open | dark | dark |
| CUT: after a restart or a silence in a session opened as fixed whose behavior lamps nobody had put out, and nothing waits any more; they may come back | 0 | open | dark | dark |
| CUT-FREE: the same in a session opened as free | 0 | open | dark | dark |
| BACK: out of CUT, the behavior lamps came back; nobody has confirmed the head | 0 | open | dark | the session's mode, if released |
| BACK-FREE: the same out of CUT-FREE | 0 | open | dark | the session's mode, if released |

A box that has never had a note is in NONE.

- **Every way into a state goes through dark:** both lamps are dark first, and then what the new state gives comes on, in the same step.
- **"The session's" level and mode** are the ones it was opened with. `session_confirm` gives back these and no others.
- **To light the eye lamp:** level 0, then the driver's supply, then the level. To go dark: all at once. The supply is on only while the level is above 0.
- **The flash** follows the face trigger, so it needs the train running, also in EMPTY. Steady does not.

**Every request and every event in every state.** A cell has the answer and the state after it. **`=`: nothing changes** in what the report says of the head and the lamps, what waits still waits, and the
60 s and the 30 minutes run on. A cell with a state name goes dark first, also when it names the state it is in. "–" is an event without an answer, "own" the answer that parts 2 to 4 give the request. "New" is a confirmation never
seen, made for this start of the box; "of another start" is one never seen that was not; "the last" is the one given last, which is in force in SETUP, EMPTY, FIXED, FREED and FREE, in BACK and BACK-FREE is the `number` that keeps the behavior lamps lit, waits in the three KEPT states, and has ended in the others.
"Its session" is the open one, else the one that was open last. FIXED and FREE are here as `session_open` made them. The behavior lamps are released, and the notes can be written.

| Event | NONE | SETUP | EMPTY | FIXED | FREED | FREE | LOST | LOST-FREE | KEPT-FIXED | KEPT-FREED | KEPT-FREE | CUT | CUT-FREE | BACK | BACK-FREE |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `head_fixed`, new | 0 SETUP | 0 SETUP | 0 SETUP | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `head_fixed`, of another start | 6 = | 6 NONE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `head_fixed`, the last | 6 = | 0 = | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `head_fixed`, 0 | 6 = | 6 NONE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `no_animal`, new | 0 EMPTY | 0 EMPTY | 0 EMPTY | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `no_animal`, of another start | 6 = | 6 NONE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `no_animal`, the last | 6 = | 6 NONE | 0 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `no_animal`, 0 | 6 = | 6 NONE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `lamp`, another level above 0 | 6 = | 0 that level | 0 that level | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `lamp`, 0 | 0 = | 0 eye lamp dark | 0 eye lamp dark | 0 LOST | 0 = | 0 = | 0 = | 0 = | 0 LOST | 0 = | 0 = | 0 = | 0 = | 0 = | 0 = |
| `lamp`, above 5000 | 2 = | 2 = | 2 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `behavior_lamps`, another mode or flash | 6 = | 6 = | 0 that mode | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `behavior_lamps`, dark | 0 = | 0 = | 0 behavior lamps dark | 0 LOST | 0 LOST | 0 LOST-FREE | 0 = | 0 = | 0 LOST | 0 LOST | 0 LOST-FREE | 0 LOST | 0 LOST-FREE | 0 LOST | 0 LOST-FREE |
| `behavior_lamps`, out of range | 2 = | 2 = | 2 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, fixed, new | 0 FIXED | 0 FIXED | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, free, new | 0 FREE | 0 FREE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, fixed, of another start | 6 = | 6 NONE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, another session with the last | 6 = | 6 NONE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, confirmation 0 | 6 = | 6 NONE | 6 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, out of range | 2 = | 2 NONE | 2 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_open`, the one that opened its session, again | 6 = | 6 NONE | 6 NONE | 0 = | 1 = | 0 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| `session_resume`, its session, the last | 7 = | 7 NONE | 7 NONE | 0 = | 0 = | 0 = | 6 = | 6 = | 0 FIXED | 0 FREED | 0 FREE | 6 = | 6 = | 6 LOST | 6 LOST-FREE |
| `session_resume`, its session, the last, another level, mode, flash or head | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = | 6 CUT | 6 CUT | 6 CUT-FREE | 6 = | 6 = | 6 LOST | 6 LOST-FREE |
| `session_resume`, its session as free, new | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = | 6 CUT | 6 CUT | 6 CUT-FREE | 6 = | 6 = | 6 LOST | 6 LOST-FREE |
| `session_resume`, its session as fixed, new | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = | 6 CUT | 6 CUT | 6 CUT-FREE | 6 = | 6 = | 6 LOST | 6 LOST-FREE |
| `session_resume`, its session, confirmation 0 | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = | 6 CUT | 6 CUT | 6 CUT-FREE | 6 = | 6 = | 6 LOST | 6 LOST-FREE |
| `session_resume`, another session, new | 7 = | 7 NONE | 7 NONE | 7 LOST | 7 LOST | 7 LOST-FREE | 7 = | 7 = | 7 CUT | 7 CUT | 7 CUT-FREE | 7 = | 7 = | 7 LOST | 7 LOST-FREE |
| `session_resume`, out of range | 2 = | 2 NONE | 2 NONE | 2 LOST | 2 LOST | 2 LOST-FREE | 2 = | 2 = | 2 CUT | 2 CUT | 2 CUT-FREE | 2 = | 2 = | 2 LOST | 2 LOST-FREE |
| `session_confirm`, its session, fixed, new | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 0 FIXED | 6 = | 0 FIXED | 0 FIXED | 6 LOST-FREE | 0 FIXED | 6 LOST-FREE | 0 FIXED | 6 LOST-FREE |
| `session_confirm`, its session, free, new | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 0 FREED | 0 FREE | 0 FREED | 0 FREED | 0 FREE | 0 FREED | 0 FREE | 0 FREED | 0 FREE |
| `session_confirm`, its session, free, of another start | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = | 6 LOST | 6 LOST | 6 LOST-FREE | 6 LOST | 6 LOST-FREE | 6 LOST | 6 LOST-FREE |
| `session_confirm`, its session, the last | 7 = | 7 NONE | 7 NONE | 0 = | 0 = | 0 = | 6 = | 6 = | 6 LOST | 6 LOST | 6 LOST-FREE | 6 LOST | 6 LOST-FREE | 6 LOST | 6 LOST-FREE |
| `session_confirm`, its session, the last with the other head | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = | 6 LOST | 6 LOST | 6 LOST-FREE | 6 LOST | 6 LOST-FREE | 6 LOST | 6 LOST-FREE |
| `session_confirm`, its session, confirmation 0 | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = | 6 LOST | 6 LOST | 6 LOST-FREE | 6 LOST | 6 LOST-FREE | 6 LOST | 6 LOST-FREE |
| `session_confirm`, another session, new | 7 = | 7 NONE | 7 NONE | 7 LOST | 7 LOST | 7 LOST-FREE | 7 = | 7 = | 7 LOST | 7 LOST | 7 LOST-FREE | 7 LOST | 7 LOST-FREE | 7 LOST | 7 LOST-FREE |
| `session_confirm`, `head` not 1 or 2 | 2 = | 2 NONE | 2 NONE | 2 LOST | 2 LOST | 2 LOST-FREE | 2 = | 2 = | 2 LOST | 2 LOST | 2 LOST-FREE | 2 LOST | 2 LOST-FREE | 2 LOST | 2 LOST-FREE |
| `session_close`, its session | 0 = | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE |
| `session_close`, 0 | 0 = | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE | 0 NONE |
| `session_close`, another session | 0 = | 0 NONE | 0 NONE | 7 = | 7 = | 7 = | 7 = | 7 = | 7 = | 7 = | 7 = | 7 = | 7 = | 7 = | 7 = |
| `dark` | 0 = | 0 NONE | 0 NONE | 0 LOST | 0 LOST | 0 LOST-FREE | 0 = | 0 = | 0 LOST | 0 LOST | 0 LOST-FREE | 0 LOST | 0 LOST-FREE | 0 LOST | 0 LOST-FREE |
| `dark`, for silence | 0 = | 0 NONE | 0 NONE | 0 CUT | 0 CUT | 0 CUT-FREE | 0 = | 0 = | 0 CUT | 0 CUT | 0 CUT-FREE | 0 = | 0 = | 0 CUT | 0 CUT-FREE |
| `lamp_alive`, the last | 6 = | 0 60 s anew | 0 60 s anew | 0 60 s anew | 0 60 s anew | 0 60 s anew | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 0 60 s anew | 0 60 s anew |
| `lamp_alive`, another or 0 | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = | 6 = |
| `behavior_return`, its session, new | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = | 0 BACK | 0 BACK | 0 BACK-FREE | 0 BACK | 0 BACK-FREE | 6 LOST | 6 LOST-FREE |
| `behavior_return`, its session, of another start | 7 = | 7 NONE | 7 NONE | 6 CUT | 6 CUT | 6 CUT-FREE | 6 = | 6 = | 6 CUT | 6 CUT | 6 CUT-FREE | 6 = | 6 = | 6 CUT | 6 CUT-FREE |
| `behavior_return`, its session, the last | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = | 6 CUT | 6 CUT | 6 CUT-FREE | 6 = | 6 = | 0 = | 0 = |
| `behavior_return`, its session, 0 | 7 = | 7 NONE | 7 NONE | 6 LOST | 6 LOST | 6 LOST-FREE | 6 = | 6 = | 6 LOST | 6 LOST | 6 LOST-FREE | 6 LOST | 6 LOST-FREE | 6 LOST | 6 LOST-FREE |
| `behavior_return`, another session, new | 7 = | 7 NONE | 7 NONE | 7 LOST | 7 LOST | 7 LOST-FREE | 7 = | 7 = | 7 LOST | 7 LOST | 7 LOST-FREE | 7 LOST | 7 LOST-FREE | 7 LOST | 7 LOST-FREE |
| `load_begin` | 0 = | 0 NONE | 0 NONE | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = | 1 = |
| 60 s without `lamp_alive`; for what waits, 60 s since the start | – = | – NONE | – NONE | – CUT | – CUT | – CUT-FREE | – = | – = | – CUT | – CUT | – CUT-FREE | – = | – = | – CUT | – CUT-FREE |
| 30 minutes since the confirmation | – = | – NONE | – NONE | – = | – = | – = | – = | – = | – = | – = | – = | – = | – = | – = | – = |
| the box restarts without a loss of power, and can tell | – NONE | – NONE | – NONE | – KEPT-FIXED | – KEPT-FREED | – KEPT-FREE | – LOST | – LOST-FREE | – KEPT-FIXED | – KEPT-FREED | – KEPT-FREE | – CUT | – CUT-FREE | – CUT | – CUT-FREE |
| the box restarts after a loss of power, or for a cause that is not bridged | – NONE | – NONE | – NONE | – CUT | – CUT | – CUT-FREE | – LOST | – LOST-FREE | – CUT | – CUT | – CUT-FREE | – CUT | – CUT-FREE | – CUT | – CUT-FREE |
| the box restarts, its note in doubt or missing | – NONE | – NONE | – NONE | – NONE | – NONE | – NONE | – NONE | – NONE | – NONE | – NONE | – NONE | – NONE | – NONE | – NONE | – NONE |
| any other request | own = | own = | own = | own = | own = | own = | own = | own = | own = | own = | own = | own = | own = | own = | own = |

Read with it:
- **`lamp` 0 and `behavior_lamps` 0 put out in any state and are never refused for it [dark]:** Call 4 refuses them with 1 in a session, Call 22 lets anything put a lamp out. In a session, one that puts out
  what the confirmation gives, or would after a restart, ends it, as `dark` does; **light comes back only through a new `session_confirm`** (the PI's memory, 2026-12-25; for `behavior_lamps` 0, which that does not
  name, **[dark]**). One that has nothing to put out is "already so": `lamp` 0 with a free head or in a session opened with 0 mV, `behavior_lamps` 0 where the mode is 0 or not released.
  For `behavior_lamps` with `lamps` 0 the two times are not looked at.
- **A level or a mode that is already so is 0** in every state, in a session too. "Already so" for `session_open` and `session_resume` means every number of the payload: for
  `session_resume` the session's own level with `head` 2, and `lamp_mv` 0 with `head` 1. **A resume of the open session with its confirmation but another number is 6, and dark [dark].** For `session_confirm` it means the
  number **and** its `head`: the same number with the other head is 6, and dark.
- **The order of the refusals** is part 2's, 1, 2, 7, 3, 6, 8, after "already so" and what is never refused. 6 stands for the state and for the confirmation alike.
- **Out of range (2)** for `session_open` and `session_resume`: `session` 0; `head` not 1 or 2; `lamp_mv` above 5000, or above 0 with `head` 1; `lamps` above 2; `flash_delay_us` above 500 or
  `flash_us` above 1050, in every mode; `flash_us` 0 with `lamps` 1 **[ours]**. For `behavior_lamps` the last three alike. For `session_confirm`, `head`.
- **A second `head_fixed` in a setup, with a new confirmation, is taken, and the lamp is dark until the next `lamp` [dark].** So is `no_animal` in EMPTY. Each begins its own 30 minutes.
- **`session_close` answered 0 always means that all lamps are dark [dark]:** with no session open it ends a setup and "no animal" too, whatever session it names.
- **`behavior_return` lights in CUT and CUT-FREE only**, and only the behavior lamps. In a KEPT state it is refused with 6 and ends what waits: a resume is the way there.
- **`session_resume` lights in the KEPT states only.** Elsewhere it changes nothing, since all is lit already, or it is refused. The tracker must hold it back without its signs of life (part 8).
- `load_begin` goes dark and opens the relay before it looks at the image, so also when it is then refused with 2 or 4; in a session it is 1 and changes nothing.

**Why a lamp is dark.** `dark_why` is the eye lamp's, `lamps_why` the behavior lamps':

| Number | Means |
|---|---|
| 0 | nothing holds it dark: it is lit, or may be lit and nobody has asked for a level or a mode |
| 1 | the box has started; in a session after a restart that is not bridged, until a person confirms; for the eye lamp also while the behavior lamps are back |
| 2 | the session was closed |
| 3 | 60 s of silence, by the box's clock or by the tracker's, or 60 s after a restart without a resume |
| 4 | the 30 minutes are over |
| 5 | asked: by `dark`, by a request that put it out or changed the state, by a refused request, by `load_begin` |
| 6 | another session was named |
| 7 | the head is free |
| 8 | the behavior lamps' light has not been released |
| 9 | the box could not write its note, or cannot count its starts |

It is written at these moments and stays until the next one. "Ends" is said of one that waits as well:

| When | `dark_why` | `lamps_why` |
|---|---|---|
| the box starts | 1 | 1 |
| a confirmation ends by a close, or an open session is closed | 2 | 2 |
| a confirmation ends by 60 s of silence, or by `dark` with `silence` 1 | 3 | 3 |
| a confirmation ends by its 30 minutes | 4 | 4 |
| a confirmation ends by `dark`, `lamp` 0, `behavior_lamps` 0, a change of state, a refusal but 7, or `load_begin` | 5 | 5 |
| a confirmation ends by a refusal 7 | 6 | 6 |
| a note could not be written for a confirmation that was to light, or the starts cannot be counted | 9 | 9 |
| SETUP begins | 0 | stays |
| EMPTY begins | 0 | 0 |
| FIXED begins | 0 | 0, or 8 |
| FREE or FREED begins | 7 | 0, or 8 |
| BACK or BACK-FREE begins | 1 | 0, or 8 |
| `lamp` 0 puts the eye lamp out, in SETUP and EMPTY | 5 | stays |
| `lamp` sets a level | 0 | stays |
| `behavior_lamps` 0 puts the behavior lamps out, in EMPTY | stays | 5 |
| `behavior_lamps` sets a mode | stays | 0 |

**The release.** Until the PI has seen the behavior lamps' light where the eyes can come nearest, and released them, **they are dark in every session**, with a fixed head too: 8. The
release is compiled into the box and names the modes and the longest flash. No request, setting or file changes it. A session whose mode is not released, or whose flash is
longer than the longest released, is opened all the same, with these lamps dark. A session opened with `lamps` 0 has 0 there. EMPTY needs no release: this is how the light is measured.

## 8. What the tracker keeps to

The box cannot see any of this, and a lamp could stay lit without it. (Calls 21 to 23, 33, 34, 41; the plan's Tasks 14 to 16.) **"The copy" is the one that `xgaze-run`, the restarter, keeps for the next
tracker:** the session, the confirmation with its kind, the numbers it was opened with, when the last `lamp_alive` that was answered 0 was sent, the restarts of the box since a person confirmed (point 5), and that the behavior lamps were lit and nobody put them out (point 2). **Three things of it lie in a file as well, for a restart of the PC:** the session, that fact, and the mark that an end is on its way (point 3). **Never a confirmation or a `number`.**
**Every time in this part is taken on one clock: one that runs while the PC sleeps and never goes back or wraps** (`CLOCK_BOOTTIME` on Linux). What is under 5 s or 60 s old is counted from when it was **sent**, or for a sign from when it was given.

1. **`lamp_alive` goes out once a second**, only while the tracker itself holds the confirmation, its console's thread gave a sign under 5 s ago, and so did `xgaze-run`. No sign is an old
   sign. It stops too when a close that `xgaze-run` marked as on its way has waited for over 5 s.
2. **A confirmation is forgotten first, and what ends it is sent then. "Forgotten" means in every place: the tracker's own memory and the copy.** So it is before a `session_close`, a `dark` or a "free"; when an `open`
   fails or is refused by anybody; when a `lamp_alive` is refused, or a report asked for after it was given shows another state or another session, both but for point 5; after 60 s without a `lamp_alive` answered 0.
   **Only in this last case has `dark` `silence` 1; every other has 0.** It is no end (point 3) and needs no mark: a tracker that finds a confirmation over its 60 s, or none, beside the fact below sends it itself. If a `dark` with 0 or a `session_close` comes to be due before it is answered, that takes its place, never the other way round. **After its answer 0 it is point 5's `behavior_return`.**
   **One fact outlives the 60 s, in the tracker, in the copy and in the file: that the behavior lamps were lit in this session and nobody put them out.** Only a person's off (`dark`, "free", `lamp` 0 or `behavior_lamps` 0), a close or a `dark` with 0 clears it, **at the moment it is asked for, whether or not the box hears it**; a confirmation that lights them again sets it, and an answered `behavior_return` **only if no off or close was asked for since it was sent**.
   **The file:** a new session's number replaces the old one, without the fact, before its `session_open` goes out. An off or a close is sent to the box at once, and is said to be done only when the box has answered it and the file has it. It is written beside the old one, with a check over all of it, forced to the disk, and then put in its place; then the folder is forced to the disk too. **It has one writer:** the tracker's console thread, or, while no tracker runs, `xgaze-box close` or `dark`; a lock held as long as one of them runs keeps the others out. **If it is missing, damaged or of another version, or names another session than the report:** `dark` with 0, and a person confirms.
   **`xgaze-box dark` and `xgaze-box close`, run by hand, forget it too, before they send:** `dark` erases the confirmation and the fact in the copy and the file, and leaves the session there, which stays open and for which a person confirms again; `close` erases both.
3. **`session_close` and `dark` are sent again every 100 ms until they are answered 0**, or 7 for a close. Until then **nothing that lights is sent**, and the console says: "The lamps may still be on." On an 8 they are sent once a second, and
   the console says instead: **"The eye box cannot store that the lamps are off. Take the animal out as usual, then pull the mains plug of the eye box's power supply."** The lamps are dark already. All of them get their power through the box from that one supply, so without it none can be lit. The start after it is a power-on: the eye lamp stays dark until a person confirms, and the behavior lamps too, since a tracker with an end on its way sends no `behavior_return` **[dark]**. **The mark that an end is on its way is made with the forgetting, is kept beside the copy and in the file, and outlives
   the tracker and the PC: only the box's answer takes it away.** A new tracker that finds it sends that `session_close` or `dark` before anything else but a report, and takes no confirmation from the copy.
4. **A confirmation is made after a report**, with that report's `boot_count` in its upper 32 bits (part 6); with 0 there none is made, and what a person asked for fails as in point 13. **`head_fixed`, `no_animal`, `lamp`, `behavior_lamps`, `session_open` and `session_confirm` are tried three times, 50 ms each**, always with the same number, after a restart of the box as well: it is refused then (6), since it was made for another start. Without an answer they have failed: the confirmation is dropped, and
   `session_close` (after an open) or `dark` is sent until it is answered. A person confirms again.
5. **A box that restarted** reports another `boot_count`: a higher one, or 0. A refused `lamp_alive` may be the first sign of it, so it is judged only after a report that was asked for afterwards:
   - **a session's confirmation is then not forgotten but set aside**, no `lamp_alive` goes out, and `session_resume` is sent with that very number and the session's own;
   - **that only if `reset_cause` is 2 and it is not the third restart within 10 minutes;** in any other case the confirmation is forgotten and a person confirms again;
   - **where `session_resume` may not be sent, or is refused with 2, 6 or 7, `behavior_return` is sent and no `dark`, which would end the right** (below). On an 8 point 13 holds, without a `dark`: the box's next start begins this point anew;
   - a setup's or "no animal"'s is forgotten;
   - **with the same `boot_count`, the same session, `head` 0 and `dark_why` 3 the box has counted a silence:** the confirmation is forgotten, and `behavior_return` is sent as after a restart. With the same `boot_count` and anything else it is point 2, and dark.
   **`session_resume` is the tracker's to hold back.** It gives the box a fresh 60 s, so the first one and every repeat go out only while both signs of point 1 are under 5 s old and no end is on
   its way; without a sign the confirmation is forgotten. It is repeated until it is answered, or until 60 s have gone by **since the last `lamp_alive` that was answered 0 was sent**, on a clock that runs while the PC sleeps and never wraps. Before the first of
   these it is the request that brought the confirmation into force, or a resume, that counts. The box cannot time
   its own outage, so this is the only limit over it. After it, and on a refusal, the confirmation is forgotten.
   - **The behavior lamps come back by themselves after every restart of the box and after every silence, ours included, at any time and any number of times (the PI, 2026-12-25; for the cable alone ours).** The tracker forgets the confirmation everywhere but for the start it was made in and the times of the restarts, and sends `behavior_return` with the session that it holds open and a new number. **It asks for neither the cause, nor the count, nor how long the box or our own programs were away.** What must hold:
     these lamps were lit and nobody has put them out, by the fact that point 2 keeps; the session that the report names is that very one, and is still open here: nobody has closed it; `boot_count` is not 0; no end is on its way, and a `dark` for silence has been answered; and both signs of point 1 are under 5 s old, else it waits for them.
   - **Without an answer to it, or on a 6, the tracker first asks for a report, until one comes.** If `boot_count` has risen, the box has restarted once more: this point begins anew, with a new number and without a `dark`, as often as it happens. If it has not, the same number is sent again, three tries in all; after the third, on a 7, or if the report says that no session or another one is open, `dark` with 0 is sent and a person confirms. An 8 is point 13, without a `dark`.
   - **An answer 0 means that the session is taken up**, as after a resume: the train is started after it, then both eyes. Without a train nothing flashes, and the behavior lamps would stay dark in flash mode. From then on `lamp_alive` goes out with that number under all of point 1's rules, and a report is held against `head` 0. The copy keeps the number and that it is one of these, never as a confirmation; a new tracker that finds it goes on with `lamp_alive`,
     or after another restart of the box or another silence asks again by this same point.
   - **What the console says**, when the restart was not bridged: **"The eye box lost its power, or restarted for a reason it cannot tell. The eye lamp stays dark until a person looks and confirms the head again."** After a silence: **"Our program or the cable to the eye box was silent for a minute or more. The eye lamp stays dark until a person looks and confirms the head again."** And after either, or after the sentence on restarts below, what holds of the behavior lamps, by the last report: **"The behavior lamps came back by themselves."** only once `behavior_return` was answered 0 and `lamps` in a report after it is not 0;
     **"The behavior lamps are dark."** if `lamps` is 0; **"It is not known whether the behavior lamps are lit."** without a report in the last 5 s.
   - **A person's confirmation then goes by `session_confirm`**, without a `dark` before it: the behavior lamps go dark for a moment and all that it gives comes on.
   - **Two restarts within any 10 minutes are bridged, the third is not (the PI, 2026-12-25).** The tracker keeps the time at which it learned of each restart since a person confirmed; one that nobody saw is found by the `boot_count`, whose
     difference to the confirmation's own upper 32 bits is how often the box has started since, and is counted as of now. Exactly 10 minutes is still within. **A person's confirmation begins the count anew.** The times are in the copy, written before a
     resume is sent; **a tracker that does not find them there, or finds times from the future, does not bridge.** `wl_xgaze.eyebox.Restarts` is the reference and `restarts.json` has its cases. The console says: **"The eye box restarts again and again.
     The eye lamp stays dark until a person looks and confirms the head again. Have the box looked at."** That stays until the session is closed, also when the head has been confirmed.
   - The box has no clock that outlives its restart, so it does not count the 10 minutes. The number that waits tells it how often it has started since a person confirmed, but no limit is drawn from that alone.
6. **A person's new number always goes by `session_confirm`**, whether the box restarted or not, and never by a resume. A `head_fixed` or `no_animal` that is refused with 1 while the tracker holds no session means that one from before is still open, after a night say: the console says "A session from before is still open", and point 9's close
   goes out first. If the report names no session although the tracker has one, the box's note was lost: the session is closed and opened again.
7. **A head said to be free in a session** is `dark`, until answered, then `session_confirm` with `head` 1. **"Free" said again, with that confirmation in force, sends nothing.** If the head is fixed again: `dark`, then `session_confirm` with `head` 2, also when the box
   restarted in between. **The last word counts:** a session opened as fixed, said to be free and then fixed again resumes as fixed, with the last number, since that is the one the box holds. In a session opened as free, "fixed" is refused (6).
8. **What lights is refused by the tracker** when it was sent over 5 s ago (the clock above), of unknown age or from the future, looked at just before EACH try, also the second and third. What puts out is never refused for age.
9. **`session` is a random number, new at each `session_open`**, never 0, also when the same session is opened again. The box cannot check it, and a close that is late is harmless only by it.
   `session_close` 0 is sent only by a program that holds no session itself. **Since a session outlives the box's power, such a program sends it whenever a report names one [ours]:** without it nothing could be opened or set up on that box.
10. **Before anything else a tracker reads a report**, and with `fw` 255.255.255 opens and lights nothing. **A new tracker compares the first `boot_count` with the restarts in the copy (point 5) and concludes nothing else from it.** It holds nothing yet, sends
    no `lamp_alive`, and goes by the report and the copy together. If there is no mark, the copy is under its 60 s, the report names the copy's session, and its `head` is the copy's kind or 0, then `session_resume` is its next request (or `behavior_return`, where point 5 says so), under point 5's rules **[ours: after the
    one report]**, whether the box restarted or not. A box that did not and has that confirmation in force answers 0 and changes nothing; one whose confirmation has ended answers 6. **If the copy or the file names the report's session, with the fact of point 2 and without a mark, it is point 5, also when the confirmation is over its 60 s or gone, as after a restart of the PC: `dark` with 1, then `behavior_return`. In any other case they differ: the confirmation in the copy is erased and `dark` with 0 is sent, the session stays open, and a person confirms again.** Only a mark for a close
    sends `session_close`, and so does point 9, for a session that no copy names.
11. **One program holds the line at a time.** No other one keeps a lamp lit, and `xgaze-box` has no word that lights one.
12. **A session without eyes** (`without_eyes`, Call 40) is to the box always one with `head` 1 and `lamp_mv` 0, whatever a person says of the head, then and later. The tracker compares the report with **what it sent**, 1, and not with what the person said.
    **Such an `open` never fails because of the box** (agreed with wl-xcon, 2026-12-25), also if it is dead, unplugged, silent or answers 8: the tracker's own session is open, and the box has none. Until that session's `close` the tracker then sends the box what darkens (point 4) and
    nothing that lights, also after a `head` or when the box answers again. **The box, holding no session, does not refuse `relay`, `move`, `load_begin` or a setup, so the tracker refuses them itself.**
13. **What the box cannot store it cannot light.** An 8 to `session_open`, `session_confirm`, `head_fixed`, `no_animal` or `session_resume`, or a `boot_count` of 0, has a word of its own, **`box_memory`**, for an `open` with eyes and for `head` in a session (agreed with wl-xcon,
    2026-12-25), and the sentence that staff read: **"The eye box cannot store the confirmation, so the lamps stay dark. Go on without eye tracking, or end the session and restart the box."** It is a settled refusal: nothing is tried again by itself. **A session
    that is open stays open**, dark, with `head` unknown, and its behavior video goes on; it is not taken for one that hangs, nobody but a person closes it, and the warning is said once and then stands in `state`. The box is restarted **after** the
    `session_close`, since it erases nothing while its note names an open session.

**When somebody falls silent:**

| Who falls silent | What the lamps do | After it |
|---|---|---|
| wl-xcon | **They stay lit until the session is closed (the PI, 2026-12-25).** Said in `xgaze-run`'s terminal and in `state` after 10 s | A person closes, or wl-xcon comes back and joins |
| The tracker, or its console thread | Dark within about 65 s. A restart within 60 s takes the session up | The behavior lamps come back by themselves once it runs again; a person confirms for the eye lamp |
| `xgaze-run`, or the whole PC | Dark within about 65 s | The same, if the session is still open |
| The link to the box, in one direction or both | Dark after 60 s, about 65 s at most | The same, once it is back |
| The box itself: a reset, a hang, no power | Dark within 50 ms, by circuit. If only its own program restarted, it is back within 60 s, and it is not the third time in 10 minutes, it takes the session up. After any other restart in an open session, at any time, the behavior lamps come back alone | Else a person confirms again, and always for the eye lamp |

**"Falls silent" is said of our own programs towards the box**, but for the first row: wl-xcon's silence darkens nothing. In the last row the box "takes the session up" by its note: only if a `session_resume` matches it, and the behavior lamps come back only when `behavior_return` asks for them. **So after every silence, ours included;** what must hold is in point 5.

These times are what the rules add up to, not measurements; the 50 ms is a TARGET until the bench has shown it.

## 9. The reference and the golden files

- **`wl_xgaze.eyebox`**: `encode_request`, `encode_reply`, `encode_batch` and `decode`; `pack_record` and `unpack_record`; `read_stream`, which takes a run of bytes apart; and `HeadState`, parts 6 and 7 on a clock it is given,
  with `Memory`, a flash that can be told to fail or to lose power half way; and `Restarts`, the tracker's count (part 8, point 5).
- **A golden case** is `name`, `direction` ("to box" or "from box"), `seq`, `message` and `wire` in hex. In `message`, `kind` and `status` are by name and every other field is the number of
  the tables; an answer has the request's name as its `kind`, an unasked batch has "batch". A frame of a kind not in the table is `kind` "unknown" with its `number` (without bit 7) and, in a request, its
  `payload` in hex. `records` is a list of the 32-bit words. **Confirmations and sessions use all 64 bits**: a JSON reader that makes them floating-point numbers reads them wrong.
- **A case whose name ends in "largest"** holds each field's largest number, whether or not the box would take or say it: the codec carries every number that fits.
- **A bad case** is `name`, `wire` and `error`, a word of part 1's table. Some have two faults, and show the order.
- **A stream** is `name`, `reader` ("box" or "tracker"), `wire` and `found`: for each frame that is taken its `seq` and `message`, for each that is not the fault's word. What has no `0x00` yet at the end is not in it. For the box the number of faults is what `bad_frames` rises by.
- **A trace** is `name`, `released` (null, or the modes and the longest flash), `starts` and `steps`, on a box that never had a note and has started `starts` times before: its first `boot_count` is one more, by a power-on. **The firmware, `eyebox-sim` and the tracker's tests are all
  held to them, and to every part of a step.** Each step has `at` in ms, `do`, and:
  - `then`, what the report says after it: `head`, `session`, `lamp_mv`, `lamps`, `dark_why`, `lamps_why`, `setup_left_s`, `faults` (bits 15 and 16 only), `boot_count`, `reset_cause`, in this order;
  - `out`, **the outputs** after it: the level in mV, the eye lamp driver's supply, the flash's delay and length in µs (0 and 0 without one), steady, the behavior lamps' supply, in this order, the switches as 0 or 1;
  - `notes`, if any was begun in it: one for each, with `out`, **the outputs at the moment before its first byte**, and what it says: `session`, `right` (the kind and the number in force or waiting, or 0 and 0), `behavior` (1 if the behavior lamps may come back), `ended` in its order, `start` (the `boot_count`). Or `zeros`: the notes are made unreadable.
    One that fails or is cut is there as well. The count of the starts is not a note.

  `do` is one of:
  - `ask`: the request `kind` with its fields, and the `status` that is answered. With `cut`, the power goes while the note is written, no status is answered, and `then` is after the box has started again: "before" the first byte, "half" way, or "after" the
    last byte and before a lamp lights; the start after it is a power-on. Its `kind` may be `load_begin`, which has no fields here.
  - `wait`: only the time.
  - `restart`: with `cause`, what the chip's own flags say, by `reset_cause`'s numbers, and `note`, what the box finds: "as it was", "missing", "damaged", "half written", "another version", or "another length" (whole by its check, but its count says more numbers than follow). The marker is the box's own matter: where it is missing after cause 2, `then` says 0. With `count` "lost" the count of the starts cannot be read from here on. With `cut` the power goes
    again while the count is raised ("before", "half" or "after"), and `then` is after the start that follows, a power-on.
  - `flash`: from here on `is` "good", "nearly full" (room for fewer than 64 more, all is written), "full" (neither a note nor the count can be written, the old notes can be made unreadable), "no notes" (the count can be written, but neither a note nor zeros) or "dead" (nothing at all).
- **`restarts.json`:** each case is `name`, `confirm` (what a person confirmed, whose upper 32 bits are the start it was made in) and `reports`: the time in ms, the `boot_count`, and whether a resume may follow.
- **The traces whose names begin with "table"** are part 7's table, one for each cell of it, but for "any other request".

## 10. Changing it

Any change to a size, an offset, a list, a state or a meaning takes a new version, new golden files in a new directory, and both sides' agreement. `version`, `kind`, `seq` and the CRC stay where they are, so that
each side can tell. A box and a tracker of different versions do not hear each other: no lamp is lit. These changes stay in version 1, since no board exists: Task 9's `load_*` payloads,
whatever the PI changes on seeing the lamps' rules as built, and `faults` of 32 bits (2026-12-25; it had 16, all used).

## What the sources left open

**For the PI's review as built, with the lamps' rules (all [dark]).** The numbers are those of the first list, which others name.

| | Left open, or not in agreement | Written here |
|---|---|---|
| 1 | `lamp` 0 and `behavior_lamps` 0 in a session: refused with 1 (Call 4), or always allowed (Call 22) | always allowed; it does not come back without a new confirmation |
| 2 | A second `head_fixed` with a new number while the lamp is lit in a setup: taken (Call 4), or refused (a test's name in Task 6) | taken, and dark at once, until the next `lamp` |
| 7 | `behavior_lamps` 0 in a session: the rulings on the memory name `lamp` 0 only | it ends the confirmation too, or a restart would bring these lamps back |
| 8 | A setup's and "no animal"'s confirmation: the rulings put only a session's numbers into the note | written among the ended ones when given. Since a number is good for one start only, this is a second lock |
| 9 | `dark` and `session_close` are never refused, and their note cannot be written and the old one not be made unreadable | dark, and 8, so that the tracker does not take it as done |
| 3, 4, 5, 6, 10 | **A wrong or old request makes it dark:** a refused `head_fixed`, `no_animal` or `session_confirm` (3); the number that a refused request carried (4); a resume with another level, mode or flash (5); a `session_close` that names a session while none is open (6); `session_confirm` with the number that waits (10) | dark, and the number has ended; unless the refusal is 1 |
| 11 | An animal is in the booth and `dark` is answered 8 | staff take it out as usual, then pull the mains plug of the eye box's supply: it feeds every lamp, and after the start that follows none comes back while the `dark` is on its way |
| 12 | `reset_cause` 3, the held break: a reset without a loss of power, but the chip cannot tell it from one | not bridged, for the eye lamp |

**Gaps that light nothing (all [ours]):** what the box does with empty runs and with kind 0x40; a new `seq` for each try; frames that went the wrong way; that `move` is never repeated; what a new train does to the eyes; a second change of an eye
while one waits, the same one again, and one without a train; the order of the cameras' fault bits; a record that contradicts itself; a flash of 0 µs; status 2 where Call 4's rows do not name it (`eye`, `records`, `relay`, `session_confirm`);
reason 5 for a refusal and for `load_begin`; `pulse` before the first whole one; that a tracker started again asks for one report before its resume, which Call 23 calls its first request, so that the bench
image is never lit; `session_close` 0 for a session that a box still has from before; `faults` bit 16; where the first count of the starts comes from; the marker beside `reset_cause` 2, and when there is none; `dark`'s `silence`; and that the behavior lamps come back after a silence of the cable alone, since the box cannot tell it from one of our program.

## Where the methods come from

For `CLEANROOM.md`, whose lines a person allowed to write there adds. None of it comes from another eye tracker.

| Choice | Source | Read by, when |
|---|---|---|
| CRC-16/IBM-3740 over every body: 0x1021, start 0xFFFF, not reflected, no final XOR, check 0x29B1 | the RevEng catalogue of CRCs, class of 16 bits, reveng.sourceforge.io/crc-catalogue/16.htm, entry `CRC-16/IBM-3740` | the agent that built Task 2, 2026-12-25, after the plan had named it |
| COBS, so that `0x00` ends a frame and stands nowhere else | S. Cheshire and M. Baker, "Consistent Overhead Byte Stuffing", IEEE/ACM Transactions on Networking 7(2), April 1999, the abstract, on the author's own site; no empty group after a full one at the end is ours | the same |
| The frame around them (`version`, `kind`, `seq`), the statuses, the pulse's 32 bits, the head's states and the note | ours | |
| `pulse_mark`, a mark for each eye in the [live sample](live-sample.md) (the plan's Call 15, Task 18a) | ours, agreed with wl-xcon and wl-xsavefile, 2026-12-25 | |
