# What the Basler cameras and head-free sessions change in the eye box

Status: **DRAFT, 2026-12-24, not approved.** It changes the [eye box design](2026-12-19-eye-box-design.md) ("the design" below);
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
| Eye lamp | 0 to 88 W/m² | **0 to 70, with fine steps at the bottom; dark in head-free sessions** (§6) |
| Load on the box | about 49 W | about 47 W (§7) |

## 2. The eye cameras' wiring (replaces the design's §7 camera input and §8's exposure input)

- **Coax replaces both USB fibers.** The PI accepted its copper through the booth wall (2026-12-23). It runs from the PC to the camera
  and does not pass through the box. This is the one exception to the design's "no copper through the booth wall".
- **Power comes over the coax**, 7.9 W a camera (MAKER). The camera's own 24 V pin stays unconnected: if both are present the pin wins,
  and changing over restarts the camera (MAKER). So the box cannot switch an eye camera off.
- **Trigger: Line 1, the isolated input**, with its own return wire. It needs more than 2.2 V and more than 5 mA (MAKER), so each eye
  gets a 5 V driver rated for at least 15 mA **[call]**.
- **Exposure out: Line 2**, an open collector with a weak pull-up to 3.3 V, not isolated (MAKER). Its transistor is off during the
  exposure, so it is set inverted or the box reads it the other way round; the bench decides which.
- **The box isolates each exposure input [call].** The camera's signal ground is probably joined to the coax shield and so to the PC
  (Basler does not say: UNVERIFIED). Tied to the box's ground it would close a loop from the PC through the camera to the
  booth's earth point. This replaces the design's §5.2 line that camera outputs need no isolation.
- **The bodies of the cameras sit on insulating mounts [call]**, for the same reason: the plate is earthed through the box's bundle.
- **For wl-xcon:** the wall panel's coax connector must join its shell to the cage, and still pass this link's speed. Connectors rated 12G
  were found, but insulated ones; one that does both is UNVERIFIED.

## 3. Pulses, the barcode, and which image belongs to which pulse

The camera attaches no time, line state or trigger count to an image. Its frame number wraps every 65.5 s at 1000/s. A trigger that
comes too early is ignored without a word, and the frame number then shows no gap (inference from MAKER). So the proof moves to the box.

**One record for every pulse [call].** Made in hardware, all read against the same pulse:
- the pulse's number;
- the barcode's level;
- for each eye, whether an exposure began before the next pulse;
- whether it triggered the face cameras, and the body cameras.

At 1000 pulses a second this is about 1 KB/s packed (COMPUTED: 1 byte of flags a pulse), sent in small batches over the control fiber.
Every batch carries its first pulse's number and a checksum, and the box keeps the last few seconds so that a lost batch can be asked
for again.

**What it gives:**
- **A missed trigger is known at its pulse, for the eye that missed it.** The tracker moves that eye's numbering on by one. Until the
  record has arrived, the affected images cannot be paired for certain, so the tracker says so and does not send a vergence from them.
- **The two eyes are lined up from the first image.** After a restart the cameras are armed while pulses run. The box sees no exposure
  from a camera that is not armed, so the first exposure after such a silence is that camera's first image. This answers XY-117.
- **The barcode's time for each pulse**, and so for each eye image. The box also checks that a barcode comes each second, and says so
  when it does not: the line rests dark, which looks like a pulled fiber.
- **A finer time for the behavior pictures:** the pulse of each one is known, and wl-sync stamps the left eye's exposure of that pulse.

**A second proof, from the cameras themselves.** At each pause the tracker compares four numbers for each eye: pulses sent, the
camera's own count of triggers, its own count of exposures, and images received. All four must agree.

**1000/s has little to spare.** Basler's calculator gave 999/s at 480 rows. The picture is 478 rows or fewer, and the bench must show
the highest rate at which no trigger is ignored before the picture's size is final.

**The exposure to wl-sync** (agreed 2026-12-24): one fiber, the left camera's. The box sends a pulse of fixed length, 400 to 500 µs, from
the start of each exposure, made in hardware with a short, constant delay that is measured. Light means exposing. The end of the
exposure is not on that record, so the tracker logs the exposure setting and each change of it.

**What changes elsewhere:** the box's control contract gains the record, and the tracker takes the barcode from it and not from the
image. Files version 2 needs both; the raw-video record can already say that the lines are unknown.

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
- **Levels are now known:** the trigger goes to the isolated Line 1, as for the eyes; the barcode to Line 2 or 3, which reads high above
  2.0 V, held to 5 V. The design's level selection for each camera is dropped **[call]**: one board, 5 V, five equal outputs.
- **The spare fiber to wl-sync** for a behavior camera's exposure stays an empty position.

## 5. The behavior lamps: WELFARE item 2 (replaces the design's §10, "The behavior lamps")

The lamps themselves, their place and their limits are wl-xspectator's. The PI decided two modes **as a design** on 2026-12-24: flash, the
default, and steady at a lower current. **The limits are in the lamps' own electronics, with no program in the way.** The lamp is not
chosen.

The box gives each lamp two signals:
- **flash:** a pulse with each face trigger, 100 a second;
- **mode:** flash or steady, set before a session and refused during one.

- **The mode signal alone must not be able to do harm.** Steady needs an active signal. A cut wire, a short, a box without power or a
  box starting up all read as "not steady" **[call]**.
- **Outside a session both are off**, and after any reset they stay off until the tracker opens the session again.
- **The box holds the flash signal to its length in hardware**, as a first guard. The lamp's own limit on its on-time is the real one.
- The second way off, the switched supply of each lamp, stays.

## 6. The eye lamp: WELFARE item 2 (changes the design's §10, "The eye lamp")

**The ceiling must come down from 88 to 70 W/m².** The levels the PI chose on 2026-12-19 end at 88, which was the whole allowance for
one lamp. The behavior lamps now take a share of the same allowance (COMPUTED, at the animal's eyes; the planning limit is about 90):

| Behavior lamps | They add | With the eye lamp at 70 | With the eye lamp at 88 |
|---|---|---|---|
| flash | 4 | 74 | **92, over** |
| flash, stuck on | 6 | 76 | **94, over** |
| steady | 16 | 86 | **104, over** |

So the sealed current limits are set at 70, and 75, 80, 85 and 88 leave the list. The sums use lamps and distances that are not final,
and are worked out again when they are.

**The bottom needs fine steps.** A simulation of this camera found the fourth reflection too bright at 70 in about a third of scenes, and
suggested 4 to 12 W/m². It rests on assumed brightness, so only the first pictures will tell. In steps of 5 there are two levels in that
range. **Proposed: 0, 2, 3, 4, 6, 8, 10, 12, 15, 20, and then steps of 5 to 70, starting at 2.** Starting lower and going lower is less
light for the animal.

- At 2 of 70 the driver gets about 0.14 V of its 5 V (COMPUTED, if light follows voltage). Whether it is steady there is
  UNVERIFIED: the bench measures it. If it is not, a stronger gray filter with a lower ceiling is the way, never a higher current.

**Dark in head-free sessions (the PI, as a design, reported by wl-xspectator).**
- wl-xcon declares each session head-fixed or head-free when it opens it. **A person confirms "head-fixed" a second time on screen**
  before the lamp can light. No declaration, an unknown one, or one without its confirmation means dark.
- The tracker passes this to the box in the command that opens the session. **The box itself then refuses every level but 0**, so the rule
  holds at both ends **[call]**.
- It holds for the whole session. After a restart of the tracker or the box, the session is opened again with the same
  declaration. If that is not known, the lamp stays dark.
- Changing to head-fixed means closing the session and opening a new one.
- What remains: nothing notices a head released in the middle of a head-fixed session.

**The eye cameras run in the dark in such a session**, and their pictures are not saved, so that wl-sync still gets the left eye's
exposures. The tracker needs a kind of session for it: no search for eyes, no "lost" samples, no "lamp looks dim". What wl-xcon is sent
in such a session is to be agreed with it.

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
- The cameras get warm: at their hottest state they stop taking pictures (MAKER). Each needs its heat sinks on the plate, without a fan.

## 8. The booth's crossings (replaces the design's §14 table)

| Crossing | What | Before |
|---|---|---|
| Left and right eye camera | two coax cables, through bonded connectors in the wall panel | two fiber pairs |
| Exposure out, barcode in | two ST fibers | the same |
| Control, both ways | two ST fibers | the same |

The behavior cameras' network fiber is wl-xspectator's.

## 9. The plate's connector (changes the design's §12)

Through the keyed connector, for each eye camera: trigger and its return, exposure and its ground. No supply and no barcode. The coax
goes straight to each camera, as the USB cables did. The LED's pair, the motors, the setup number and the loop stay.

## 10. What must be shown on the bench

1. The highest rate at the final picture size at which no trigger is ignored, for an hour.
2. Both exposures begin within 5 µs of each other (TARGET), on a scope and with one flash seen by both.
3. A trigger left out on purpose, for one eye: the box names the pulse, and the images on both sides of it are paired rightly.
4. One hour at 1000/s with everything running: wl-sync's edges against the box's count of left exposures, one to one.
5. The lamp at each level from 2 W/m² up: steady, and the same after a restart.
6. Dark in every head-free case: no declaration, a broken one, no confirmation, a restart of the box, of the tracker, of both.
7. The noise near the animal with the coax connected and not.

## 11. What it asks of others

- **wl-xcon:** the declaration and its second confirmation in the command that opens a session; what it wants to be sent in a head-free one;
  bonded coax connectors in the wall panel.
- **wl-xspectator:** the lamps' connector and the levels of the flash and mode signals; each lamp's distance from the nearest place the eyes
  can reach.
- **wl-xpreproc:** the pulse records as a source for version 2 of the files.
- **wl-sync:** nothing new.

## 12. For the PI

1. The eye lamp's ceiling at 70 W/m², and the finer steps at the bottom (§6). Welfare item 2.
2. This document as a whole.

**Seen again as built, before any animal:** both lamps, the flash and mode signals, and the head-free rule.

The [build plan](../plans/2026-12-19-eye-box.md) was approved for the older design. Its tasks on the pulses, the lamp rule, the tracker's side
and the board change with this document and are rewritten once it is approved.
