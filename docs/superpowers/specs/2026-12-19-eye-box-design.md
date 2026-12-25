# The eye box: design

**Status: written 2026-12-19 for the PI's review. Nothing is ordered, and no code changes.** It writes up the decisions the PI made about the eye box on 2026-12-19, and the earlier ones it rests on (2026-12-14, and earlier the same day). It replaces §3.3 of the [2026-12-12 design](2026-12-12-wl-xeyes-design.md) once approved. That design is not edited here; §15 lists the amendments it needs.

**Revised the same day** with the PI's answers on a box restart mid-session, the mains entry and the eye lamp driver's place, quoted where they apply, and with engineering calls made in the review of the first draft: earthing, one box per rig, the setup number per position, the USB 3 cables, the behavior-camera outputs and the motor relay.

**Labels.** **PI, date** = the PI decided. **[call]** = an engineering choice made without asking the PI: in the design discussion, as its notes mark it, or in the review of this document's first draft. **[call, this document]** = a choice made while writing this document; the PI was not asked, and a builder may revisit it with a reason. TARGET = what we aim for, not measured. ARITH = calculated here. ESTIMATE = judgment. INFERENCE = a reasoned step. MAKER = a maker's own page or data sheet. SECONDARY = a copy or excerpt of a maker's page, not the page itself. UNVERIFIED = not confirmed. **No timing or noise figure of this box has been measured.** Every timing figure below is a maker's, and says so.

**Sources, short names.**
- *Notes*: the design discussion with the PI, 2026-12-19 (wl-xcon's working notes, not public).
- *Power research*: the power figures gathered for it, pages accessed 2026-12-20 (wl-xcon's working notes).
- *Fiber brief*: the Blackfly S over fiber study and the PI's choice, 2026-12-19 (wl-xcon's working notes).
- *Booth survey*: the survey of every booth-wall crossing on fiber, 2026-12-14, corrected 2026-12-16 (wl-xcon's working notes).
- *Camera survey*: the behavior-camera survey, 2026-12-13 (wl-xcon's working notes).
- *Design*: this repository's [2026-12-12 design](2026-12-12-wl-xeyes-design.md). *Motors*: [the motors study](../../research/2026-12-12-motors.md).
- *xcamacq*: wl-xcamacq's design, `docs/superpowers/specs/2026-12-16-wl-xcamacq-design.md`, approved by the PI 2026-12-19.
- *S0*: wl-xcon's `docs/superpowers/specs/2026-08-31-S0-hosts-and-hardware-design.md`. *Hub*: wl-xhub's design, `docs/superpowers/specs/2026-12-19-wl-xhub-design.md`.
- *wl-sync 2026-12-19*: wl-sync's answer on the exposure and barcode fibers, relayed in wl-xcon's open-threads list.

## 1. What it is, and why

The eye box is one shielded metal box inside the recording booth, one per rig ([call]: one plate serves both positions, so one box serves it). It:
1. makes the pulse that starts both eye cameras, and every 5th (at 500/s) or 10th (at 1000/s) pulse for the four behavior cameras;
2. powers both eye cameras, their two fiber extenders, the four behavior cameras, both lamp sets and the motors;
3. sets the eye lamp's level once at setup, and switches the behavior lamps on for the session;
4. cuts the motors' power while recording;
5. passes the left eye camera's exposure to the sync box, and brings the sync box's barcode to all six cameras;
6. counts both eye cameras' exposures against its pulses and reports any difference;
7. reads the setup number of the position the camera plate sits in;
8. talks to the tracker PC over its own fiber pair, which can also reset it and load new firmware.

**Why it exists.** One pulse starting both eye cameras is what keeps vergence honest (Design §2). wl-sync makes no trigger, so the box does. Since 2026-12-14 the box is also the camera hub (PI, 2026-12-14): the behavior cameras' fiber carries no power, so something inside the booth must power and trigger them.

**Why it is in the booth.** Only all-dielectric fiber crosses the booth wall (Booth survey §2.4; PI 2026-12-14). Outside, in the rack, every camera's trigger, barcode and power would need its own crossing, and power cannot cross on fiber (PI 2026-12-14). Inside, six fiber crossings, eight fibers in all, serve everything (§14).

## 2. Goals, non-goals, anti-goals

**Goals**
- Both eye cameras start from one pulse. TARGET: both exposures start within 5 µs (Design §1), proved on a scope, then by one flash seen by both.
- The behavior cameras' pulse comes from the same pulse train, in hardware, and keeps running through a tracker restart (PI; xcamacq §3.3).
- Clean power for 8 h sessions from booth mains, through a bought, certified supply, with no battery to change.
- The box adds as little noise near the animal, the headstage and the microphones as a mains-fed device can: one shielded, earthed enclosure, short shielded cables, fiber out.
- Every fault leaves the box in its safe state: lamps dark, motors unpowered and braked.
- A box restart mid-session is handled as a tracker restart is (PI, 2026-12-19; §6).

**Non-goals**
- It does not time anything on the lab clock. The sync box records the exposure edges; the box's own counts only check that no pulse went missing.
- It does not choose or limit the lamps' brightness. The caps are sealed hardware (Design §3.2; xcamacq §3.2). The box can only ask for less.
- No link from the box to the behavior-camera PC (xcamacq §3.3, [call] there).
- It does not shield the rest of the booth. The speaker and monitor decision is recorded in §13.3 for the rig spec.

**Anti-goals**
- No path by which the box, its firmware or the PC raises a lamp past its sealed cap.
- No motor power while recording.
- No copper through the booth wall, and no power over fiber.
- No mains wiring in anything the lab builds: only low-voltage DC enters the eye box (PI, 2026-12-19; §5.1).
- No fan [call, this document]: a fan makes sound the booth microphones record. The builder checks the temperature rise of the closed box instead (§16).

## 3. Constraints

- **Cameras.** The eye cameras are a Teledyne Blackfly S pair, BFS-U3-04S2M, at 500/s (PI, 2026-12-19). Each reaches the tracker PC through its own Newnex FireNEX-5000H+ USB 3 fiber extender. The booth unit runs on the box's 12-24 V, and the camera runs on 12 V GPIO power (PI, 2026-12-19, Fiber brief).
- **Behavior cameras** follow the eye camera's maker (PI; xcamacq §3.1). With the eye camera now Teledyne's, that camera is not yet chosen. xcamacq §3.1's table has no Teledyne row. The box's outputs for them are built once it is chosen.
- **The booth wall.** Only dielectric fiber crosses it: no armored fiber, no hybrid cables (Booth survey §2.4). Power never goes over fiber (PI, 2026-12-14). The booth has mains inside, its isolation and filtering unknown (Booth survey, PI's ruling 2026-12-14).
- **Mains.** Mains enters only a bought, certified supply; nothing the lab builds carries it (PI, 2026-12-19, "Certified supply, DC into box").
- **Exposure and barcode fibers** use the coding wl-sync set (wl-sync 2026-12-19; §8).
- **Welfare.** The box carries the hardware of two of the four welfare items (Design §7): **item 2, the lamp**, now with both lamp sets and one shared IR budget (PI, 2026-12-19, answer to xcamacq §13), and **item 4, the motors near the face**. **This document changes no welfare code and no item's rules.** It says only where those items' hardware lives (§9, §10). Firmware that sets the lamp or the motor relay is welfare code under the same items: it stays in a small module of its own and is reviewed by the PI before any animal.
- **The IR budget.** Changing a lamp's power source after the budget measurement means measuring again, since the power path is part of what was measured (Booth survey §3.10, INFERENCE). This binds the supply fallback in §5.3.
- **The repository's rules.** No timing claim without a measurement; every outside fact cited or UNVERIFIED; the clean room (CLAUDE.md).

## 4. Approaches, and the choices

| # | Question | Chosen | Weighed against | Reason | Who |
|---|---|---|---|---|---|
| 1 | Where the box sits | **The whole box in the booth**, next to the cameras, reached from outside by a control fiber that also resets it and updates its firmware | Outside, in the rack (the Booth survey §3.5 suggested it) | In the booth, six fiber crossings serve all six cameras. The PI asked whether a microcontroller near the animal is a real concern. Answer: minor. The cameras and the two fiber extenders dominate, and the sensor hub, the Juicer and the Shook already have microcontrollers inside | PI, 2026-12-19 |
| 2 | Power | **Clean mains through a bought, certified medical-grade power brick** (100-240 V; the rigs run on 230 V in Belgium) in its own small metal shield on the booth wall. Only low-voltage DC enters the eye box, through a filtered feed-through. The board takes plain DC, so the supply can be swapped | An NP-F battery bank (two packs in series), first kept as the fallback; then a supply inside the eye box | After the camera-hub load was added (#7), the box draws about 40-55 W. 8 h of that is about 10 NP-F970 packs (ARITH, §5.3), so a battery is no longer realistic. The PI's answer, "Certified supply, DC into box", moved the supply out of the box: no mains wiring goes in anything the lab builds, so the box needs no approval of its own. The noise fallback is a quieter linear supply, which under that rule is also a bought, certified unit (INFERENCE) | PI, 2026-12-19 (both); the fallback changed after the correction in #7 |
| 3 | Enclosure | **One shielded metal box**: board and both fiber extenders inside (the supply has moved out, #2), bonded to the booth's one earth point; a filtered DC feed-through (a filtered mains inlet until #2); fibers through small metal tubes; short shielded cables to cameras, lamps and motors, shields bonded at the box. The cameras stay outside it, in their own metal housings | No alternative recorded in the notes | One enclosure and one bond point keep the box's noise contained | PI, 2026-12-19 |
| 4 | Shielding beyond the box | **Speakers now, monitor ready** (§13.3) | Enclosing the monitor now | The PI asked whether the monitor and speakers could be enclosed without affecting what the animal sees and hears. Speakers cost nothing visible; the monitor's cover is fitted only if a test shows it is needed | PI, 2026-12-19 |
| 5 | Control link | **Its own ST fiber pair** to a USB-UART adapter at the tracker PC, independent of the camera links | A USB device on a spare port of a FireNEX booth unit, riding a camera's link | Independent of the camera links: a camera-link fault leaves the box reachable. Whether a slow USB device may share a FireNEX with a SuperSpeed camera is not stated by Newnex (UNVERIFIED, Power research) | PI, 2026-12-19 |
| 6 | Microcontroller | **RP2350**, as in the sensor hub | — | PIO state machines make the pulses and count exposures in hardware; one toolchain and shared PIO code with the hub (Hub §7) | [call] |
| 7 | Camera hub | The box also powers the four behavior cameras and switches both lamp sets | — | The behavior cameras' fiber carries no power (xcamacq §3.1). Told to the PI on 2026-12-19 as a correction to the first power estimate | PI, 2026-12-14 |
| 8 | Eye lamp level | The LEDD1B's MOD input, 0-5 V, under the two sealed limits; 0 V or nothing connected means dark. The PI's level steps and toggles apply | — | Already Design §3.3 item 6; welfare item 2 | Design §3.3; the steps PI, 2026-12-19 (XY-085) |
| 9 | Motor brakes | **Power-off (fail-safe) brakes**: cutting the relay while recording locks the slides | Brakes held by power (about 8.4 W for one example stage, Power research) | Fail safe, and no hold power | [call] |
| 10 | Mounting | **On the booth frame, low, away from the head.** One shielded cable bundle runs to the camera plate through **one keyed connector**, which also carries the plate's setup number | — | Keeps the box away from the head; one connector to plug when the plate moves | PI, 2026-12-19 |
| 11 | A box restart mid-session | **"Same as tracker restart"**: the tracker re-sends the session's lamp level (never above it, under the sealed cap) and restarts the pulses by itself. The gap is recorded and warned on the console. Motor power stays off for the rest of the session | — | Welfare items 2 and 4 (§6) | PI, 2026-12-19 |
| 12 | Where the eye lamp's driver sits | **"Yes, in the eye box"**: the LEDD1B and the second sealed current limit in the box under a sealed cover; one shielded pair carries the LED current to the plate | At the lamp, on the plate | Proposed in the first draft to keep the switching driver inside the shield. Welfare item 2, location only (§10) | PI, 2026-12-19 |
| 13 | Earthing | The enclosure bonded to the booth's one earth point; DC 0 V tied to the enclosure at one point inside; the camera plate on insulating mounts, its only earth path through the bundle; no galvanic isolation on outputs to the cameras | — | One earth path for each part. The at-rig noise test checks it (§5.2) | [call] |
| 14 | Setup number | **Per position**: a coding contact in each position's fixed pin block, read through the plate's keyed connector | Per plate, as the notes word it | One plate serves both positions, and Design §3.4 keys settings and maps to the position (§12) | [call] |
| 15 | USB 3 cables | Straight into the cameras, bypassing the keyed connector | Through the keyed connector (#10) | A SuperSpeed pair through a general multi-pin connector is a signal-integrity risk (INFERENCE; §12) | [call] |
| 16 | Behavior-camera outputs | **Generic, level-selectable and isolated** | Built for the chosen camera | The first board need not wait for wl-xcamacq's camera choice (§9) | [call] |
| 17 | Motor relay during a session | **Refused while a session is open**, as lamp changes are. A move needs a person at the rig (Design §3.4) | — | Welfare item 4 (§11) | [call] |

## 5. Placement, shielding and power

### 5.1 Placement and shielding

- **One box per rig** ([call]). One plate serves both positions (Design §3.4), so one box serves the plate.
- **Where:** on the booth frame, low, away from the head, near the camera plate (PI, 2026-12-19).
- **Inside the box:** the board with the RP2350; both FireNEX booth units; the LEDD1B and the second sealed current limit under a sealed cover (PI, 2026-12-19; §10); the motor controllers and relay (§11).
- **The enclosure** (PI, 2026-12-19): one shielded metal box. Fibers enter through small metal tubes. Short shielded cables go to the cameras, the lamps and the motors, their shields bonded at the box. The cameras stay outside it, in their own metal housings.
- **The supply sits outside the box** (PI, 2026-12-19, "Certified supply, DC into box"). It is a bought, certified medical-grade power brick, 100-240 V (the rigs run on 230 V in Belgium), in its own small metal shield on the booth wall. **Only low-voltage DC enters the eye box, through a filtered feed-through.** No mains wiring goes in anything the lab builds, so the box needs no approval of its own.

### 5.2 Earthing ([call])

- The enclosure is bonded to the booth's one earth point, where the booth outlets' protective earth, the cage and the rack meet (Booth survey §5).
- The box's DC 0 V is tied to the enclosure at one point inside.
- The camera plate is isolated from the booth frame and the chair by insulating mounts, so its only earth path runs through the bundle to the box.
- Outputs to the cameras need no galvanic isolation. The behavior-camera outputs are isolated anyway, so that they suit any camera (§9).
- The at-rig noise test, each mains device on one at a time (Booth survey §6), checks all of this.

### 5.3 Power

**Supply** (PI, 2026-12-19): the certified medical-grade brick of §5.1. Why low leakage: a supply's Y-capacitors couple mains into its DC output, and Class II supplies with little Y-capacitance inject less (Booth survey §5, INFERENCE, practice not measured).

**One DC input [call, this document].** The brick's output enters through the filtered feed-through to one plain DC connector on the board. The board makes every other rail. So a quieter linear supply can replace the brick by a cable swap (PI, 2026-12-19, the fallback). Under the PI's rule, it too is a bought, certified unit (INFERENCE). **After any swap, the IR budget is measured again** (§3).

**Rails, and why** (each from the loads' own figures):

| Rail | Feeds | Basis |
|---|---|---|
| 24 V | behavior lamps; the FireNEX booth units may run from it too | LM75 bar light: 24 VDC ±5% (S0 §7.7, SVL data sheet rev. 09/25/26, read 2026-09-28; figure for the 850 nm model, the 940 nm model UNVERIFIED). FireNEX booth unit: 12-24 V DC, 2.1 mm center-positive (MAKER, [Newnex data sheet](https://newnex.com/documents/FireNEX-5000Hp-Data-Sheet.pdf), accessed 2026-12-20) |
| 12 V | eye cameras' VAUX; behavior cameras (their voltage follows the chosen camera) | Blackfly S: 8-24 V, 12 V nominal, on GPIO pin 1 (MAKER, [Teledyne, Power](https://softwareservices.flir.com/BFS-U3-04S2/latest/40-Installation/Power.htm), accessed 2026-12-20) |
| 15 V | the eye lamp's LEDD1B | Thorlabs' supply for it is +15 VDC (Power research, from a manualslib copy of the Thorlabs manual, SECONDARY). Power research names the KPS101, S0 §7 names the KPS201: which supply is right is UNVERIFIED |
| 5 V | fiber receivers and transmitters; the lamp-level output | HFBR-2412TZ receiver: 4.75-5.25 V (MAKER, [Broadcom AV02-0176EN](https://docs.broadcom.com/doc/AV02-0176EN), read 2026-12-14, Booth survey §2.1). LEDD1B MOD input: never above 5 V (Power research) |
| 3.3 V | the RP2350 | — |

**Each output is fused or current-limited on its own [call, this document]**, so a shorted cable stops one camera, not six.

**Budget, everything on, while recording.** Motors are unpowered while recording.

| Load | Count | Each, W | Total, W | Basis |
|---|---|---|---|---|
| Eye camera, BFS-U3-04S2M, on GPIO power | 2 | 3 (max) | 6.0 | MAKER, Teledyne Power page above. With GPIO and USB power both present, "the camera always uses external power over the GPIO connector" (same page), so it draws nothing from the extender's USB port |
| FireNEX-5000H+ booth unit, its own draw | 2 | 3 | 6.0 | **ESTIMATE**. The data sheet gives no draw for the booth unit, only its own 12 V 2.5 A adapter and 2.5 A of USB power per port as capacity (MAKER). Measure it |
| Behavior camera | 4 | 4.5 | 18.0 | The surveyed fiber candidates draw 2.9 to under 4.5 W (Camera survey, makers' pages, 2026-12-13). The camera is not chosen: UNVERIFIED |
| Eye lamp: LEDD1B at 1000 mA | 1 | 4.6 | 4.6 | **ESTIMATE** (LED forward voltage 3.5 V ASSUMED, 85% efficiency, 0.5 W quiescent; Power research). The maker states no draw. A "15 VA" in the manual's table is the upper bound, its row unconfirmed |
| Behavior lamp, LM75 class | 2 | 6.6 (max continuous) | 13.2 | S0 §7.7, SVL data sheet rev. 09/25/26, for the LM75-850-W. The 940 nm model's figure is UNVERIFIED |
| Board: RP2350, buffers, fiber transmitters | 1 | 1.5 | 1.5 | **ESTIMATE**. Two lit HFBR-1414TZ LEDs at about 60 mA from 5 V are 0.6 W (ARITH from Booth survey §4's drive current) |
| Motors, brakes, relay | — | 0 | 0 | Relay off while recording; power-off brakes hold with no power ([call]) |
| **Total at the DC input** | | | **49.3** | ARITH. With behavior cameras at 2.9 W: 42.9 W |
| At the mains, at 90% supply efficiency | | | about 55 | ESTIMATE |

- **At setup**, the relay is on and the motors may move. The steppers' and brake coils' draw was not read (UNVERIFIED). Size the supply for this.
- **The brick's rating [call, this document]: at least twice the recording total**, about 100 W, to cover motor moves and the rows marked ESTIMATE or UNVERIFIED.
- **Why not a battery** (ARITH): about 50 W for 8 h is 400 Wh. At 47.4 Wh per NP-F970 (SECONDARY, Sony's stated figure via a search summary, Power research) and 90% conversion, that is about 9.4 packs, so about 10. Power research's first sum (16.6-25 W, before the camera-hub load) gave 3.4 to 5.7 h from two packs, depending on the brake and the converter.

## 6. The control link and the microcontroller

**The link** (PI, 2026-12-19). Its own ST fiber pair, one fiber each way, Broadcom HFBR-1414TZ transmitters and HFBR-2412TZ receivers at both ends: the family wl-sync uses on its board (Booth survey §2.1). The PC end is a small adapter, an HFBR-2412TZ with a pull-up, an HFBR-1414TZ and a USB-UART bridge, powered from the PC's USB port. It is the same kind of dongle the Booth survey §3.6 describes for the Juicer's status line.

- **Coding [call, this document]: dark = UART idle (mark).** The 2412TZ's output is open collector with no internal pull-up; light pulls it LOW, dark leaves it to the pull-up, HIGH (MAKER, AV02-0176EN). So a dark, unpowered or pulled fiber reads as idle: silence, never a stream of garbage. This matches the Juicer status line's coding (Booth survey §4).
- **Rate:** the builder's choice within the parts' DC to 5 MBd (MAKER, AV02-0176EN).
- **Fiber:** 50/125 µm, OM2 to OM4 (Booth survey, correction of 2026-12-16). The 1414TZ into 50/125 µm launches −18.8 dBm typical and −21.8 dBm minimum at 60 mA and 25 °C, against the receiver's −24 dBm for LOW, about 2 dB at the minimum (MAKER figures, ARITH, Booth survey §2.1). That margin is thin. The builder uses the launch figures the Booth survey's correction names (wl-juicer's fiber draft) and checks each link's received power once installed.
- **Watchdog [call, this document].** If no valid message arrives for a set time, the box drops the motor relay (it is already open during a session, §11). It keeps the pulses running and the lamps as they are, since the PI's rule is that the cameras keep running through a tracker restart (xcamacq §3.3), and wl-xeyes' contract keeps the session's lamp and speed through one (`docs/contracts/control.md`).
- **Reset and firmware [call, this document], as the PI asked (#1).** A held break, the PC's line lit for much longer than any character, resets the RP2350 through a small timing circuit that does not depend on firmware. Firmware arrives over the same link, either through the RP2350's boot ROM (whether its boot ROM can load from a UART is UNVERIFIED: read the RP2350 data sheet) or through a small loader in flash that checks an image before switching to it. The builder chooses one.
- **What the box reports:** its firmware version, a boot count and the last reset's cause; the pulse count and both eye cameras' exposure counts (§7); the setup number (§10); the lamp level and the behavior lamps' state as set; the relay's state; each output's fault flag where the hardware gives one.
- **The protocol** is a new contract in `docs/contracts/` [call, this document], written before the firmware, with golden files both ends test against, as the live sample's are.

**The microcontroller.** RP2350 ([call]), the family the sensor hub uses (Hub §7, which picks the RP2354A).
- **PIO** makes the pulse train and the behavior divider, and counts edges (§7). Pulses come from the PIO and its clock, never from a timer interrupt.
- A **watchdog** resets a hung box. After any reset the box comes up in its safe state (§10, §11) and waits for the PC.
- **A box restart mid-session** (PI, 2026-12-19: "Same as tracker restart"). The tracker re-sends the session's lamp level (never above it, under the sealed cap) and restarts the pulses by itself. The gap is recorded and warned on the console. Motor power stays off for the rest of the session. This is welfare items 2 and 4.
  - **How the box takes the session up again [call, this document]:** the tracker's session-open command carries the session's lamp level; the box sets that level, then refuses any lamp change or relay closing until the session closes (§10, §11). The behavior lamps come back on with it, as the session had them.
  - The boot count in the box's report (above) is how the tracker tells a restart from a quiet link.
- **Language:** compiled, chosen by the builder. The hub's Rust would share its PIO code (Hub §7); this repository's C++20 would match the tracker. Recorded in the contract.
- **Sim first:** the command parser, the counters' report and the safe-state logic run as host tests against a simulated link before any hardware exists.

## 7. Pulses and counting

**The pulse train.** One PIO state machine makes the eye pulse at 500/s, or 1000/s for a later camera, set by the PC. The same program raises the behavior pulse on every 5th eye pulse at 500/s ([call], xcamacq §3.3) or every 10th at 1000/s (PI, xcamacq §3.3), on the same edge as that eye pulse. Neither divider involves firmware, so a busy core cannot slip one.

- **Fan-out.** One output, buffered to six separate drivers, one per camera [call, this document], so a short at one camera stops only that camera. The two eye drivers are matched and their cables equal in length. The 5 µs TARGET (§2) is checked on a scope.
- **Eye camera input.** Line 2, the non-isolated input, at 3.3 V (Design §3.1's table: "3.3 V trigger; barcode isolated"). Teledyne also allows Line 0, the opto input; pin 1 cannot be used, since it doubles as Line 3 and carries VAUX (MAKER, [GPIO connector](https://softwareservices.flir.com/BFS-U3-04S2/latest/40-Installation/GPIOConnector.htm), accessed 2026-12-19, Fiber brief). Connect OPTO_GND first (same source).
- **Behavior camera inputs:** generic, level-selectable, isolated outputs ([call]; §9).
- **Start and stop.** The PC starts and stops the train and sets its rate. Once started, it runs until told to stop or the box resets: through a tracker restart and through a silent control link (PI, xcamacq §3.3). After a box restart mid-session, the tracker restarts it (PI, 2026-12-19; §6).

**Counting.** The box counts its own pulses and each eye camera's exposure edges, each on its own PIO counter, and reports the three counts together ([call, this document]: every report carries all three as read at one instant). A difference means a missed trigger or a missed exposure (Design §3.3 item 4). wl-xeyes compares the counts with its frame numbers.

- **Each eye camera's exposure output comes back to the box.** Which Blackfly line carries it, and its levels, is UNVERIFIED here. Line 1, the opto output, is the likely one, but it was not read for this document: read Teledyne's GPIO pages. An opto output needs a pull-up at the box. The box's inputs are protected so a wrongly set camera line cannot damage them [call, this document].
- **Behavior cameras' exposures** are not counted. xcamacq groups their frames by trigger count and places them by barcode (xcamacq §3.3).

## 8. Exposure out and barcode in (the fiber coding)

Both fibers end at the sync box. wl-sync set the coding (wl-sync 2026-12-19).

| Line | Box end | Sync-box end | Light means | Dark means (also: unpowered, fiber pulled) | Source |
|---|---|---|---|---|---|
| **Exposure out**, the left eye camera's | HFBR-1414TZ transmitter | HFBR-2412TZ receiver on the breakout | exposure active: the breakout's line goes LOW | idle: the breakout's line rests HIGH | wl-sync 2026-12-19 |
| **Barcode in** | HFBR-2412TZ receiver, with the box's pull-up | HFBR-1414TZ transmitter | **UNVERIFIED**: which barcode level light stands for is not in the sources read. Ask wl-sync (§13.1) | constant level: no barcode. The decoder sees no code and says so | wl-sync 2026-12-19 for the parts |

- **The exposure passes in hardware [call, this document].** The left camera's exposure output drives the 1414TZ through a buffer, with no firmware in the path. The RP2350 counts the same signal (§7). The old design's isolator (Design §3.3 item 3) is no longer needed: the fiber isolates.
- **The barcode fans out** from the box's receiver to six buffered drivers, one per camera input: Line 0 (the opto input) on each eye camera (Design §3.1's table), and the input each behavior camera reads per frame (xcamacq §3.3). For the behavior cameras these are the generic, isolated, level-selectable outputs of §9 ([call]).
- **The parts' own delay** (MAKER, AV02-0176EN, read 2026-12-14, Booth survey §2.1): tPLH 72 ns and tPHL 46 ns typical, 26 ns pulse-width distortion, at 1 m, −21 dBm and 25 °C, plus 5 ns per meter of fiber. Broadcom specifies no jitter; the delay shifts slowly with received power. These are the maker's figures, not ours. The edge's delay through the camera, the box and the link is measured at the rig, against the timed light pulse (Design §1).
- **The HFBR-2412TZ unpowered:** its transistor is expected to be off, leaving the line to the pull-up (INFERENCE; Broadcom does not specify it at zero supply, UNVERIFIED). Check on the bench.

## 9. Behavior cameras

- **Four cameras** (xcamacq §3.1): face left and right, hands and body left and right; mono, about 2 MP, 100/s, 940 nm. Their maker follows the eye camera's (PI), and is not yet chosen.
- **From the box, each gets:** power, its trigger (§7) and the barcode (§8), over a short shielded cable with its shield bonded at the box (PI, 2026-12-19).
- **Outputs: generic, level-selectable and isolated** ([call]), so the first board need not wait for wl-xcamacq's camera choice. Each trigger and barcode output is galvanically isolated, and its level is set per camera. The range of levels covers the inputs of the candidates the Camera survey lists [call, this document]; the builder reads them from each maker.
- **Power:** 4.5 W each is budgeted (§5.3). Each power output is selectable between 12 V and 24 V [call, this document], so it too need not wait. Their own data links cross the wall on their own fibers. Those are wl-xcamacq's and do not pass through the box.
- **What still waits for the camera:** its connector and cable, the level each output is set to, and its draw. A camera needing more than 4.5 W changes §5.3's total.
- **Not here:** no link to the behavior-camera PC, and no exposure counting (xcamacq §3.3).

## 10. Lamps (welfare item 2)

Both lamp sets are switched by the box, inside welfare item 2, under one shared IR budget (PI, 2026-12-19). **The rules are the Design §3.2's and xcamacq §3.2's, unchanged.** This section says where the hardware sits.

**The eye lamp** (850 nm, one LED below the screen, Design §3.2).
- **Level:** the box drives the LEDD1B's MOD input, 0-5 V. In MOD mode the LED current is proportional to the voltage, and 5 V gives the set current limit. Nothing connected, or 0 V, leaves the LED off. Never above 5 V, never negative. Input impedance 10 kΩ (MAKER, Thorlabs' manual via a manualslib copy, SECONDARY, Power research; check against Thorlabs' own PDF before relying on it).
- **The two sealed current limits and the ND filter stay the cap** (Design §3.2). MOD only chooses a level below them. With the MOD input at 5 V, the LED runs at the sealed limit, never above it.
- **Fail dark:** the box's MOD output has a pull-down, so an unpowered, resetting or unplugged box leaves 0 V on MOD (Booth survey §3.10's requirement). The level output is made from the 5 V rail, so it cannot exceed 5 V [call, this document].
- **Levels:** only those on the program's list (`docs/contracts/control.md`). The PI's steps of 5 from 0 to 85, then 88 W/m², starting at 20, with the auto-optimize toggle at setup (PI, 2026-12-19, XY-085), still need his review of the code. The voltage for each level comes from the meter reading at setup (Design §3.2). Where that table is kept is left to the software design, under item 2.
- **Set once at setup, never during a session** (Design §3.3 item 6). As a second guard behind the program's own refusal, the box refuses a level change while the PC has told it a session is open [call, this document]. After a box restart mid-session, the tracker re-sends the session's level, never above it (PI, 2026-12-19; §6).
- **Where the driver sits** (PI, 2026-12-19: "Yes, in the eye box"). The LEDD1B and the second sealed current limit sit inside the eye box under a sealed cover. One shielded pair carries the LED current to the plate (§12), and the ND filter stays sealed at the LED. So both seals are part of item 2's "who may open the cover". Welfare item 2, location only. The Booth survey §3.10 wanted the driver inside the booth so no LED current crosses the wall; inside the box satisfies that.

**The behavior lamps** (940 nm, two, xcamacq §3.2).
- **On for the session, off otherwise** (PI, xcamacq §3.2). The box drives each lamp's trigger input. The LM75 in continuous-mode wiring follows its trigger for as long as it is held; its PNP input turns on above +4 V (24 V at most) and draws 17.6 mA at 24 V (S0 §7.7, SVL data sheet rev. 09/25/26, for the 850 nm model; the 940 nm model UNVERIFIED). A logic buffer cannot drive it safely (S0 §7.4's arithmetic), so each lamp gets its own high-side stage [call, this document].
- **Fail dark:** each stage pulls the trigger off when the box is unpowered or resetting.
- **Two ways off [call, this document]:** the box can also switch each behavior lamp's 24 V feed, so a lamp whose trigger stage failed on still goes dark.
- **The cap** for each lamp's share is in the lamp's own sealed hardware (xcamacq §3.2), not in the box. How a lamp with a built-in driver is capped is wl-xcamacq's design (UNVERIFIED here).
- **Strobing** with the behavior exposures, S0 §7.7's older plan, is not part of this design. The stages could do it later (the LM75 follows a trigger from 30 µs, S0 §7.7).
- **wl-xcamacq reads whether its lamps are on from its images**, not from the box (xcamacq §3.3).

## 11. Motors (welfare item 4)

**The rules are unchanged** (Design §3.4, §7): power cut by relay while recording, and a person at the rig confirms every move. This section says where the hardware sits.

- **The slides:** one sideways slide carrying both cameras, one focus slide per camera; NEMA 17 steppers; Pololu Tic T500 controllers (Motors §7.5, option A).
- **Brakes: the power-off kind** ([call]). Cutting power engages them, so dropping the relay locks the focus slides. The sideways slide is level, so gravity does not move it (Motors §7.5).
- **The relay is refused while a session is open** ([call]), as lamp changes are (§10): between the session's open and close, the box will not close it. A move needs a person at the rig (Design §3.4). After a box restart mid-session, motor power stays off for the rest of the session (PI, 2026-12-19; §6).
- **The relay** sits in the box and feeds the controllers' motor supply and the brake coils. **Its contacts are open unless the RP2350 holds the coil** [call, this document]. So the relay drops on the PC's command, on the control link's watchdog (§6), on a box reset, and on power loss.
- **The controllers sit in the box [call, this document]**, so only motor, brake and end-switch wires go to the plate. The RP2350 commands them over a serial line, since the box's only path out is the control fiber. Whether the Tic takes commands on a logic-level serial input is UNVERIFIED: read Pololu's Tic user guide.
- **Hard ends:** the end switches stop a slide without the box's firmware [call, this document]: through the controllers' limit inputs if they have them (UNVERIFIED), else as a contact in that motor's supply.
- **The person's confirmation** stays as wl-xeyes' control contract has it (`person_at_rig`, `docs/contracts/control.md`). The box adds no confirmation path of its own; it only carries the move.
- **Why it matters for noise:** stepper drivers chop current. With the relay open while recording, they are unpowered whenever a recording runs.

## 12. The plate connector and the setup number

**One shielded bundle, one keyed connector** at the plate (PI, 2026-12-19). The box sits low on the booth frame, so the bundle is short. Its shield is bonded at the box (PI, 2026-12-19). The plate sits on insulating mounts, so the bundle is its only earth path ([call]; §5.2).

**What runs through the keyed connector** [call, this document, for the list]:
- each eye camera's GPIO lines: VAUX at 12 V, ground, trigger, barcode, exposure out, OPTO_GND;
- the eye lamp's LED current, on one shielded pair (PI, 2026-12-19) sized for at least 1.2 A, the LEDD1B's maximum (Power research);
- the three motors' phases, the two brakes, the end switches;
- the setup-number pins, and a loop that tells the box a plate is connected.

**What does not** ([call]): the two USB 3 cables from the FireNEX booth units to the cameras. They run inside the bundle's overall shield but plug straight into the cameras with their own locking connectors, bypassing the keyed connector, because a SuperSpeed pair through a general multi-pin connector is a signal-integrity risk (INFERENCE). The USB 3 cables' longest working length with this camera is UNVERIFIED; keep them short.

**The setup number** (Design §3.4: every position has one; settings and calibration maps are saved under it; a new number means recalibrate).
- **Coding [call, this document]:** four code pins, each open or strapped to ground, read by the RP2350: 15 numbers, with 0 (all open) meaning no plate or no position. It is read at start and on every change, and reported over the control link. A change while a session is open is reported as a fault, and wl-xeyes warns.
- **Per position** ([call]): a coding contact in each position's fixed pin block, read through the plate's keyed connector. The plate's contacts meet the pin block's code when it drops onto the pins, and are wired to the keyed connector; the contacts' form is the builder's. So the number follows the position, as Design §3.4 says, and changes when the plate moves. The notes' "plate's setup number" is read this way.

## 13. What it asks of its neighbors

### 13.1 wl-sync
- **The barcode fiber's coding:** which barcode level light stands for, and what the sync box's transmitter shows while the board is off (§8).
- **The exposure input:** test the frame-time input at the eye rate, through the fiber (Design §5 asked for 1000 edges/s on the old copper input).
- **Fiber type** on its ST ports: 50/125 µm, matching this box (§6).
- **A behavior camera's exposure.** The open-threads list notes a spare ST receiver on the board for behavior frame-time (wl-sync's answer, 2026-12-14). Is it still planned? The box reserves an unfitted ST transmitter position for it [call, this document]. Using it adds one fiber crossing (§14).
- **The speakers** are on its line-out path: tell wl-sync of §13.3's decision.

### 13.2 wl-xcamacq
- **Choose the behavior camera** with the eye camera's maker now known (Teledyne). Its §3.1 table has no Teledyne row. The box's first board does not wait for it (§9). It still needs the camera's input levels, its per-frame line, its supply voltage, and its draw (budgeted at 4.5 W each).
- **The behavior lamps:** the 940 nm model's supply and trigger figures, and how each lamp's sealed share is made (§10).
- **No change to its own design's rules:** the box triggers, powers and switches as its §3.2-§3.3 already say.

### 13.3 The wl-xcon rig spec
- **Room for the box** on the booth frame, low, away from the head, near the camera plate (PI, 2026-12-19).
- **A booth outlet and wall space** for the supply brick in its small metal shield, near the box, and the DC cable from it to the box's feed-through (PI, 2026-12-19).
- **A bond** from the box to the booth's one earth point (the Booth survey §5: booth outlets' protective earth, the cage and the rack meet at one deliberate point).
- **Insulating mounts** for the camera plate at both positions, and a coding contact in each position's pin block ([call]; §5.2, §12).
- **Fiber runs and wall crossings:** the six in §14.
- **The tracker PC:** one USB 3 controller per camera, for the two FireNEX local units (Fiber brief), and a USB port for the control adapter.
- **The noise test** with each mains device switched on one at a time (Booth survey §6) includes the box. Its result decides whether the linear-supply fallback is needed (§5.3).
- **For the rig spec, a booth-wide decision (PI, 2026-12-19, "Speakers now, monitor ready").** It is not wl-xeyes' to build:
  - **The speakers go in perforated-metal enclosures from the start.** Check the band with the booth microphone.
  - **The monitor's mount is made ready for a shield**: an earthed back cover and a conductive-glass window. They are fitted only if the at-rig test, one device at a time, shows the monitor.
  - It belongs to the rig spec and the Booth survey §5. Tell wl-sync, since the speakers are on its line-out path.

## 14. Booth crossings

Every crossing of the eye box, all dielectric fiber, through the booth's penetration tubes. Inside the box, each fiber also enters through a small metal tube (PI, 2026-12-19). The tube proportions: one source gives a length-to-diameter ratio above 7, another 4:1 (Booth survey §2.4, search-level sources). The booth maker's figure governs.

| # | Crossing | Fiber and parts | Far end | Decided |
|---|---|---|---|---|
| 1 | Left eye camera, USB 3 | FireNEX-5000H+ pair; duplex LC; OM3/OM4; up to 300 m (MAKER, Newnex data sheet) | the local unit at the tracker PC: USB 3 Type-B, bus powered at 5 V (MAKER) | PI, 2026-12-19 |
| 2 | Right eye camera, USB 3 | the same | the same | PI, 2026-12-19 |
| 3 | Exposure out | one ST fiber; HFBR-1414TZ at the box | HFBR-2412TZ on the sync box's breakout | wl-sync 2026-12-19 |
| 4 | Barcode in | one ST fiber; HFBR-2412TZ at the box | HFBR-1414TZ on the sync box | wl-sync 2026-12-19 |
| 5 | Control, PC to box | one ST fiber; 2412TZ at the box | 1414TZ in the USB-UART adapter at the tracker PC | PI, 2026-12-19 |
| 6 | Control, box to PC | one ST fiber; 1414TZ at the box | 2412TZ in the same adapter | PI, 2026-12-19 |
| (7) | A behavior camera's exposure, **not decided** | one ST fiber, transmitter position reserved | the sync box's spare ST receiver, if wl-sync keeps it | ask (§13.1) |

**Total:** two duplex LC links and four ST fibers, eight fibers in all (ARITH). **Not crossings:** the supply brick takes the booth's own mains inside the booth, and only low-voltage DC enters the box, through a filtered feed-through (PI, 2026-12-19); the behavior cameras' data links are wl-xcamacq's; no copper crosses.

## 15. What it changes in the 2026-12-12 design

Listed, not made here. They go in with the camera-choice amendment already pending for §3.1 (Blackfly S pair and FireNEX, PI 2026-12-19), after the PI approves this design.

| Section | Amendment |
|---|---|
| Header, §10, §12 risk 3 | The camera is chosen (pending amendment); the eye box's levels no longer wait for it. One eye box per rig ([call]) |
| §2, "Choices inside it" | "our own small box does (§3.3)" points to this document |
| §3.1 | Blackfly wiring: VAUX 12 V on pin 1 from the box; trigger on Line 2; barcode on Line 0; exposure out (line UNVERIFIED) back to the box; OPTO_GND first. The wiring trap about the 2.29 V loaded high against the sync box's 2.5 V threshold moves to the box's own input, since the sync box now sees fiber |
| §3.2 | The LEDD1B and the second sealed current limit sit in the eye box under a sealed cover, one shielded pair to the LED (PI, 2026-12-19; §10). Level steps per XY-085 once the PI has reviewed them. The shared IR budget is xcamacq's amendment, already owed |
| **§3.3** | **Replaced by this document.** Item 2's "up to about 15 V for the Baumer" goes; item 3's copper path to GPIO26 through an isolator is stale: the exposure now goes out on fiber (§8) |
| §3.4 | Power-off brakes ([call]); relay and controllers in the box; the relay refused while a session is open ([call]); the plate on insulating mounts ([call]); the setup number per position, from a coding contact in each position's pin block, read through the plate's keyed connector ([call]; §12) |
| §3.5 | The tracker PC: one USB 3 controller per FireNEX local unit, and the control adapter's USB port |
| §3.6 | The "Eye box, 150, ESTIMATE" row no longer covers it: add the shielded enclosure, the certified medical-grade supply brick and its small shield, the filtered DC feed-through, two FireNEX-5000H+ (about $999 each, UNVERIFIED price, Fiber brief), the fiber parts and adapter, the keyed connector and bundle. Not priced here |
| §5, neighbors table | wl-sync: exposure and barcode on fiber (§13.1), replacing "test 1000 edges/s on GPIO26". wl-xcamacq: the box's four triggers, four barcode outputs, four supplies and both lamp sets. Control: a new eye-box contract (§6) |
| §7, failures | Add: eye-box control link lost (relay drops; pulses and lamps continue; warn); eye box reset mid-session, handled as a tracker restart (PI, 2026-12-19, "Same as tracker restart": the tracker re-sends the session's lamp level, never above it, and restarts the pulses; the gap is recorded and warned; motor power stays off for the rest of the session); setup number changed in a session (fault). Welfare items 2 and 4: rules unchanged, hardware location named |
| §12 risk 13 | "Motors or the cameras' supply add noise": the answer is now the shielded box, open relay while recording, and the at-rig noise test (§13.3), with the linear supply as fallback |

## 16. What is left to the builder

- The enclosure, its seams and gaskets, the filtered DC feed-through, and its mounting on the booth frame.
- The supply brick: a bought, certified medical-grade unit, 100-240 V, about 100 W (§5.3), and its small metal shield on the booth wall. The board's regulators, and the fuse or current limit per output.
- The temperature rise of the closed, fanless box at about 50 W, with both FireNEX booth units inside.
- Every level-shifting stage, once each input's levels are read from its maker: the Blackfly lines, the behavior camera inputs, the LM75 triggers.
- The lamp-level output (a DAC or filtered PWM) with its pull-down; the relay part.
- The keyed connector, the bundle's cables and the USB 3 cables' length (§12); the plate's contacts that read each position's code; the plate's insulating mounts.
- The behavior outputs' isolation, their level range and how a level is selected; the 12/24 V selection (§9).
- The control link's rate, framing, reset circuit and firmware-loading path (§6); the firmware's language.
- The contract and its golden files, before the firmware.
- Bench checks: both eye pulses on a scope against the 5 µs TARGET; each fiber's received power; the 2412TZ's output when unpowered; every output's fail-dark and fail-off on reset and power loss; the FireNEX booth units' and the LEDD1B's actual draw.

## 17. UNVERIFIED facts, open

1. The FireNEX-5000H+ booth unit's own draw: no maker figure (3 W is an ESTIMATE).
2. Whether a slow USB device can share a FireNEX with a SuperSpeed camera (Newnex says nothing).
3. The LEDD1B's draw at 1000 mA, and which row the manual's 15 VA belongs to. Its figures come from a manualslib copy, not Thorlabs' own PDF.
4. The LEDD1B's supply: KPS101 (Power research) or KPS201 (S0).
5. The LM75's 940 nm model: supply, maximum power and trigger figures (S0's are for the 850 nm model).
6. The behavior camera: maker, model, power, input levels, per-frame line. Not chosen.
7. Which Blackfly line carries the exposure out, and its levels.
8. The barcode fiber's coding: what light means (§8).
9. The HFBR-2412TZ's output with its supply at zero.
10. Whether the RP2350's boot ROM can load firmware over a UART.
11. Whether the Tic T500 takes commands on a logic-level serial input, and has limit-switch inputs.
12. The steppers' and brake coils' draw while moving, and the brakes' voltage.
13. The USB 3 cable's longest working length with this camera.
14. The penetration tubes' proportions: the booth maker's figure.
15. The booth's mains: its own circuit, filtering, isolation, and where its earth is bonded (Booth survey §6, the lab's to ask).
16. The FireNEX price, about $999 each (Fiber brief, not a quote).
17. NP-F970 capacity, 47.4 Wh: from a search summary of Sony's page, not the page.
18. A certified medical-grade brick of about 100 W at the chosen output voltage: none was looked up.
19. The filtered DC feed-through's part and rating.
