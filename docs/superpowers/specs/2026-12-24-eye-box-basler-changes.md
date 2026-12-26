# What the Basler cameras and head-free sessions change in the eye box

Status: **approved by the PI as a design, 2026-12-24, and amended to the PI's answers of 2026-12-25** (both: §12; each change is marked with its date). It changes the [eye box design](2026-12-19-eye-box-design.md) ("the design" below);
everything it does not name stands. **Nothing is ordered, and nothing here approves light on an animal.** The cameras are the PI's
**tentative** choice of 2026-12-23. No number here is a measurement of our system.

Marks: **PI** = the PI decided. **MAKER** = Basler's documentation, read 2026-12-23. **COMPUTED** = our arithmetic. **[call]** = an
engineering choice the PI was not asked about. **ASSUMED**, **ESTIMATE** and **UNVERIFIED** as in the design.

## 1. In short

| | The design of 2026-12-19 | Now |
|---|---|---|
| Eye cameras | Blackfly S pair, 500/s, USB over two fiber units in the box | Basler boA1936-400cm pair, **1000/s**, coax to the PC; no fiber unit |
| Their power | 12 V from the box | over the coax, from the capture card |
| What an image carries | the state of its input lines | **a 16-bit frame number and nothing else** |
| So the barcode for the eyes | read by each camera | **read by the box, with every pulse** (§3) |
| A missed trigger | seen by comparing totals | seen by the box **at that pulse**, for each eye (§3) |
| Behavior cameras | four, one divider | **five, two dividers** (§4) |
| Behavior lamps | on for the session | flash or steady; the box sends a flash signal and a mode signal (§5) |
| Eye lamp | 0 to 88 W/m² | **0 to 70, with fine steps at the bottom; dark unless the head is confirmed fixed** (§6) |
| Load on the box | about 49 W | about 46 W (§7) |

## 2. The eye cameras' wiring (replaces the design's §7 camera input and §8's exposure input)

- **Coax replaces both USB fibers.** The PI found its copper through the booth wall acceptable for this camera (2026-12-23, in this
  repository's working notes; to be added to `docs/decisions.md` with the camera, when the choice is final). It runs from the PC to the
  camera and does not pass through the box. This is the one exception to the design's "no copper through the booth wall".
- **Power comes over the coax**, about 7.9 W a camera (MAKER). The camera's own 24 V pin stays unconnected: if both are present the pin
  wins, and changing over restarts the camera (MAKER). So the box cannot switch an eye camera off.
- **Trigger: Line 1, the isolated input**, with its own return wire. It needs more than 2.2 V and more than 5 mA (MAKER), so each eye
  gets a 5 V driver rated for at least 15 mA **[call]**.
- **Exposure out: Line 2, set inverted [call].** It is an open collector with a weak pull-up to 3.3 V, not isolated (MAKER). Set so, its
  transistor conducts during the exposure: the start is the driven, fast edge, and a cut wire or a camera without power reads as "not
  exposing". Edges before the tracker says that the camera is set up are ignored.
- **The box isolates each exposure input [call]**, and gives the camera's side of each isolator its own small isolated 5 V supply, whose
  ground is that camera's signal ground and nothing else. That ground is probably joined to the coax shield and so to the PC (Basler does
  not say: UNVERIFIED). Tied to the box's ground it would close a loop from the PC through the camera to the booth's earth point. This
  replaces the design's §5.2 line that camera outputs need no isolation.
- **For the same reason [call]:** the I/O cable's shield is bonded at the box only and left open at the camera; and each camera's body is
  insulated from the plate. Its heat sinks sit on the camera and touch no metal of the plate, or the pad between them conducts heat
  and not current. The resistance from body to plate and the housing's temperature are measured.
- **One loop stays:** PC, coax, wall panel, the booth's earth point, the rack. It is known, and is part of the noise test at the rig.
- **For wl-xcon:** the wall panel's coax connector must join its shell to the cage, and still pass this link's speed. Connectors rated 12G
  were found, but insulated ones; one that does both is UNVERIFIED.

## 3. Pulses, the barcode, and which image belongs to which pulse

The camera attaches no time, line state or trigger count to an image. Its frame number wraps every 65.5 s at 1000/s. A trigger that
comes too early is ignored without a word, and the frame number then shows no gap (inference from MAKER). The capture card gives the
time at which each image came. So the proof has two sources: the box and the card.

**One record for every pulse [call]**, made in hardware:
- the pulse's number, and the barcode's level at it;
- for each eye, whether the trigger was **sent or held**, **how many** exposures began in its period, and how long after the pulse the first
  one did;
- whether it triggered the face cameras, and the body cameras.

This is about 6 KB/s (COMPUTED: 4 bytes a pulse, and an ESTIMATE of 24 a batch). A batch goes out at least every 10 pulses **[call]**, with its first pulse's number, the box's
boot count, each eye's running total, and a checksum. The box keeps the last seconds, so that a lost batch can be asked for again. If the
link was away for longer, the running totals tell whether anything slipped; if it did, the pairing is unknown until the next start.

**Starting an eye.** The box can hold back each eye's trigger on its own; the other eye, the behavior cameras and the numbering go on.
1. The tracker asks for the hold, sets up and arms the camera, and notes the camera's own counters.
2. It asks for the release at a named pulse.
3. The first exposure must fall on that pulse, and the first image must carry the frame number expected next. If either does not, it holds and
   starts again.

Which frame number a camera gives first is a question to Basler; the bench answers it. This is how XY-117 can be answered for version 2 of
the files; what a pulse number means in the frozen version 1 is still to be agreed with wl-xpreproc.

**A missed trigger while running.** The next image then comes one whole period late by the card's time, while its frame number goes up by
one. That is visible at once, before any record from the box. In general: triggers missed = periods passed, less the step in the frame
number. **How sharp the card's time is, is UNVERIFIED:** the bench measures its spread, and a gap counts only if the images after it stay
late by the same whole period.
- From that image on, the eye's pulse number is **unknown**, and no vergence is sent, until the box's record says which pulse had no
  exposure. Then the numbering moves on.
- **It moves only if the card and the box agree.** If the box says that an exposure was missing and the card saw no gap, the box may
  have missed an edge; if the card saw a gap and the box did not, something false was counted. Either way that eye's pulse numbers are
  unknown, the console says so, and the eye is started again between two trials.
- A count other than 1 at a pulse that was sent, or other than 0 at one that was held, or a delay outside the range measured on the bench, is
  a fault of that pulse, and is written down.
- An image lost after the camera leaves a gap in the frame number, so it is told apart from a missed trigger.

**The check at a stop.** Each eye's trigger is held at a named pulse. From release to hold, **five** numbers must agree: pulses sent to that
eye, exposures the box counted, the camera's own count of triggers, its own count of exposures, and images received with those the frame
number shows as lost. This is done before a session, at its end, and at each long pause; it is not possible while triggers run.
The tracker and its restarter know of a hold and do not take it for a standstill. While the left eye is held, wl-sync gets no exposures,
and the behavior pictures keep only the barcode's time.

**If the check before a session fails for one eye (PI, 2026-12-25: "Retry, then a person decides"),** that eye is started again by itself.
If it fails again, a person may begin with a clear warning, and no vergence is sent.

**While an eye's pulse number is unproved (PI, 2026-12-25: "Yes, and mark it"),** trials go on and are scored on its position. The recording
marks those samples as of uncertain time, and no vergence is sent.

**If the doubt lasts (PI, 2026-12-25: "Finish the trial, then restart"),** the running trial is scored as normal and its samples are marked.
The tracker starts that eye again once the trial is wholly over: the blink wait passed, the trial scored, its reward ordered. The next trial
waits for it. After 3 seconds **[call]** the tracker gives the eye up. **Then: "Pause and call a person" (PI, 2026-12-25).** wl-xcon goes
into its normal pause with a loud warning. A person tries again, ends the session, or lets it go on with that eye's timing marked as
uncertain. This pause has no time limit of its own.

**The barcode is the box's, and is kept as the box's** (agreed with wl-xpreproc, 2026-12-23). It is stored once for each pulse. **It is never
written into both eyes' `barcode` fields**: these stay "unknown", since two copies of one reading would always agree, even when one camera
had slipped. Whether the eyes are together rests on each camera's own exposures. The box also checks that a barcode comes each second, and
says so when it does not: the line rests dark, which looks like a pulled fiber.

**A finer time for the behavior pictures:** the pulse of each is in the record, and wl-sync stamps the left eye's exposure of that pulse. It
holds while the left camera runs, and the offset between the two exposures is measured.

**1000/s has little to spare.** Basler's calculator gave 999/s at 480 rows. The picture is 478 rows or fewer, and the bench must show
the highest rate at which no trigger is ignored before the picture's size is final.

**The exposure to wl-sync** (agreed 2026-12-24): one fiber, the left camera's. The box sends a light pulse of fixed length, 400 to 500 µs,
made in hardware with a short, constant delay that is measured. **The start of the light is the start of an exposure; its length says
nothing.** So the tracker logs the exposure setting and each change of it. The raw signal can be chosen for the bench, if that is cheap.

**What changes elsewhere:** the box's control contract gains the record, the hold and the release. Files version 2 stores the record; the
raw-video record can already say that the lines are unknown.

## 4. The behavior cameras (replaces the design's §9 and the divider in its §7)

- **Five: face left and right, front, body left and right.** The front camera, above the monitor, is new (the PI, as wl-xspectator
  reports; its head tracking design of 2026-12-24). It has its own cable. That cable's length waits for the box's place, which the
  cardboard mock-up fixes.
- **Each gets** a trigger, the barcode, and 12 to 24 V with its own fuse. They take no power over the network cable (MAKER), and draw about
  5.2 W each.
- **Two dividers**, set before a session, always on the same edge as an eye pulse:

  | | At 1000/s | At 500/s | Pictures a second |
  |---|---|---|---|
  | Face and front | every 10th | every 5th | 100 |
  | Body, upright picture | every 10th | every 5th | 100 |
  | Body, full frame | every 20th | every 10th | 50 |

  A body trigger is always also a face trigger.
- **Levels are now known:** the trigger goes to the isolated Line 1, as for the eyes; the barcode to Line 2, which reads high above
  2.0 V, held to 5 V. The design's level selection for each camera is dropped **[call]**: one board, 5 V, five equal outputs.
- **The box does not isolate these outputs any more [call].** The box powers these cameras, so their ground is its ground, and the
  barcode's input is not isolated in the camera. To keep it at that one ground, their network cables must not join the camera's shell to
  the switch's: wl-xspectator's to settle (it checks cables without a shield), as are mounts that insulate each housing. Both are part of
  the noise test.
- **The spare fiber to wl-sync** for a behavior camera's exposure stays an empty position.

## 5. The behavior lamps: WELFARE item 2 (replaces the design's §10, "The behavior lamps")

The lamps themselves, their place and their limits are wl-xspectator's. The PI decided two modes **as a design** on 2026-12-24: flash, the
default, and steady at a lower current. **The limits are in the lamps' own electronics, with no program in the way.** The lamp is not
chosen.

The box gives each lamp two signals. The mode is set before a session and refused during one.

| | Flash line | Mode line |
|---|---|---|
| Dark | low | not active |
| Flash | a pulse with each face trigger, 100 a second | not active |
| Steady | low | active |

- **The flash covers the exposure.** These cameras begin to expose about 81 to 89 µs after their trigger (MAKER). wl-xspectator asks for a
  flash that starts 70 µs after the trigger and lasts 1.05 ms: it then ends at 1120 µs, and a 1 ms exposure at 1089 at the latest
  (COMPUTED). That is 10.5% of the time at 100/s, within the lamp's limit of 15%, and 5% more light than the 4 W/m² of §6.1. Both times are
  settings of the box, held in hardware; the lamp's rise time is unknown, and the bench decides.
- **No single fault may give steady light at the flash current** (wl-xspectator's rule). A cut wire, a short to ground, a box without power
  or one starting up all read as "not steady" **[call]**. With both lines active the lamp gives its low
  steady light and nothing more: wl-xspectator requires that an active mode line selects the low current whatever the flash line does.
- **Outside a session both lines are low** (but under "no animal", 2026-12-25), and after any reset they stay low until the tracker opens the session again.
- **They come on as soon as wl-xcon opens a session, and never before (PI, 2026-12-25: "they can turn on as soon as an xcon session is
  opened"), whatever the head's state (PI, 2026-12-25: "Any open session").** No first trial or further command is needed. With no session
  they light only under "no animal" (§6.3; PI, 2026-12-25: "Yes, same confirmation").
- **The box holds the flash to its length in hardware**, as a first guard. The lamp's own limit on its on-time is the real one.
- **The second way off** stays: the switched supply of each lamp.
- **The gate (PI, 2026-12-25).** This replaces the list of modes for a free head: a free head no longer keeps these lamps dark. But before
  any animal is in the booth in a session with them, the light at the nearest place the eyes can reach is computed from the chosen lamp,
  then measured, and **the PI sees that number**, and the one with the eye lamp at 70 as well, for a head released without a word. Until the
  PI releases them, a setting compiled into the box keeps them dark in every session; no command changes it. Under "no animal" they can be
  lit before that, which is how they are measured. A change of the lamp, its place, its supply or the flash's length closes the gate again.
- **When the control link is silent**, they follow the rule in §6, with a free head too.

## 6. The eye lamp: WELFARE item 2 (changes the design's §10, "The eye lamp")

### 6.1 The ceiling comes down from 88 to 70 W/m²

The levels the PI chose on 2026-12-19 end at 88, which was the whole allowance for one lamp. The behavior lamps now take a share of the
same allowance (COMPUTED, at the animal's eyes; the planning limit is about 90):

| Behavior lamps | They add | With the eye lamp at 70 | With the eye lamp at 88 |
|---|---|---|---|
| flash | 4 | 74 | **92, over** |
| flash, stuck on, held by the lamp | 6 | 76 | **94, over** |
| steady, at the lamp's limit | 16 | 86 | **104, over** |
| steady at the flash current, if the lamp's limit did not work | 40 | **110, over** | **128, over** |

So the eye lamp's sealed current limits are set at 70, and 75, 80, 85 and 88 leave the list. The last row is why the behavior lamps need a limit
of their own. The sums use lamps and distances that are not final, and are worked out again when they are.

### 6.2 Fine steps at the bottom

A simulation of this camera found the fourth reflection too bright at 70 in about a third of scenes, and suggested 4 to 12 W/m². It rests on
assumed brightness, so only the first pictures will tell. In steps of 5 there are two levels in that range. **The levels (PI): 0, 2, 3, 4, 6, 8, 10,
12, 15, 20, then steps of 5 to 70; and setup starts at 2, not at 20.** Lower is less light for the animal.

At 2 of 70 the driver gets about 0.14 V of its 5 V (COMPUTED, if light follows voltage). Whether it is steady there is UNVERIFIED: the bench
measures it. If it is not, a stronger gray filter with a lower ceiling is the way, never a higher current.

### 6.3 Dark unless the head is confirmed fixed

The PI decided, as a design (reported by wl-xspectator): the lamp is off with a free head, and a person confirms "head-fixed" a second time on
screen. **Today's rule does not do this:** the level is set between sessions and stays after one (`docs/contracts/control.md`), so a
lamp could go on shining on an animal whose head was released after its session. So:

- **The box keeps a head state of its own: unknown, free or fixed.** It is unknown at every start of the box. **Only "fixed" allows a level above 0.**
  **One other state allows it: "no animal" (PI, 2026-12-25: "Separate confirmation").** For the light meter, the model eye and focusing, a
  person confirms that no animal is in the booth. It lasts 30 minutes at most, is dark after 60 seconds without contact, and can never be
  used for a session: the box refuses to open one. Everything that ends "fixed" ends it. It is a state of its own with a confirmation of its
  own, never taken for "fixed". The behavior lamps may be lit in it too, under the same limits (PI, 2026-12-25: "Yes, same confirmation").
- "Fixed" is given for one setup, or for one session, by a person's confirmation. The confirmation is a field of its own in the command. No
  program may remember it or fill it in for a later session, and opening the same session again needs a new one.
- **Every close of a session, and every change of the state, makes the lamp dark first.** After a close the state is unknown. So when a head
  is said to be free in an open session, the behavior lamps go off for a moment too, and come back (2026-12-25).
- **Opening a session as head-fixed is the confirmation, and all lamps come on at that moment (PI, 2026-12-25: "At opening"; "No, the form's
  choice is enough").** There is no second question at the opening, and the PI knew the risk: one wrong click can light the eye lamp on a
  free head. This replaces the second confirmation above, for an opening only. Those for setup, for an empty booth and after 60 seconds of
  silence stay. With a free head only the behavior lamps come on (§5, once released), and anything but exactly "fixed" counts as free. Staff
  open only after the head is fixed. The choice has no default, is never remembered, and is sent at once. An opening that is refused leaves
  the lamps dark. A head fixed later, in a session opened with a free head, needs a close and a new opening.
- **The console shows, as long as it is so, that the eye lamp is on and that the session is head-fixed,** so that a wrong choice is seen
  (2026-12-25).
- The eye lamp opens at the level set in setup since the last close, else at the same animal's last level that day, else at 2 **[call]**. A
  level set under "no animal" never counts.
- A setup that is not followed by a session ends too: after 30 minutes without one the lamp goes dark and asks again **(PI, §12)**.

**When the tracker and the box disagree, or do not hear each other:**
- After a restart of the tracker in the middle of a session, the new tracker takes the session up only if it knows the session and its
  confirmation, which the restarter keeps for that session alone. **If it does not, it sends 0 at once.** The box does the same if the
  session named is not the one it has.
- After a restart of the box, the lamp is dark until the tracker opens the same session again, with the same confirmation, if that is still
  valid by the next rule and the programs below are alive (2026-12-25). **Amended 2026-12-25 (PI: "Back on by itself, with memory"): the box itself must agree.** It
  keeps a permanent note of the session and of what was last confirmed in it, and lights only if that still holds: the same session, the same confirmation, the same
  level, within 60 seconds of its start. A head said to be free, a close, going dark or 60 seconds of silence end that in the note before they are answered. A note that
  is missing, damaged, half written or of another version lights nothing. A lamp lights only after its note has been written and read back. So a
  tracker or a restarter that forgets wrongly cannot light the eye lamp on a head that was said to be free, once the box has answered that and as long as its note can be read. **Amended again the same day (PI: "Only after a restart"; "After 3 in 10 minutes").**
  This holds only for a restart of the box's own program. After a loss of power, or for a cause that the box cannot tell, it ends the confirmation itself, and the lamps stay dark until a
  person confirms again; the session stays open. And two restarts within 10 minutes are bridged, the third is not: the lamps stay dark with a warning until a person confirms, which begins the count anew.
  **Amended a third time that day (PI: "Behavior lamps come back alone").** "In an open session the behavior lamps come back by themselves after a power cut, and only the eye lamp waits for a person. The behavior video then has only a short dark gap, but lamps light up without anyone having looked." The box lights nothing by itself: a
  tracker that holds this very session open asks for it. The behavior lamps then have the mode that the session was opened with, if it is
  released, and a person's 0 stays 0. No head is confirmed by it, and the eye lamp stays dark until a person confirms.
  **Amended a fourth time that day (PI: "Come back at any time"; "Come back in these cases too").** "As long as the session is open, the behavior lamps come back by themselves, even after an hour without power." "The behavior lamps come back by themselves after every restart in an open session. Only the eye lamp waits for a person." So for these lamps neither the time without power, nor the cause, nor the number of restarts counts, only that the box's note is whole and names this session, and that nobody had put them out.
  **Amended a fifth time that day (PI: "Behavior lamps come back too").** "When the PC program is running again and the session is still open, the behavior lamps come on by themselves. Only the eye lamp waits for a person." It was asked of our PC program itself being away for 60 seconds or more. The box cannot tell that from a cable that was cut, so the rule is one for every silence; asked of the cable alone, the PI said "Yes, the same rule", and of sessions that nobody closed, "Yes, no limit".
- **After 60 seconds of silence all lamps are dark, and no program can light the eye lamp again.** (PI, §12; the behavior lamps by the amendment above.) The time counts at both ends. If the
  box has had no valid message for 60 seconds, its state becomes unknown and all lamps go dark. If the tracker has had no valid answer
  for 60 seconds, it and its restarter throw the confirmation away; a restarter that cannot tell how long it was does so too. So a box that
  was without power for ten minutes does not light the eye lamp when the power returns; the behavior lamps come back when the tracker asks for them (amended 2026-12-25, above).
- **After that a person confirms again for the eye lamp, for the session that is open.** Only then does the box take that session's own level again, never
  another. This is the one lamp command allowed during a session.
- An ordinary restart of the tracker does not reach 60 seconds: by the restarter's settings, three failed ones in a row take about 42 (COMPUTED).
  This replaces the design's "keeps the lamps as they are" without end.
- **A close must reach the box**, also when no tracker runs. The box answers it. Without that answer the console says: "The lamps may still
  be on." It names its session, so that one that is late never closes the next (2026-12-25).

**Added 2026-12-25 (PI: "Yes, add them").** The lamps stay on only while the box keeps getting the sign that the session's and the control
programs are alive. No other message counts, so this replaces "no valid message" above. Without the sign they are dark in about 65 seconds:
5 until a hung program is noticed, and the 60. A close whose answer does not come is sent again until it is answered. The programs watched
are the tracker's part that takes commands and `xgaze-run`, which starts and watches it; **wl-xcon is not watched** ("What remains", below).

**A wrong control voltage only warns (PI, 2026-12-25: "Warn only").** If the level read back is not the level set, the box warns, the
console shows it, and the lamp stays as it is. The ways off below, for resets and hangs, are another matter and stay.

**Two ways off.** The eye lamp's driver gets its supply through a switch of its own, open unless the state is "fixed" (or "no animal", 2026-12-25) and the level is above
0. And any reset forces the level's output to 0 in hardware, not only by program. So one stuck part does not light the lamp.

**What remains:** no device notices a head released in the middle of a head-fixed session: then the eye lamp and the behavior lamps both
stay on. And if wl-xcon is gone while the tracker and the box go on, the session stays open and the lamps stay on, until a person closes it.
Nor does any device notice a session opened as head-fixed by mistake (accepted by the PI, 2026-12-25).
**The PI confirmed that the lamps stay on without wl-xcon, 2026-12-25: "Stay on until closed".** The lamps are not darkened when wl-xcon
stops; the tracker's side says plainly that nobody is asking and the lamps are on.

### 6.4 The eye cameras in the dark

In a head-free session the eye cameras run and their pictures are not saved, so that wl-sync still gets the left eye's exposures. The tracker
needs a kind of session for it: no search for eyes, no "lost" samples, no "lamp looks dim". What wl-xcon is sent in such a session is to be
agreed with it.

## 7. Power (replaces the design's §5.3 budget)

| Load, while recording | Count | Each, W | Total, W | Basis |
|---|---|---|---|---|
| Eye cameras | 2 | 0 | 0 | over the coax |
| Behavior cameras | 5 | 5.2 | 26.0 | MAKER |
| Eye lamp's driver, at full current | 1 | 4.6 | 4.6 | ESTIMATE, as before |
| Behavior lamps | 2 | 6.6 | 13.2 | the old lamp's figure, UNVERIFIED: the new lamp is not chosen |
| Board, with more outputs | 1 | 2.5 | 2.5 | ESTIMATE |
| Motors | | 0 | 0 | no power while recording |
| **Total** | | | **46.3** | COMPUTED |

- The supply stays at about 100 W, a bought, certified brick.
- The two eye cameras' 15.8 W now come from the PC's supply through the capture card. **The PC's supply is thus part of the noise near the
  animal**, and the noise test at the rig includes it.
- The cameras get warm: at their hottest state they stop taking pictures (MAKER). Each needs its heat sinks, mounted as §2 says, without a
  fan.

## 8. The booth's crossings (replaces the design's §14 table)

| Crossing | What | Before |
|---|---|---|
| Left and right eye camera | two coax cables, through bonded connectors in the wall panel | two fiber pairs |
| Exposure out, barcode in | two ST fibers | the same |
| Control, both ways | two ST fibers | the same |

The behavior cameras' network fiber is wl-xspectator's.

## 9. The plate's connector (changes the design's §12)

Through the keyed connector, for each eye camera: trigger and its return, exposure and its ground. No supply and no barcode. The coax
goes straight to each camera, as the USB cables did. The isolated 5 V that lights each exposure isolator stays inside the box. The LED's pair, the motors, the setup number and the loop stay.

## 10. What must be shown on the bench

1. The highest rate at the final picture size at which no trigger is ignored, for an hour.
2. Both exposures begin within 5 µs of each other (TARGET), on a scope and with one flash seen by both.
3. Three faults made on purpose, for one eye: a trigger left out, an exposure edge hidden from the box, and an image lost on the link. Each is
   named rightly, and no image gets a wrong pulse number.
4. Fifty starts of one eye while the other runs: the first image is the released pulse's each time.
5. One hour at 1000/s with everything running: wl-sync's edges against the box's count of left exposures, one to one.
6. The eye lamp at each level from 2 W/m² up: steady, and the same after a restart.
7. **Dark in every case it must be:** no state, a free head (the eye lamp; changed 2026-12-25), no confirmation, after a close, after
   60 seconds of silence, another session's
   name, a restart of the box, of the tracker and of both, the box without power for any time (2026-12-25), its third restart in 10 minutes, a level output stuck high, and the control fiber pulled.
8. The behavior lamps: every single fault on the two lines, in both modes.
9. The noise near the animal: with the coax connected and not, and with the lamps flashing 100 times a second and not.
10. **The behavior lamps' light at the nearest place the eyes can reach**, computed and then measured, seen by the PI before they are lit in
    any session (added 2026-12-25; §5, the gate).

## 11. What it asks of others

- **wl-xcon:** the head's state with its second confirmation, before setup turns on the lamp; the form's choice of head-fixed or head-free
  without a default and never remembered, and the session named in every command (2026-12-25); a close that reaches the box, or a clear
  warning; what it wants to be sent in a head-free session; bonded coax connectors in the wall panel.
- **wl-xspectator:** the lamps' connector and the levels of the flash and mode lines, safe when both are active; the light at the nearest place the
  eyes can reach; network cables that do not join the grounds.
- **wl-xpreproc:** the pulse records as a source for version 2 of the files.
- **wl-sync:** nothing new.

## 12. What the PI decided, 2026-12-24

Asked in a dialog, as a design. The first three are welfare item 2.

| Question | His choice |
|---|---|
| The eye lamp's ceiling (§6.1) | "Yes, 70 at most" |
| The low levels (§6.2) | "Start at 2, fine steps" |
| When the lamps turn off by themselves (§6.3) | "60 seconds and 30 minutes" |
| The document as a whole | "Approve the design" |

**Answered 2026-12-25, by dialog,** on questions from the [plan](../plans/2026-12-25-eye-box.md). The first four are welfare item 2.

| Question | The PI's choice |
|---|---|
| The eye lamp with no animal there (§6.3) | "Separate confirmation" |
| The behavior lamps before a session (§5) | "they can turn on as soon as an xcon session is opened" |
| A wrong control voltage on the eye lamp (§6.3) | "Warn only" |
| Dark also when a program hangs or a close is lost (§6.3) | "Yes, add them" |
| The count check fails for one eye (§3) | "Retry, then a person decides" |
| Scoring trials while a pulse number is unproved (§3) | "Yes, and mark it" |
| The behavior lamps and the head (§5; welfare item 2) | "Any open session", after the light at the nearest reachable place was brought to the PI |
| wl-xcon stops during a session (§6.3; welfare item 2) | "Stay on until closed" |
| The behavior lamps in an empty booth (§6.3; welfare item 2) | "Yes, same confirmation" |
| The box itself restarts in a session (§6.3; welfare item 2) | "Back on by itself, with memory", between that, "a person confirms" and "keep the current plan" |
| The same after a real power cut (§6.3; welfare item 2) | "Only after a restart" |
| The behavior lamps after a real power cut (§6.3; welfare item 2) | "Behavior lamps come back alone" |
| The same after a longer one (§6.3; welfare item 2) | "Come back at any time" |
| The same at the third restart, for an unclear cause, or when the PC forced it (§6.3; welfare item 2) | "Come back in these cases too" |
| The behavior lamps after our PC program was itself away for 60 seconds or more (§6.3; welfare item 2) | "Behavior lamps come back too" |
| A box that restarts again and again (§6.3; welfare item 2) | "After 3 in 10 minutes" |
| A pulse number in doubt for long (§3) | "Finish the trial, then restart" |
| An eye cannot be started again in mid-session (§3; welfare item 1) | "Pause and call a person" |
| When the eye lamp comes on (§6.3; welfare item 2) | "At opening" |
| A second question about the head at the opening (§6.3; welfare item 2) | "No, the form's choice is enough" |

**Seen again as built, before any animal:** all lamps, the flash and mode lines, the head-free rule, and the measured light, at the nearest
reachable place too.

The [build plan](../plans/2026-12-19-eye-box.md) was approved for the older design. Its tasks on the pulses, the lamp rule, the tracker's side
and the board are rewritten to this document before they start. `docs/contracts/control.md` changes with §6.3, in the code's own commit.
