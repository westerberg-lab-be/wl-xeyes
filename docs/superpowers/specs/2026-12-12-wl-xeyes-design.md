# wl-xeyes, the lab's own eye tracker: design

**Approved by the PI, 2026-12-12** ("Approve it"). The approval covers this repository, the plan, and building what needs no hardware. **It orders nothing.**

**Changed after approval, the same day, facts only:** §3.1 (the sensor at 850 nm, mono only, Emergent's noise, a sixth camera), §9 stage 0 (the finder's pass number) and the notes marked *Corrected 2026-12-12*. No decision changed.

**Amended 2026-12-25 for the eye box**, at each place marked *Amended, eye box design*. The two designs behind it: [the eye box](2026-12-19-eye-box-design.md) (2026-12-19) and [what the Basler cameras and head-free sessions change in it](2026-12-24-eye-box-basler-changes.md) (approved by the PI 2026-12-24, with the PI's answers of 2026-12-25). Where the two differ the second holds, and where this document says otherwise they hold. Nothing is ordered.

**Labels.** **[call]** = my choice; the PI was not asked. **TARGET** = what we aim for, not measured. ARITHMETIC = calculated. ESTIMATE = judgment. INFERENCE = a reasoned step. ASSUMED = a chosen input. UNVERIFIED = not confirmed.
**No speed, delay or precision of our rig has been measured.** Web pages were read 2026-12-12 unless a date is given. "(search text)" = a search engine's extract, to be re-read before ordering.

**Words.** *P1* and *P4* are two reflections of a lamp in the eye: P1 from the front of the cornea, P4 from the back of the lens. P1 − P4 is the precise gaze signal. Pupil − P1 is the coarse one. The *lamp* is the one infrared light, below the screen. *Sync box* is wl-sync's.

**Sources, short names.** *Notes* = the PI's rounds 1-15, now [decisions.md](../../decisions.md). The four studies: *[Cameras](../../research/2026-12-12-cameras.md)*, *[Diligence](../../research/2026-12-12-camera-diligence.md)*, *[Search 2](../../research/2026-12-12-camera-search-2.md)*, *[Motors](../../research/2026-12-12-motors.md)*. *Calibration* = wl-xcon's approved calibration-block design. *S0*, *S5*, *spike* = wl-xcon's documents of those names. *Ressmeyer 2026* = [doi](https://doi.org/10.1016/j.jneumeth.2026.110693), the published monkey tracker. *Wu 2023* = [doi](https://doi.org/10.1167/jov.23.5.4). *Levenberg 1944* = [doi](https://doi.org/10.1090/qam/10666), *Marquardt 1963* = [doi](https://doi.org/10.1137/0111030): damped least squares. *ICNIRP 2013* = [light limits](https://www.icnirp.org/cms/upload/publications/ICNIRPVisible_Infrared2013.pdf).

## 1. What it is, and what success looks like

A program on its own Linux PC that runs two eye cameras, finds each eye's pupil, P1 and P4 in every image, and sends every result to wl-xcon with its time and an honest "good" or "not good, because". It is for head-fixed macaques; people get a separate rig later, with the same software. It runs the rig first, and OpenIris is the backup. **Why (PI):** one console for everything; a faster, timed signal; better data; freedom to change it.

| The PI asked for | TARGET | Proved by |
|---|---|---|
| 1000 images/s, or 500, chosen per session | Either rate, both eyes, 8 h, no image lost | Stage 2 |
| As precise as the published tracker, or better | Noise at or below 0.39 (sideways) and 0.44 (up-down) arcmin in monkeys (Ressmeyer 2026), **at the same bandwidth** | Model eye, then pass test 1 |
| Trusted over the whole screen; at worst fine to 10° and coarse to 20° | **With one lamp, not the whole screen:** fine where P4 is seen (aim: 10°); coarse to 20° except near the top, and over about 83% of the screen safely. Gaze is lost in the two upper corners (§3.2). Every sample says which | Calibration dots; two background levels |
| Change the screen mid-saccade | Every sample in wl-xcon within 3 ms of mid-exposure (median), 5 ms for 99.9% | Timed light pulse; then light sensor on the screen |
| Alignment of the two eyes | Both exposures start within 5 µs | Scope, then one flash seen by both |
| Pupil in mm, lids, blinks | Pupil within 2% on printed pupils; blinks as in §8 | Bench; hand-labeled video |
| Works on an animal in spring 2027 | Training by the end of April | Stage 4 |
| Open code, good enough to publish | Another lab can build it | A stranger's install test |

## 2. Approaches, and the choice

| | For | Against |
|---|---|---|
| **Our own, written from papers (chosen; PI)** | Timed samples with validity; one console; ours to change and publish | Time; unproven on real eyes |
| OpenIris only | Exists, published at 500/s | No time stamp on its live answer (wl-xcon `eye.py`); on its tutorial recording it reports a P4 through every blink (spike §7b) |
| A commercial pupil-and-P1 tracker | Ready today | Pupil-and-P1 often mis-measures small rotations ([Holmqvist and Blignaut 2020](https://doi.org/10.3758/s13428-020-01363-x)); closed |

**Choices inside it [call]:**
- **Fit a spot shape to P1 and P4, do not threshold.** P4 will be about 1 pixel wide. Thresholding a spot that small steps between pixels (0.4-1.2 arcmin in a small simulation); fitting removed the steps (Cameras §2).
- **One pulse starts both cameras.** The earlier plan let cameras run free (wl-sync, S3 §8). Two free cameras drift apart, so vergence would mix two instants. wl-sync still makes no trigger; our own small box does (§3.3). *Amended, eye box design: one box for each rig, inside the booth; it also starts, feeds and lights the behavior cameras.*

**Decisions that conflict, and what I followed**

| Conflict | Followed |
|---|---|
| "Buy two now" (12), "our standard" (13), then "i dont want to commit yet" (15) | Round 15: the camera is open, and nothing is ordered (§3.1) |
| "Full pictures at 1000, more drives" (14) vs "compress, store on the NAS, a switch" (15) | Round 15. Since 2026-12-13 real sessions record condensed video, and full is for short bursts |
| A light above the screen (8) vs "build for one light" (14) | Round 14. What is left open for it is in §3.7 |
| "0.9 the human limit" (14) vs no fault above the limit itself | **0.88**: the most that keeps any single fault under 1.0 (§3.2) |
| "If a blink follows, the trial is a blink" (4) vs Calibration §5, where a blink counts as lost signal | Both: Calibration's rule inside the calibration block, round 4's when a task scores an answer |

## 3. Hardware

### 3.1 The camera (the only camera-specific section)

> **The camera is chosen (PI, 2026-12-19): two Teledyne Blackfly S BFS-U3-04S2M-CS at 500/s,** each on fiber through one Newnex FireNEX-5000H+ (its
> booth unit on 12 to 24 V, the camera on 12 V at its GPIO plug), each on its own USB controller in the tracker's PC. There is no faster pair, no card for one, and no 29 January
> date; the Blackflys are ordered by 12 February. **Read what follows, and every "example camera" and 1000/s figure in this document, as the survey that led there.** Still open: the lens's
> sharpness at 43 cm. Full size at 500/s needs the camera's 8-bit converter ([Teledyne's page](https://softwareservices.flir.com/BFS-U3-04S2/latest/Model/spec.html), read 2026-12-19).
>
> *Amended, eye box design:* **a pair of Basler boA1936-400cm at 1000/s, over coax to a capture card, is the PI's tentative choice since 2026-12-23. It would replace the Blackfly
> pair above and its fiber units; it is not final, and nothing is ordered.** The eye box is designed for it. Coax goes from the PC straight to each camera and powers it, so the box
> gives an eye camera no supply, and there is no fiber unit. Trigger on the camera's Line 1 (5 V), exposure out on Line 2, inverted, each camera's ground kept apart from the box's.
> **An image carries a 16-bit frame number and nothing else**, so must-have 5 below, the barcode's state with every image, is met by the box: it reads the barcode at every pulse and
> says what each eye did at it ([the changes, §2 and §3](2026-12-24-eye-box-basler-changes.md#2-the-eye-cameras-wiring-replaces-the-designs-7-camera-input-and-8s-exposure-input)).

**No camera is chosen (PI, round 15).** This section holds what any camera must do, the candidates, and how the choice gets made. A choice changes only this section, its file `cameras/<model>.toml`, one camera back end, and §3.6's camera table. Nothing else in the software may hold a camera's numbers.

**Must have [call]**

| | Requirement | Why |
|---|---|---|
| 1 | 1000 triggered images/s with at least 14 mm of eye in height (18 preferred), and no pixel covering more than 34 µm | Pupil and P1 to ±30° (Cameras §7.2); P4 not under 1 pixel wide |
| 2 | With lens, filter and our lamp: P4 at least 24 times the noise in 1 ms. Noise at most 6 electrons, or P4 bright enough without | Published precision (spike). *Checked 2026-12-12:* **24 falls a little short at 30 µm per pixel.** It comes from the spike's 16 µm. At 24, with 20 electrons of noise and P4's own photon noise counted, the best possible fit is 0.045 pixel an image. Over the 2 ms of the published 500/s that is 0.40 arcmin sideways and 0.49 up-down, against 0.39 and 0.44; with a macaque's gain 0.85 of a person's (ASSUMED in the spike), 0.47 and 0.58. Meeting both takes about **28 times, or 34 for a macaque** (ARITHMETIC, P4 only). Look for 35 |
| 3 | Both start from one outside pulse, within 5 µs | Vergence |
| 4 | A signal out during exposure. A frame number and a camera time with every image | Time |
| 5 | The barcode's state with every image, read at a fixed moment, or each barcode edge time-stamped | wl-xpreproc |
| 6 | Image in memory within 1.5 ms after exposure (median); none lost in 8 h | Saccade-timed changes |
| 7 | A Linux driver that other labs can install with our public code | Open code |
| 8 | Sharp at about 43 cm; about 0.5 kg or less; no fan | Slide, vibration |
| 9 | In production, with repairs; one to borrow or return | Years of use |
| 10 | **The mono version, with no infrared-blocking filter** | Teledyne's color IMX425 camera reads 0 at 850 nm. *Added 2026-12-12* |

**Candidates** (Search 2 §1-§5; Cameras §2; Diligence §3-§7)

| | Baumer VLXT-06M.I | Emergent HR-500-S, or HB-500-S | Emergent HE-500-S (small) | Basler boA1936-400cm + Euresys card | Blackfly BFS-U3-04S2M-CS |
|---|---|---|---|---|---|
| For | 1000/s | 1000/s | 1000/s, **if the view is tall enough** | 1000/s | **500/s only, and the OpenIris comparison** |
| Height seen at 1000/s | 18.6 mm at 30 µm | 18.6 mm at 30 µm | **about 13-14 mm** at 30 µm, 15-16 at 34 (434-467 rows, ARITHMETIC; not published) | 18.5 mm at 34 µm (worked out, not published) | about 5 mm; 12.4 mm at 500/s, 23 µm |
| Top rate, full image, 8 bits | 1578-1609/s | 1586/s (10 bits: HB 1440, HR not listed; 12 bits: 900) | 753/s (624 at 10 bits, 532 at 12) | about 400/s; 1000/s only for the whole-eye strip, **nothing in hand** | 522/s |
| Noise, electrons | 22 printed. **Expect about 23, or about 5 in high conversion gain**, UNVERIFIED | 2.5 printed. **Expect as the Baumer** (see below) | the same | 2.7 or 6.0 (sister camera) | 3.7 |
| Light caught at 850 nm | **about 20-21%** (the sensor's own curve, mono) | the same sensor | the same sensor | about 22% | 16% |
| Trigger and barcode in | 11-30 V; both inputs used | 3 in, 3 out; **voltages not printed** | 3 in, 2 out; **voltages not printed** | 5 V directly | 3.3 V trigger; barcode isolated |
| Barcode state per image | yes; moment unknown | **not printed: ask** | **not printed: ask** | yes, by the card, at a known moment | yes |
| Link | 10-gigabit, copper | 10-gigabit SFP+; HB 25-gigabit | 1 to 10-gigabit, copper or fiber | capture card, one cable each | USB3 |
| Linux | open library (Aravis) or Baumer's own | Emergent's own (Ubuntu, Red Hat, CentOS); another model of theirs gave no images through Aravis | the same | closed driver inside the kernel | Aravis |
| Body, power | 60 × 60 × 100 mm, 485 g, 11 W | 97 × 66 × 52 mm, 500 g, 9 W (HB 12 W) | **45 × 29 × 29 mm, 80 g, 4.8 W** | 45 × 80 × 80 mm, 436 g | small |
| Lens for the view above | 100 mm | 100 mm | 100 mm | 50 mm | 100 mm |
| Price for two | €3,881, "not final" | **quote only** | **quote only** | €2,438 + €1,061 card (search text) | $722 |
| Delivery | 3-6 weeks | ask | ask | about 3 weeks (search text) | 4 weeks or less |

- **Emergent's pages** ([HR](https://emergentvisiontec.com/products/hr-10gige-cameras-rdma-area-scan/hr-500-s/), [HB](https://emergentvisiontec.com/products/bolt-hb-25gige-cameras-rdma-area-scan/hb-500-s/), [HE](https://emergentvisiontec.com/products/eros-he-10gige-cameras-rdma-area-scan/he-500-s/)) print 2.5 electrons of noise, a 100,000-electron well and 72 dB of range, on all three pages. Those do not fit together: 2.5 would give 92 dB, and 72 dB means about 25 electrons (ARITHMETIC). *Corrected 2026-12-12:* [Teledyne measured the same pixel](https://softwareservices.flir.com/BFS-U3-17S7/latest/EMVA/EMVA.html) (IMX425) in both modes: **low conversion gain** 23 electrons, a 98,654-electron well, 72.5 dB, best signal-to-noise 49.9 dB; **high** 4.7 electrons, 19,557, 71.5 dB. Emergent's well, range and signal-to-noise (50 dB) all match the low-gain mode. **So its 2.5 shows no noise advantage. Expect about 23 or about 5 electrons from the Baumer and from all three Emergents alike, depending on the mode (INFERENCE from the same pixel), until a maker says otherwise.**
- **The sensor at 850 nm** *(corrected 2026-12-12)*: the mono IMX426 catches about 20-21%, and 8% at 940 nm, read off the curve in Emergent's HB-500-S data sheet, page 4. Left to ask: whether a window or filter sits in front of it.
- **What the small HE would show.** 14 mm is just enough for the pupil and P1 to ±30°, with nothing left for the animal sitting a little high or low. Within ±10° it shows the whole pupil (12 mm needed). It would be easy on the slide: a sixth of the others' weight. Zooming out to 34 µm per pixel makes it pass with about 1-2 mm to spare. The height is our estimate; only Emergent can say.
- **A sixth, found after approval: Teledyne Falcon4 M2240** (Search 2 §7, added 2026-12-12). Fast enough (2358/s at 624 rows), about 22% at 850 nm, small, with line status and a timestamp on every image. **It fails must 2 as printed:** its well and range mean about 100 electrons of noise at base gain (INFERENCE). It is out unless Teledyne gives a measured figure at its 4x gain. It also needs a Camera Link HS card, and is quote only.

**How the choice gets made**
1. **Now: the makers' answers**, in writing. **The key question for both Baumer and Emergent: do you offer high conversion gain, and how fast does it run?** And is there a window or filter in front of the sensor? Baumer's others: Diligence §9.3 and Search 2 §9. Emergent's, for all three models: the HE's rows at 1000/s, barcode state, voltages, Aravis, a loan. Basler and Euresys: triggered rate at 1280 × 560 in 8 bits, and a test of that pair on Linux.
2. A camera that fails a must in writing is out.
3. **One borrowed or returnable camera of the best remaining kind on the bench**, with our lens and lamp: Diligence §9.2's tests for rate, noise, barcode state and delay, about a week.
4. The PI chooses; then the pair is ordered. If two pass, the quieter wins, then the one with speed in hand, then price.

**The latest date.** To have the fast camera in the first animal session at the end of April, **the pair must be ordered by 29 January 2027** (six weeks' delivery, three for stage 2, three for stage 3, one for the animal; ARITHMETIC). So answers by about 8 January, and the borrowed camera on the bench by about 15 January. With three weeks' delivery it is 19 February. Either way the bench needs some camera by 19 February (stage 1). **If the date passes, the spring goal can still be met at 500/s on the Blackfly pair, ordered by 12 February**; the fast camera then follows when it is ready. The Blackfly pair is not ordered until the PI says so.

**The example camera.** Where arithmetic below needs a camera, it uses 800 × 620 pixels of 9 µm, 1 byte each, 30 µm per pixel at the eye, 0.95 ms exposure at 1000/s: the Baumer's figures, because they are the best documented. **It is an example, not a choice.** P4 is then about 1.1 pixels wide (sigma; 32 µm at the eye ASSUMED); both cameras make 0.99 GB/s; an image is in memory 0.7-1.2 ms after exposure (ARITHMETIC).

**Lens:** Edmund 100 mm VIS-NIR, #27-555, at f/4 to f/5.6 with 15 mm of rings, or the 50 mm, #67-717, for the Basler. The 100 mm's nearest focus is 750 mm, so sharpness at 43 cm is UNVERIFIED; so is the 50 mm's. **Filter:** 850 nm band-pass on the lens, MidOpt BN850/46 or the 50 mm's thread. **Whatever the camera, set:** its quiet mode, and enough gain in 8 bits that noise spans more than one step. **Wiring traps:** the Baumer's output must be OpenDrain, or it pushes 12-24 V into a 5 V input; the Blackfly's "loaded" high of 2.29 V is under the sync box's 2.5 V threshold, so measure it (wl-sync `frame-time-inputs.md` §4).

### 3.2 The lamp

> *Amended, eye box design* (welfare item 2; the PI, 2026-12-24 and 2026-12-25; [§6 of the changes](2026-12-24-eye-box-basler-changes.md#6-the-eye-lamp-welfare-item-2-changes-the-designs-10-the-eye-lamp)):
> - **The highest working level is 70 W/m², not 88**, and the two sealed current limits are set there. The sum below stands as the allowance for all lamps together, about 90 at the
>   animal's eyes; the behavior cameras' lamps take their share of it, up to 16.
> - **Its levels are 0, 2, 3, 4, 6, 8, 10, 12, 15, 20, then steps of 5 to 70.** Setup starts at 2.
> - **It is dark unless a person has opened the session as head-fixed**, or has confirmed that the head is fixed or that no animal is in the booth.
> - The driver and the second sealed current limit sit in the eye box under a sealed cover. One shielded pair carries the LED's current to the plate; the gray filter stays sealed at the LED.

- **One lamp, below the screen, lighting both eyes** (PI, round 14). It is one 850 nm LED behind a wide lens, giving a parallel beam at least 60 mm across. In a parallel beam an eye can sit anywhere.
- **[call] LED:** Thorlabs M850L3 class, 900 mW least and 1100 mW typical at 1000 mA from 1 × 1 mm ([2015 catalog](https://www.thorlabs.com/catalogpages/Obsolete/2015/M395L3.pdf), search text; check that it is still sold). **Lens:** an aspheric condenser, 75 mm wide, 60 mm focal length, coated for 650-1050 nm, such as Thorlabs ACL7560U-B ([listing](https://www.3doptix.com/catalog/optics/lens/thorlabs/ACL7560U-B)). At 45 cm the even middle of the beam is about 67 mm; both eyes of any macaque need 56 mm (ARITHMETIC).
- **Where:** lamp 25° below the line of sight, camera 35° below (Ressmeyer 2026). **It only just fits:** the 75 mm lens in its mount covers 20-30° below, between the screen's edge at 19.9° and the camera lens at 31.5° (ARITHMETIC). Make a cardboard mock-up before ordering.
- **Hiding the glow.** At 850 nm a faint red glow is possible ([Sliney 1976](https://doi.org/10.1364/JOSA.66.000339)), and more light makes it stronger. Matte black tube and baffles; nothing lit except as seen from the eyes; a dark-adapted person looks from the eye position before any animal does.

**What one lamp costs.** Looking up and to the side moves P1 to the cornea's edge and off it. Then both signals are gone, not only the fine one. Screen ±30° × ±17° (ARITHMETIC, simple eye; cornea's edge at 49° from its center, Cameras §7.1; "safe" stops 4° short):

| | Safe | At the very edge |
|---|---|---|
| Share of the screen with P1, so with any gaze at all | **about 83%** | 94% |
| Reach to each side, looking 10° up | 21° | 29° |
| Reach to each side, looking 17° up (the top) | **none** | 14° |

- **Lost: the two upper corners, and with the safe margin the top 1-2° all the way across.** At eye level and below, the whole width is kept. Within 20° of center the safe share is 93%.
- **The precise signal** covers less. In the same simple model it reaches all gaze within 10° with a 5 mm pupil, but only about 6° up with a 3.4 mm one (87% of the 10° circle). Bright backgrounds make small pupils. The published tracker claims 10°; only an animal will tell.
- The calibration measures the real limits, and the console warns when a task's targets lie past them.
- *Traced 2026-12-12* ([record](../../measurements/simulation/2026-12-12-lamp-reach.md), a simulation): through a published human eye, whose cornea flattens toward its edge, the safe share is **76%**, not 83%, and 89% at the very edge. Corneas of other plausible shapes give 71-86% safe. P4 is seen over 96% of the gaze within 10° with a 5 mm pupil, but only 44% with a 3.4 mm one, not 87%.

**Eye safety at 850 nm (ARITHMETIC; limits from ICNIRP 2013, written for people; no macaque limit was found).** The PI allows a working level up to 0.9 of the limit for the cornea and lens, 100 W/m² for 1000 s or longer (eqn 21).

| Step | W/m² |
|---------|--|
| Limit | 100 |
| Errors, added as if all went the wrong way: meter 3%, its opening 2%, brightest spot missed 3%, LED brighter in a cold room 2%, filter changing with age 1% | 11% in all |
| So the meter may read at most, with the lamp at the highest current any single fault allows | 100 ÷ 1.11 = **90** |
| The two current limits (below) may differ by 2%, and the lamp runs at the lower one | 90 ÷ 1.02 = **88** |
| **Highest working level: 0.88 of the limit** | **88** |
| Worst true level after a fault | 88 × 1.02 × 1.11 = 100 |

- **0.90 does not quite fit:** its worst case is 102. It would need the errors to add up to 9% or less, for example with a better-calibrated meter. The meter's 3% is from a sister sensor's sheet (search text); the other errors are ASSUMED. **Redo the sum with the real meter's certificate.**
- **The hardware cap:** two separate current limits in series, each sealed at the same current (1000 mA or less), and a neutral-density filter fixed before the LED, all behind a sealed cover. If one limit fails, the other holds. No knob or program passes them. With only the driver's own 1200 mA maximum as the cap, the working level would fall to 0.75. If we trusted the filter's label instead of a reading through it (12% at OD 0.5), it would fall to 0.79.
- **The reading:** at the beam's brightest point, filter fitted, each limit alone, the higher one counts. Both limits are then trimmed and sealed. Repeated after any change, and before any animal.
- **Retina** (eqn 9, weight 0.50 at 850 nm; the source looks 16.7 mrad wide): at 88 W/m², 158,000 against a limit of 378,000 W/m²/sr, or **42%**; at 100, 48%. The cornea limit is the tighter one. Eqn 9 is printed as 0.63/α; I read 0.63 × 10⁴/α, because that meets eqn 8 at 100 s (INFERENCE).
- **Can one LED give 88?** Only just: 80 (least) to 97 (typical) at 1000 mA with a perfect lens and no filter. If the meter reads less, we run at less.
- **Less light is always fine when the signal allows it.** Setup starts low and stops raising the lamp once P4 is bright enough; 0.88 is a ceiling, not a target. It stays a welfare item.

**P4's light in each image, against the published system** (49 W/m² at 940 nm and 500/s, set to 1; 850 nm gives about 2.5 times the signal; ARITHMETIC): **at 88 W/m², 4.4 at 500/s and 2.2 at 1000/s.** At 49 W/m², 2.4 and 1.2; at 25, 1.2 and 0.64. So about 40 W/m² matches the published system at 1000/s, and 20 at 500/s.

### 3.3 The eye box (trigger, levels, protection)

*Amended, eye box design:* **replaced** by [the eye box design](2026-12-19-eye-box-design.md) of 2026-12-19 and [its changes](2026-12-24-eye-box-basler-changes.md) of 2026-12-24. In short, one shielded box in the booth:
1. makes the 500 or 1000/s pulse that starts both eye cameras, and on every 5th or 10th of those pulses starts five behavior cameras;
2. records for every pulse the barcode's level, and what each eye camera did at it;
3. sends the left camera's exposure to the sync box as a light pulse on a fiber, and gets the barcode on another;
4. sets the eye lamp's level, below the sealed cap, and switches the behavior cameras' lamps, all under welfare item 2;
5. feeds the motors through a relay that is open while recording (welfare item 4), and reads the setup number;
6. talks to the tracker's PC over a pair of fibers of its own.

What stood here until 2026-12-25 (levels up to 15 V for the Baumer, a copper path to the sync box's GPIO26 through an isolator, the lamp's level "once at setup and never during a session") no longer holds.

### 3.4 Motors and mounts

- **Motors** (Motors §7.5, option A): one sideways slide carries both cameras; one braked focus slide per camera. Height by hand, in slots. The lamp never moves. Power is cut by relay while recording. A move needs a person at the rig to confirm it, and stops at hard ends.
- **First buy one slide**, and test it and one lamp (Motors §7.6). **If the lamp fails the test:** lamp on a hand-locked plate and focus motors only, the PI's fallback.
- **Two keyed positions:** direct view and stereoscope. One plate holds cameras, slides and lamp, and drops onto pins in either place. The stereoscope shows only ±12°, which the lamp covers (P1 at most 44° from the cornea's center, against its edge at 49°; Cameras §7.1 formula, ARITHMETIC). The lamp's centerline clears the near mirror by only 4.8-6.1° (optics drawing §5), so the beam's edge may strike the mirror: check in the mock-up.
- **Every position has a setup number**, read from a keyed plug on the plate. Settings and calibration maps are saved under it. A new number means recalibrate. *Amended, eye box design: a contact in each position's pin block codes the number, and the box reads it.*
- *Amended, eye box design:* the relay and the slides' controllers sit in the eye box, which refuses to close the relay while a session is open. The brakes hold without power. The plate, and each camera's body on it, are insulated.
- **One eye alone** (round 6): in direct view, a flat filter that blocks visible light and passes 850 nm, in front of one eye **[call]**. The animal sees nothing through it; the camera still sees the eye. Its effect on P1 and P4 is checked on the model eye.

### 3.5 Computer, network, model eye

- **PC:** Linux, its own machine. Needs 8 or more fast cores; slots for the camera's card and the USB card; four fast drive slots for video, two filled; a **direct 10-gigabit fiber link to the task PC**, no switch between and no electrical path from the rig's PC to the task PC (PI, 2026-12-13), and a **10-gigabit port to the lab**. That is more than an ordinary desktop's lanes, so a workstation board. A second system drive holds Windows for OpenIris. *Amended, eye box design: the camera's card is a capture card with one coax for each eye camera, while the Basler pair is the tentative choice; and the control link's adapter takes a USB port.*
- **Video storage** (PI, round 15). Fast drives in the PC hold the day: one 8 TB drive per camera, 4.4 hours at full size. **The drives are 4 TB per eye (PI, 2026-12-13), so half that: the full-size hours here are for bursts, and a session records condensed.** After the session each one-minute file is compressed **without any loss [call]**, so a re-run gives the same answer; copied to the NAS; read back, unpacked and compared with the original's checksum; **and only then removed from the PC.** Nothing is compressed or copied during a session. A second pair of drives doubles what the PC holds.
  **Amended 2026-12-25 (PI):** the drives are **8 TB per eye**, not 4. During a session the rig keeps every 4th image, and besides it the images around blinks and losses and the regular checks. Each recording ends with 30 s in full, not 2 minutes, held in memory. After the session it makes a small lossy copy, which is what stays for good, and sends the measurements first and video later. The two drives make one volume; if one fails, that day's video of both eyes is lost, and the measurements lie on another drive. An 8-hour day then fills about 7.1 TB an eye (ARITHMETIC, 1200 × 478 at 1000/s, 21 % of the time lost to blinks, ASSUMED). This holds wherever this page says 4 TB or 2 minutes at the end: here, in §3.6 and in §4's table of files. [Version 2 of the files, Part 2](2026-12-23-files-v2-design.md).
- **The NAS does not exist yet** (it is planned). What the tracker needs from it: **about 16 TB a week for condensed video, which sessions record, and 71 for full, which is for short bursts only** (§3.6, PI 2026-12-13), a 10-gigabit link, and 0.3 GB/s of writing and reading together. **If it isn't there, the PC keeps every file and warns; nothing is deleted.** Full video (bursts only) then fills the drives in one 4-hour day; condensed, the video of sessions, in about five.
- **Model eye:** Ocular Instruments OEMI-7, used in both papers. It shows **one extra reflection real eyes lack** (Ressmeyer 2026). A stepper turns it by known small steps (theirs: 0.54 arcmin). A second, printed target with pupils of known size checks mm.

### 3.6 Order list

The PI buys; agents never order. $ unless marked; €1 = $1.15 ASSUMED. **Nothing here is ordered yet.**

**Does not depend on the camera**

| Item | Cost | Price basis | Before ordering |
|---|---|---|---|
| LED; wide lens; tube, baffles | 250 + 100 + 100 | ESTIMATE, no current price found | mock-up |
| LED driver with supply; second current limit | 423 + 40 | S0 §7.10, 2026-09-27; ESTIMATE | with the lamp |
| Cap filter, 25 mm | 126 | S0, for OD 1.0 | strength from the meter reading |
| 2 lens filters, 850 nm | 481 | search text | thread follows the lens |
| Eye box | 150 | ESTIMATE. *Amended, eye box design:* **no longer enough.** Not priced yet: the shielded enclosure, a certified supply of about 100 W with its small shield, the filtered feed-through, two boards, fiber parts, the keyed connector and its cables | the PI orders, after the plan's Task 28 |
| 3 slides, 3 controllers, brakes, relay, brackets | 519 + 435 | Motors §7.5; the slide's page shows two prices; rest ESTIMATE | one slide first; check it carries the camera |
| Plates and pins, two positions | 350 | ESTIMATE | after the mock-up; holes follow the camera |
| Tracker PC (workstation); Linux and Windows drives | 4,000 + 200 | ESTIMATE | nothing |
| Direct 10-gigabit fiber link to the task PC: two SFP+ cards or ports, two modules, one fiber (PI, 2026-12-13) | not priced | not in the totals below | which ports the two PCs have |
| 2 fast video drives, 8 TB | 3,300 | [price-tracking page, $1,649.99](https://www.maxmybuild.com/storage/nvme-ssds/wd-black-sn850x/8tb) | not needed for the bench |
| Model eye; stepper and driver; eye card | 750 + 200 + 100 | [maker's page](https://ocularinc.com/ocular-imaging-eye-model.html), search text; ESTIMATE | nothing |
| **Total without cameras** | **about 11,520** | about 4,370 read on a page, 7,160 estimated or search text | |

**With each camera** (pair, card, cables, power, lenses, rings)

| | Cameras | Card, cables, power | Lenses, rings | **Set** | **Whole tracker** | With a Blackfly pair as well |
|---|---|---|---|---|---|---|
| Baumer | 4,463 | 691 | 1,720 | 6,874 | **about 18,400** | about 19,590 |
| Emergent, any of the three | **quote** | 691, as the Baumer (ESTIMATE; the HR needs an SFP+ card, the HB a dearer 25-gigabit one) | 1,720 | 2,411 + quote | **about 13,940 + quote** | about 15,130 + quote |
| Basler | 2,804 | 1,496 | 1,180 | 5,480 | **about 17,000** | about 19,920 |
| Blackfly alone, 500/s | 722 | 470 | 1,720 | 2,912 | **about 14,440** | |

- The round 12 plan has a Blackfly pair beside the fast one, for the comparison and as backup: the last column. It shares the 100 mm lenses with the Baumer or Emergent, not with the Basler, so **the Basler's lower price disappears**.
- Bases: Search 2 §5 and S0 §7.1 (read 2026-09-27/28). The Basler's prices are search text, its cables and rings ESTIMATE. All before tax and delivery; none is a quote.
- **Not included:** the NAS, and a 10-gigabit link to it; a light power meter (about 1,900 new, ESTIMATE, if the lab has none; **the cap cannot be set without one**); the voltage box (604, low priority); a spare camera; the behavior cameras' move to 940 nm. All this replaces S0 §7.1's eye-tracker rows.

**Space for video** (example camera, 1000/s, 4 hours a day, 5 days a week; ARITHMETIC, before compression). **The Full row assumes full video for whole sessions and is now for bursts only: real sessions record condensed (PI, 2026-12-13). The drives are 4 TB per eye.**

| | A day | A week on the NAS | Copy at 1 gigabit | Copy at 10 gigabit |
|---|---|---|---|---|
| **Full** | 14.3 TB | **71 TB** | 36 h: **does not finish overnight** | **3.6 h: finishes** |
| **Condensed** | about 3.2 TB | **about 16 TB** | about 8 h: finishes | under 1 h |

- **For the cameras chosen, a Blackfly pair at 500/s (PI, 2026-12-19), plan on about 0.37 TB an hour, 7.5 TB a week for each rig** (720 × 540 at 8 bits, both eyes; 4 hours a
  day, 5 days a week; ARITHMETIC, before compression). In it: 4 minutes in full a session, the blinks reckoned below, the images kept as a check
  whatever the tracker sees (2 s a minute, 1 in 50), and the measurements. The table above is for 1000/s and leaves the check images out. The hours are assumed, and an
  animal that loses the signal more often costs more: full video is 1.4 TB an hour.
- A night is 14 h; links at 0.11 and 1.1 GB/s (ASSUMED). At 10 gigabit the rest must keep up too: compressing, the NAS writing, and reading back to check, each at 0.28 GB/s or more. At 1 gigabit, compression would have to shrink full video 2.6 times.
- **What compression saves is unknown until real images are tested.** It depends on noise: if the noise is 2 brightness steps, nothing lossless can do better than about 2.6 times; at 4 steps, 2 times (ARITHMETIC).
- Condensed assumes 10 blinks a minute, 0.25 s each with 0.5 s kept on both sides. Primates average about 7, with a wide spread ([Tada 2013](https://pmc.ncbi.nlm.nih.gov/articles/PMC3669291), search text). Lost stretches come on top. Measurements and patches add 0.2 TB a week.

### 3.7 Later: a second lamp above the screen

Not built. It would bring back the upper corners. What is left open for it: the sample's lamp number, and room on the direct-view frame. What we already know: the light at the eye adds, so both lamps together must stay under §3.2's cap; and **the two can hide each other**. Where the upper lamp's P1, nearly a hundred times brighter than a P4 (Wu 2023), lands on the lower lamp's P4, the precise signal is lost. In a simple two-mirror model that happens halfway between the lamps' directions:

| Upper lamp (25° up; 5 mm pupil; ARITHMETIC) | P4 blocked | Precise signal within 10° |
|---|---|---|
| Centered | 4-6° wide, **straight ahead** | 88% |
| 20° to one side | same size, about 10° to that side | 96% |
| 30° to one side | same size, about 15° to that side | all |

**Start from 20-30° to one side,** ray-traced and tested on the model eye first: this model ranks layouts and predicts no eye.

## 4. Software

### 4.1 Pieces

| Piece | Does |
|---|--------|
| `camera` | One interface: facts, open, set, arm, next image (pixels, frame number, camera time, line state), stop. Knows nothing about eyes |
| `finder` | One image in, one measurement out. No files, clock or threads |
| `validity` | Good or not, and why; blinks; lids. Never guesses a position |
| `pair` | Joins the two eyes by pulse count. Waits at most 0.5 ms for a late eye, then sends one |
| `send`, `record`, `copy`, `preview`, `control`, `clock`, `eyebox`, `motors`, `volts` | §3.3, §3.4, §5. None may slow the path above |
| `retrack`, `compare` | The same finder on saved video or patches; the four pass tests as a report |

**Back ends, in order [call]:** simulated and file player; then **Aravis**, an open library that covers the Baumer and the Blackfly (its author added this Baumer model to its tests on [2026-11-22](https://github.com/AravisProject/aravis/commit/a4e9559a)), so the bench can start on either; then the chosen camera's own library, if it needs one. The Basler and, as far as we know, the Emergent do.

### 4.2 Threads, and the time for one image at 1000/s

Per eye: one receive thread and one finder thread, each on a reserved core at real-time priority. Shared: pair-and-send; one writer per drive; preview; control; clock. All memory is allocated before the first image. The finder always takes the **newest** image; a skipped one is counted, saved as video, marked "late" live, and found afterward.

| Step (one eye; period 1 ms) | TARGET, median / 99.9% | Basis |
|---|---|---|
| Exposure, middle to end | 0.5 ms | fixed |
| End of exposure to image in memory | 1.2 ms or less | example camera, §3.1 |
| Find | 0.4 / 0.7 ms | 0.24 ms for a smaller image on a laptop (spike §7.2), scaled to 0.37 |
| Pair, pack, send, arrive | 0.2 / 0.8 ms | none |
| **Middle of exposure to wl-xcon** | **3 / 5 ms** | sum, with room |

### 4.3 The finder

Written from papers: Ressmeyer 2026 (stages), Wu 2023 (spot fitting), general literature. Steps for each image:
1. Shrink 4×; find the dark pupil within 1 mm of where it last was, if the image before showed it and P1; if that gives no pupil with a saturated P1 patch beside it, try the six best dark places of the whole image in turn, each clear of those before it, and take the first such pupil, else the first pupil, else none (XY-091). A dark corner, a band or a pupil-sized shadow is then passed over.
2. At full size, find the pupil's edge along rays; drop rays crossed by a lid or a reflection; fit an ellipse.
3. **P1:** the brightest small spot of the right width and roundness, within reach of the pupil and of where it last was. With one lamp there is no second P1 to check it against, so a glint on a lid or tear that passes these tests is the main way to be fooled (§12). P1 is told by its patch of full pixels. **Where no such patch is within reach**, a small round spot brighter than the eye's own light by its contrast is P1 only if it is at least half as bright as P1 was when last believed, or P4 has dimmed with it as when the lamp is turned down, and has a good, dimmer P4 of its own where one should be or lies within 0.12 mm of where P1 was in the image just before, from the pupil's center: so neither P4 nor a dim reflection near its place is taken for a hidden P1 that was seen before. P1 also lies within 0.05 mm of the middle of its full pixels: a patch where it does not, as when two reflections share it, still counts as a spot that could be P1, and if it is the one chosen there is no P1. Nor is there with more than eight patches of full pixels, those on a lid counted (XY-134). The console says when a tenth of the images have such a P1, before it is lost. **Two spots that could each be P1** are told apart by which has a good P4 where P4 should be (8 noises or more, and well fitted); else, unless both have the same P4, by which is clearly where P1 was in the image just before, if that one was believed. **Else there is no signal, for as long as both are there: no guess between two** (the PI, 2026-12-23). A wrong spot with full pixels that is the only one seen is taken, and its place followed (XY-123). The console says so and what to do. A second spot within about 0.5 mm of P1 has P1's P4 in its search too, so with P4 in view there is no signal beside it.
4. **P4:** predict its place from P1 and the pupil's center, using a small per-animal model learned in setup. Look only within 0.3 mm of it, and not on the upper lid nor within 0.10 mm below its edge: a lid is brighter than P4 (XY-110).
5. **Fit** a round two-dimensional bell shape plus a tilted background to each spot (7 × 7 pixels for P4 at the example camera's 30 µm; saturated pixels left out for P1), with a fixed number of steps. Give position, height, width and misfit. P1 is also fitted as the lamp's square die, blurred by a bell, by at most 20 damped steps (Levenberg 1944, Marquardt 1963), and the better fit of the two gives its place (its height is always the bell's, which the lamp's warning compares): a round bell places a sharp, full square 0.1 to 1.1 arcmin off (XY-037).
6. **An eye that turns during the exposure** draws P1 and P4 out into streaks. Where nothing at rest fits P1 well, it is fitted as its shape at rest spread evenly along a short straight line, and P4 along the same line; both are then placed where the eye was at the exposure's middle. P4 must be 2.1 to 3.5 times as long as P1 (2.6 by Wu 2023's movements), or it is not taken. A P1 that did not move by at least half its length since the image before is no streak: two reflections side by side at rest are as long, and are refused. With more than two spots in one image that would need such a fit, no P1 is given: each takes long. The widths' limits (§4.4) are of the spot at rest, the streak taken out. The files have no mark that says "moving" (XY-044).

The patch size and the limits in §4.4 come from the spike's synthetic eyes (§7.3-7.4: 6, 9 and 20-28 pixels of 16 µm) and are re-set on the bench.

**Pupil in mm:** the ellipse's long axis × mm per pixel (from a ruler target at the focus position). The long axis does not shrink when the eye turns, to a first approximation, so it needs no gaze angle. The file keeps the whole ellipse for a fuller correction offline. **Lids:** where the upper and lower lid cross the vertical line through the pupil's center, in mm from that center; blank if not seen.
**Torsion:** not built, not shut out: the sample has an empty field for it, and the iris stays in view.

### 4.4 Good, not good, and blinks

Each eye, each sample: **good**, or **blink, P1 lost, P4 lost, pupil lost, late, not believable, no image**. Losing one eye never loses the other.
- **Blink:** the image says so: lid opening shrinks, or the pupil is covered from above, within a few images. Not "P4 is gone". Live, the mark starts at the first sign; it cannot know the 50 ms before. The file adds exact marks 50 ms before and 80 ms after (wl-xpreproc's rule).
- **A lid that rests over part of the pupil** keeps the fine signal while P1 and P4 are clearly seen (PI, 2026-12-21; XY-020; welfare item 3). *Clearly* is: both pass every limit they always have; and for 10 ms (the wait that ends a blink), counted anew when the blink begins, the lid has not fallen as a blink's does, has been above the pupil's middle, and has been 0.15 mm (P4's margin at the pupil's edge) or more above P4, even if it were to fall as far again as in the last 10 ms. The coarse signal, whose pupil the lid hides, is then *pupil lost*. Otherwise both stay *blink*. So a lid coming down slowly can leave fine good until it nears P4, and a lid going up can bring it back before the eye is all open.
- **P4 lost:** too dim, too wide, narrower than any P4 can be (a hot pixel or a speck of noise; start: 0.015 mm, XY-090), longer one way than the other by more than noise makes it (two peaks fitted as one put P4 between them; start: 0.016 mm, which is two like peaks 0.032 mm apart; a P4 that moved half its length since the image before is a streak, and kept), poorly fitted, too near the pupil's edge (start: 0.15 mm) or within 0.4 mm of P1. Distances are in mm at the eye, so they hold for both cameras.
- **Not believable:** P1 − P4 moving faster than an eye can (start: 0.12 mm/ms, about 1000°/s, ARITHMETIC). After 10 ms or more without a good value almost any place could have been reached, so the first one waits for the next image to agree with it: one image more of an ordinary blink or loss. The next must come less than 10 ms later, so while images keep coming 10 ms or more apart there is no signal: "Give no eye position" (the PI, 2026-12-24), because such gaps mean that something is wrong with the rig. wl-xeyes has no map, so wl-xcon adds the test in degrees: off the screen by more than 2°. Both are wl-xpreproc's placeholder limits.
- A refused position is never sent as a position. The file keeps it, marked.

### 4.5 Coarse signal, saccades, settings

- **Both signals on every sample.** wl-xeyes sends P1 − P4 and pupil − P1, each with its own mark. **wl-xcon joins them**, since it holds the maps. While both are good it keeps their average difference over the last 0.5 s; when P4 goes, it shifts the coarse gaze by that, so there is no jump; it returns to P4 after 50 ms of good samples **[call]**. Past about 10°, coarse gaze decides landings only; holds and small movements need the precise signal (PI). *Amended 2026-12-25 (PI): while the precise signal still swings after a saccade, gaze goes by the coarse one. A hold is judged on the coarse one wherever the precise one is missing, in a window widened by that eye's coarse noise, past 10° too; other judgments of small movements still need the precise one ([the contract](../../contracts/joining.md)).*
- **Saccade starts are found in wl-xcon, both rules [call].** The screen can change only at a refresh, and wl-xcon reads all new samples once per refresh, so finding them in the tracker would gain nothing. wl-xcon also holds the map and the detector matched to offline analysis.
  - *Sure:* today's detector, fed every sample. It needs 8 samples, which at 1000/s is 8 ms, half the time it was set for, so its sample counts must be re-set with wl-xpreproc.
  - *Fast:* 3 samples running above a speed (start 60°/s), or 2 past a line. False starts are counted and shown. Answers are always scored by the sure rule (PI).
- **Settings** are suggested from a few seconds of video; a person accepts. Saved per animal, setup and speed. A switch turns on automatic adjustment, which acts only between trials **[call]**. Every change is logged with time, old and new value, and who or "automatic".

## 5. Interfaces

**Live signal.** wl-xcon owns the format; both trackers fill it. Fixed-size binary messages over plain UDP on the direct cable **[call]**. Each message repeats the last 4 samples, so a lost one costs nothing. wl-xcon empties the queue once per refresh (at most 32 samples) without allocating. Measured against ZeroMQ on two PCs before wl-xcon's transport record (ADR-0003) is amended.

| In each sample | wl-xeyes | OpenIris, through wl-xcon's adapter |
|---|---|---|
| Format version, tracker and version, setup number, settings number | yes | name only |
| Pulse count; gap since the last | yes | frame number |
| Mid-exposure time on wl-xcon's clock, and its error; time sent | yes | absent: arrival time, labeled so |
| Barcode state | yes. *Amended, eye box design: "unknown" with cameras that cannot read it; the box's reading is never put here* | no |
| Per eye: validity, reason, who says so | measured | "inferred"; never "blink" |
| Per eye: P1 − P4; pupil − P1; lamp number (always 1 for now); confidence of each | yes | computed from its positions |
| Per eye: pupil mm, lids, torsion (empty) | yes | pupil in pixels |

**Clock:** the two PCs trade time messages ten times a second; the quickest exchanges give the offset and its error. Camera time is tied to PC time by the quickest image arrivals, and checked against the exposure pulse.

**Control:** ZeroMQ request and reply with msgpack (ADR-0003). wl-xcon sends: what can you do; open and close session (number, animal, folder); speed; lamp level; full or condensed; suggest, accept, set; automatic on or off; apply at this trial boundary; run the check; move (needs a person at the rig). The system starts the program with the PC and restarts it if it stops.
**Pictures:** 5 per second per eye, shrunk, from a copy, with the found points as numbers so the console draws them. One eye at full size when enlarged. Browsers talk only to wl-xcon.

**Files,** in the session's folder under `xeyes/` (name to be agreed with wl-xpreproc):

| File | Holds |
|--|---------|
| `live.bin`, `live.json` | Every frame, every measurement, fixed rows: pulse count; each camera's frame number, camera time and PC lab time; **barcode state on every frame** (*amended, eye box design: with the Basler pair it is the box's, kept once for each pulse, in version 2 of the files*); all of §4. Never changed after closing. The `.json` names each column, unit and clock |
| `patches.bin` | 24 × 24 pixels around P1 and P4: about 8 GB/h at 1000/s (ARITHMETIC). Lets spots be refitted for a whole session when the video is condensed **[call]** |
| `video/` | Raw one-minute files, each with first and last frame, start and end lab time, clock state, checksum, full or condensed; compressed after the session (§3.5). **Full:** everything. **Condensed:** 2 minutes at the start, 2 at the end, and every blink and lost stretch with 0.5 s around it; and, that nothing the tracker sees has a part in, one image each 100 ms and 2 s of each minute (PI, 2026-12-13; [the files' contract](../../contracts/xeyes-files.md#video) has the settings) |
| `settings.jsonl`, `events.jsonl` | Changes; clock-sync state; drops, temperatures, restarts |
| `improved/<n>/` | A re-read trace: same columns, with the program version, settings and input used. Never replaces `live.bin` |

**The switch: full or condensed,** on the console, set for each session and logged. **Real sessions record condensed video; full video is for short bursts in testing and development, chosen on the console (PI, 2026-12-13).** The console's default for a session is condensed. During a session a person may go from full to condensed; what is already saved stays.

**Voltage copy (low priority):** gaze, pupil, per eye, through the ACCES box S0 chose. ACCES publishes [Linux code](https://github.com/accesio/aiousb-linux); support for this model is UNVERIFIED. Built last. It sends P1 − P4, so wl-xpreproc's matcher can find it. Without it, barcode, exposure pulse and lab time still place the file.

**What each neighbor must change**

| Who | What |
|--|---------|
| wl-xcon | The sample format and reader; per-eye validity; OpenIris adapter; joining; fast rule; a 50 ms wait before scoring an answer; pause and restart; console pages; warn when a task's targets lie past the farthest dots where P4 was seen at that background brightness. Documents: S0 §7, S5, architecture, ADR-0003, the EYE decisions |
| wl-xpreproc | A reader for `xeyes/`; a second raw definition for pupil − P1; rules in ms where they count samples, for 1000/s; its search for OpenIris's file name |
| wl-sync | Test 1000 edges/s on GPIO26 (its text assumes about 500); confirm the eye box on the barcode output; note that eye cameras are now started by the eye box. *Amended, eye box design: exposure and barcode go over two fibers; [the asks](../../asks/wl-sync.md)* |
| wl-xcamacq | No eye cameras. Behavior cameras, lamps and filters to 940 nm. *Amended, eye box design: now wl-xspectator. The box gives its five cameras trigger, barcode and power, and drives its lamps' flash and mode lines; [the asks](../../asks/wl-xspectator.md)* |
| wl-stack, wl-orchestrator | A setup recipe and lab-time service for this PC; **the NAS's size and link (§3.5)**; the repository's address |

## 6. What the console shows

- **Always:** a small picture of each eye with pupil, P1 and P4 drawn on; percent of samples lost in the last 10 s, per eye; precise or coarse; rate; age of the newest sample. Click to enlarge.
- **Setup:** choose animal and position, and load its settings; focus and sideways buttons with a sharpness bar (locked while recording); lamp level (choices only, none above the cap exists); brightness of P4 against its noise; suggested settings, accept or drag; "ready" with reasons if not.
- **Calibration:** Calibration's tab, plus which dots each signal covered, and a warning when a task's targets lie where gaze is lost.
- **Session:** lost-sample count by reason; false saccade starts; settings changes and "recheck the calibration"; automatic-adjustment switch; video switch, full or condensed; hours of video the PC can still hold, in each; files waiting for the NAS; images dropped.
- **Daily check:** noise, P4 brightness and lost samples today against this animal's past days, marked when outside its usual range; model-eye check, 3 minutes, with its history; last light-meter date.

## 7. When something fails

| Fault | What happens |
|---|--------|
| One eye or camera lost | Other eye carries on; warning; lost camera reopened between trials |
| Dropped or late images | Counted and marked; never filled in. Over 1% in 10 s warns |
| Program stopped or frozen | **Pause between trials, restart, carry on by itself**; next central fixation checks drift and warns (PI). In a trial, wl-xcon's existing lost-signal rule applies. After 3 restarts in 10 minutes, stay paused and say so **[call]** |
| Link cut | Same as stopped. Recording goes on |
| PC drives nearly full | Warned before the session starts, with the hours left, and again at 1 h. At 10 minutes left, full changes to condensed by itself, and it is logged **[call]**. When nothing fits, video stops, patches next; measurements never. Trials are not paused |
| NAS missing, full or slow; a copy that does not match | Files stay on the PC; warn; try again. **Nothing is deleted** until its copy is checked |
| Bad setting | Values outside limits are refused. If lost samples double after a change, offer the old values |
| Lamp off or dim | Seen as P1's brightness falling; warn. The program never turns a lamp up to compensate |
| Cameras out of step | Vergence marked unusable; each eye alone stays good. *Amended, eye box design: also while it is unproved which pulse an eye's image belongs to. Trials go on and are scored, the samples are marked, and the eye is started again between two trials; if that fails, the session pauses and a person decides (the PI, 2026-12-25)* |
| *Amended, eye box design:* the eye box is not heard | The motors' relay opens after 1 s. Pulses go on. The lamps go dark after 60 s, and a person confirms again |
| *Amended, eye box design:* the eye box restarts in a session | Lamps dark at once. Within 60 s the tracker takes the session up again, never above its own level, and starts the pulses; the gap is recorded and warned of. Motor power stays off until the session ends |
| *Amended, eye box design:* the setup number changes in a session | A fault, and a warning |

**For the PI's welfare review before any animal, as numbered items:**
1. The automatic pause and restart.
2. The lamp: working level (0.88 of the human limit at most; *amended, eye box design: 70 W/m² for the eye lamp, and all lamps together under the same limit*), fixed cap, meter reading before any animal, who may open the cover. *Amended, eye box design: it covers the behavior cameras' lamps too, which stay dark in every session until the PI has seen their light at the nearest place the eyes can reach.*
3. The blink wait: reward comes 50 ms later, and a trial can end as "blink" with neither reward nor error.
4. The motors near the face: power cut while recording, a person's confirmation at the rig.

## 8. Passing: ours against OpenIris

**Same images through both programs**, from a Blackfly pair at 500/s (not ordered until the PI says so; without it this comparison cannot be done), in the rig's mount with our lamp. OpenIris records while it runs; ours reads that video. If OpenIris's video is not raw, or cannot be read, we record and OpenIris reads ours (**both UNVERIFIED: first bench job with the Blackflys**). Someone outside our tracker work runs OpenIris.

The PI accepted these numbers, in one animal (round 14): 3 sessions of 30 minutes. **Caution:** eyes differ in P4 brightness, lids and pupil size, so repeat one session in the second animal before trusting its data.

| Test (round 3) | Pass |
|---|--------|
| 1. At least as steady | Noise above 200 Hz in fixation, each axis, each eye: no more than OpenIris's on the same video. Separately, the chosen camera at or below 0.39 and 0.44 arcmin |
| 2. No constant offset | Middle difference in P1 − P4 within 1 arcmin at every dot; scale within 1% |
| 3. At least as many usable samples, eye open | Our percent usable is no lower, within 10° of center, where a person judging images calls the eye open |
| 4. Blinks judged from images | 200 blinks marked by two people who do not see either program's answer: 99% caught; at most 1% of samples inside blinks called good; at most 1 false blink in 10 minutes |

**Until it passes:** training yes, data to be analyzed no (PI). **If it isn't ready:** the PI judges then. **After the pass:** the Blackfly pair, if bought, stays on its own keyed plate as the live backup. Once a quarter it is mounted and calibrated on the model eye under Windows **[call]**. A map never carries over between trackers. Passing on Blackfly video does not prove the fast camera; stage 2 does that.

## 9. Testing, in stages

Dates and durations are ESTIMATES. Each gate is go or stop.

| Stage | Work | Go only if |
|---|---|---|
| **0. No hardware**, December-February | Simulated eyes: lids, lashes, lid glints, tears, the model eye's extra spot, jitter, dim P4. A whole wl-xcon session from simulated *images*. Faults injected: killed, frozen, link cut, disk full, images dropped | A simulated session runs end to end; finder within 0.02 pixel of truth at P4 brightness 24 times the noise, or the best fit possible there (*corrected 2026-12-12:* the best possible there is 0.037 pixel with equal noise everywhere, about 0.045 with P4's own photon noise, so the second half of this rule is the one that applies, ARITHMETIC); every fault handled; 8 h at full rate on a lab Linux PC; a file compressed, copied, checked and restored bit for bit |
| **1. Bench, one camera or more**, about 3 weeks: the borrowed fast one, or the Blackflys | Lamp: light meter, cap, P4 brightness, evenness, parallel beam. One slide. Barcode and pulse levels on a scope. The borrowed camera's tests (§3.1). Compression on real images. With the Blackflys: OpenIris installed and its video read | Model-eye P4 at least 24 times the noise at 1 ms and a safe level (*2026-12-12:* 24 is short at 30 µm per pixel, §3.1; look for 35); moving the eye sideways shifts the signal no more than 2 arcmin per mm; worst-case light at or under the limit (§3.2); with the Blackflys, both programs read the same video |
| **2. The chosen pair**, about 3 weeks from delivery, by 12 March | Diligence §9.2's tests, adapted to the camera; the first five in three days | Those pass marks. First: no image lost in 3.6 million |
| **3. Full rig, no animal**, about 3 weeks | Both positions; 8 h of tracking, 4 of them with full video, then the night's copy; model-eye steps; light pulse to screen change; welfare items reviewed; darkness check | §1's timing TARGETS met, or the PI accepts the measured ones; PI's welfare approval |
| **4. Animal, training**, by the end of April | Video, calibration, training. First hour of video labeled by hand. Two background levels | Tracks one whole session; blink marks checked by eye |
| **5. Comparison**, May | §8 | All four pass: data may be analyzed |

## 10. Build order

**Can start now, no hardware:** (1) the sample format byte by byte, with golden files both repositories test against, wl-xcon's reader and the OpenIris adapter; (2) simulated eyes, and the lamp's reach ray-traced; (3) finder and validity; (4) simulated camera and file player; (5) files, agreed with wl-xpreproc, and its reader; (6) sending and clocks between two lab PCs; (7) a full-rate writing test, 8 h, and the compress-copy-check step; (8) joining and the fast rule in simulation; (9) console pages, after mock-ups; (10) faults and restart; (11) `compare`. 1-4 first: they make a full simulated session possible.

| Waits for | Work |
|---|---|
| One bench camera, its lens, the lamp | First camera back end, lamp tests, compression on real images |
| Makers' answers, then the PI's choice | The pair, its card and lenses, eye box levels, stage 2, final plates. *Amended, eye box design: the box no longer waits; its logic and boards are built for the tentative Basler pair by [its plan](../plans/2026-12-25-eye-box.md), and ordered by the PI* |
| Blackfly pair | OpenIris rehearsal and comparison |
| The NAS | Copying; full video for more than one day |
| Model eye | Precision, daily check |
| A pass | The voltage copy |

Building all of it: about 13-16 weeks (ESTIMATE: the spike's 7-10 weeks plus the cameras, motors, lids, and video handling), **and 1-2 more if the chosen camera needs its maker's library.** Waiting for the choice costs nothing until 29 January (§3.1). Mid-December to the end of April is 19. **If time runs short, cut in this order:** voltage copy, motors (by hand), automatic adjustment.

## 11. Repository, language, license, clean room

- **Repository** `wl-xeyes`, public, with its own CI. **Language:** C++20 for everything that runs; Python for tests, simulation and `compare`. The slow numpy version is the judge the C++ is checked against (spike §6.2).
- **License:** Apache-2.0. Aravis is LGPL-2.1-or-later: used as a separate, unmodified library, optional at build. A maker's library, if one is needed, stays optional too, and labs download it; terms read so far only for Baumer's (Diligence §1.2). Each needs the PI's yes in a license record, as ADR-0004 requires for wl-xcon. Others: ZeroMQ, msgpack.
- **Clean room, absolute.** No one who writes wl-xeyes opens OpenIris or OpenIrisDPI code, wiki, README or tutorials. `CLEANROOM.md` lists each method choice, its paper, who read it and when. Whoever installs OpenIris works in separate sessions and reports only results. To be listed on day one: wl-xcon's `eye.py` and `docs/research/openiris-dpi.md`, and wl-xpreproc's `ohdpi.py`, hold facts about OpenIris's message and file taken from its source or client. They are used here for the adapter only, never for the finder.

## 12. Risks, worst first

| # | Risk | Earliest cheap test |
|-|-----------|-------|
| 1 | **P4 too dim or too jittery on real eyes**, above all with small pupils on bright backgrounds. One lamp near the limit helps (§3.2). OpenIris would suffer too | One bench camera, the lamp, model eye: days. Only an animal truly answers |
| 2 | **The lamp does not fit** between screen and camera, gives less light than calculated, or is uneven across both eyes | Cardboard mock-up: now, free. Then one lamp and a meter |
| 3 | **Time:** three large builds at once, and **the camera is open**: answers, a loan and a choice by 29 January, over the holidays | Send the makers' questions now. Fallback: Blackfly pair at 500/s, ordered by 12 February. *Amended, eye box design: a Basler pair is the tentative choice (§3.1), and the box's plan does not wait for the order* |
| 4 | **Blinks and glints marked wrongly on real eyes**: rewards for false positions. One lamp gives no second P1 to check against | First hour of animal video, by hand |
| 5 | **Lost images or rare long delays at 1000/s on Linux** while writing 1 GB/s; nothing published for any candidate | Full-rate simulated stream, 8 h: now, at reduced size if the drives are not bought |
| 6 | **The upper corners have no gaze at all** with one lamp: a task that puts targets there cannot run | Calibration shows it; move targets, or §3.7 |
| 7 | **The lens is not sharp at 43 cm**, or the quiet mode is missing or slow | One lens on the bench camera; the makers' answers |
| 8 | **The same-video comparison cannot be done**: OpenIris's video format is unknown | One minute of Blackfly video |
| 9 | **The barcode is read at an unknown moment in the exposure** | Stage 2, test 4; exposure pulses are the second way. *Amended, eye box design: with the Basler pair the box reads it, at every pulse* |
| 10 | **Coarse gaze too poor to score**: it moves 0.2-1° or more as the pupil changes (Kimmel 2012, via S5) | Simulation now; two background levels in stage 4 |
| 11 | **The NAS is not there, or far too small, when full video starts.** Sessions record condensed; full video is for bursts. A month of full video at 4 hours a day, which no session does, would be about 290 TB before compression | Tell whoever plans the NAS now; measure compression on the first real images; the switch |
| 12 | **The sensor in the Baumer and all three Emergents ends one day.** [Sony's page](https://www.sony-semicon.com/en/products/is/industry/global-shutter.html) lists it as available; no maker's end notice was found (Search 2 §3). Low | Ask in writing with the quote; keep the camera interface |
| 13 | **Motors or the cameras' supply add noise to recordings** | Saline test. *Amended, eye box design: a shielded box, the motors without power while recording, and a noise test at the rig that includes the PC's supply, which feeds the eye cameras over the coax* |

## 13. Questions for the PI

None open. The camera is chosen (§3.1). One date to keep: **12 February 2027**, to order the Blackfly pair. *Amended, eye box design: the choice is open again, with a Basler pair as the tentative one (§3.1).*
