# The behavioral comparison's finder cases, before and after their fixes (2026-12-21)

**Simulated eyes only: no number here is a measurement of a rig.** Made by `tools/measure_comparison.py`, the numpy finder
and judge (the judge of the C++ one, which `tests/test_agreement.py` holds to it picture by picture). Fixed seeds: the same
code gives the same numbers on any machine. "Before" is `main` at 9ef9b48; "after" is the commit named in each section,
on branch `comparison-fixes`. The cases are the comparison's (`docs/backlog.md` names each by its XY number).

## C2, a hot pixel taken for P4 (XY-090)

P4 missing (or 4 noises, too dim), one bright pixel 5 to 100 noises high, 0.1 to 0.25 mm from where P4 should be, in a
4 mm pupil, 300 pictures each seen alone. Beside it, real P4s at four brightnesses, 100 pictures each.

| | Before | After (`p4_narrowest_mm` 0.015) |
|---|---|---|
| Pictures with the spike judged a good fine signal | **87 of 300** | **0 of 300** |
| Real P4 good, at 8 / 10 / 24 / 45 noises | 0.51 / 1.00 / 1.00 / 1.00 | 0.51 / 1.00 / 1.00 / 1.00 |

Every spike that passed before was fitted at the fit's narrowest, 0.4 × `spot_sigma_mm` = 0.014 mm (the C++ finder, 400
pictures: 121 passed, each at 0.0140 mm; real P4s of 0.032 mm at 8 to 45 noises were fitted at 0.025 mm or wider). The limit's
reason is in `wl_xeyes/validity.py`: the narrowest P4 any lamp of the design can make is its 1 mm die's image, 16.7 mrad
(design §3.2) at 3.4 to 3.8 mm a radian through the traced eye of `wl_xeyes/reach.py` (Atchison and Charman 2024), 57 to 63 µm
across, which the bell fits at 0.0167 mm or wider at 30 µm a pixel. Real P4 at 8 noises is good in about half the pictures
before and after: that is the `p4_min_snr` limit, unchanged.

## A1, a dark place beside the eye taken for the pupil (XY-091)

A 5 mm pupil drifting 4 degrees and then jumping 1.5, 60 pictures, each found with the one before (as live). Beside it: a
black corner of the picture 4.2 mm square (an occluder); a black band over the picture's lower part, from 4 mm below the
pupil's middle; a disc as dark as the pupil and 3 mm across, 1 mm beyond its edge, all three there from the first picture;
and that disc with a glint of its own as bright as P1, there from the fifth. "Right" is within 1 px of the true pupil.

| Pictures of 60 | Before: right / elsewhere / lost | After: right / elsewhere / lost |
|---|---|---|
| Black corner | 0 / 0 / 60 | 60 / 0 / 0 |
| Black band | 0 / 0 / 60 | 60 / 0 / 0 |
| Dark disc | 8 / 52 / 0 | 60 / 0 / 0 |
| Dark disc with a glint, from the fifth picture | 14 / 46 / 0 | 60 / 0 / 0 |

Every picture right also had P1. The corner and the band are found because several dark places are tried, the disc because
the one with P1 beside it is taken, and the lit disc because the pupil is looked for near where it last was first
(`tests/test_finder.py::test_a_dark_place_beside_the_eye_does_not_take_the_pupil`, each broken in turn).

## G2, a first trigger one camera missed (XY-092)

Not a quantity but a yes or no, from `tests/cpp/track_time_test.cpp` (two simulated cameras with the same file, no
`image_delay_ms`, 200 pictures a second for 1 s, in step). Before: with the right camera's count started 1 or 2 triggers
late, no sample was marked apart, and every row paired two exposures 5 or 10 ms apart. After: from the 32nd picture of the
count on, every sample has flag bit 0 off and is counted apart (`cameras_apart`); with none missed, none is. A camera 1 ms
slower than the other is not apart; one a whole period slower is, since no arrival can tell that from a missed trigger.

## B1 and B2, a sharp full P1 placed off (XY-037)

P1 as the lamp's 1 mm die makes it when sharp: a square 68 µm wide (16.7 mrad at the traced cornea's 4.07 mm a radian),
blurred by a bell, saturated 3 or 30 times over, moved across a pixel in 21 steps, 12 pictures at each (`b2` in the
tool). The worst of the 21 mean errors, either axis; the target is the camera's 0.39 arcmin, 0.031 px at 12.5 arcmin a px.

| Blur, brightness | Found | Before: px (arcmin) | After: px (arcmin) |
|---|---|---|---|
| 8 µm, 3 × full | 0.32 | 0.213 (2.66) | 0.087 (1.09) |
| 8 µm, 30 × full | 1.00 | 0.482 (6.03) | 0.048 (0.60) |
| 15 µm, 3 × full | 0.81 | 0.053 (0.66) | **0.011 (0.14)** |
| 15 µm, 30 × full | 1.00 | 0.392 (4.90) | **0.014 (0.18)** |
| 25 µm, 3 × full | 1.00 | 0.018 (0.22) | 0.006 (0.07) |
| 25 µm, 30 × full | 1.00 | 0.019 (0.24) | 0.004 (0.05) |

P1 is now fitted as a blurred square as well as a round bell, and the better fit of the two taken. At 15 µm of blur and
more it is within the target; at 8 µm, about a quarter of a pixel at the eye, it is better than before but not
within it: a square that sharp and that full has few unsaturated pixels on its edges to place it by. A round P1, 1500 pictures, is
placed as before: 0.0061 px SD either way, before and after. Which pictures give P1
at all ("Found") is unchanged: a small full patch is not always taken for P1, which this does not touch.

## D1, a lid at rest over part of the pupil (XY-020; welfare item 3)

The upper lid comes down over 0.4 s and rests for a second at 1000/s over part of the pupil's edge, P1 and P4 in view below it
(`d1` in the tool).

| Edge hidden | Fine good, before | Fine good, after | Its mean error, x and y | Its SD |
|---|---|---|---|---|
| 30% | 0 of 1000 (blink) | **1000 of 1000** | -0.0003, 0.0004 px | 0.028, 0.027 px |
| 35% | 0 of 1000 (blink) | **1000 of 1000** | -0.0003, 0.0004 px | 0.028, 0.027 px |
| 40% | 0 of 1000 (blink) | 0 of 1000 (blink) | | |

After, coarse is *pupil lost* in the first two. At 40% the lid's edge is 0.24 mm above P4, inside the 0.3 mm the finder looks for
P4 in, and the finder took the lid, which is brighter, and gave no P4: a loss, never a false position (XY-110). **That is closed below.**

**Real blinks, the other way round** (`d1b`): the 29 blinks of five simulated minutes at 500/s, 3175 images with the lid moving or
down, every one a chance to call a hidden eye good.

| | After |
|---|---|
| Images with the pupil's middle covered, called good in fine | **0 of 1181** |
| Images with the lid elsewhere on its way, fine kept | 221 of 3175, at most 19 (38 ms) in one blink (as the branch is now, with XY-110 and weakness A8 below) |
| Their error, SD; the worst | 0.028, 0.026 px; 0.092 px |
| The open eye's in the same runs, SD | 0.027, 0.027 px |

Before, `main` calls every one of those a blink by its rule: it had no way to keep fine while a blink lasts.

## The finder's time, C2, A1 and B1/B2 together

On a development machine that other work shared, not the tracker PC: an Apple M3 Max, 14 cores, 2026-12-23. The two builds
took turns, and each of 1000 different pictures counts by its fastest of 40 passes, which other work slows least
(`tools/measure_find.py --machine dev-mac --against`). Two runs, at a load of about 165 and 43 at their end:

| One eye's picture, finding and judging | Before | After |
|---|---|---|
| Middle | 0.499, 0.479 ms | 0.608, 0.526 ms |
| 99% | 0.656, 0.558 ms | 0.866, 0.733 ms |

About 10 to 20% more, for the square fit of P1 and for finding the pupil by where it last was. The plan's target, 0.4 ms at the
middle, is for the tracker PC, and neither build is at it here.

# The second list: weaknesses A1 to A8 (2026-12-23)

Made the same way, by the same tool. "Before" is 342bdf2, the last commit of the first list; "after" is the commit that adds
each section. These cases are the second list's own A1 to A8: its A1 is not the A1 above.

## Weakness A1, an eye that turns during the exposure

The eye turns evenly while the image is exposed, in four directions, 80 images each (`blur`). Before: each seen alone. After: each with one image before it, 2 ms earlier, in which the eye was 0.6 of the
streak behind, since a P1 that did not move by half its streak is now no streak (I2 below); an eye really on its way is farther behind than that. P1 of 0.10 mm is
1160 degrees a second at the example camera's 0.95 ms. "Worst" is the farthest a good P4 lay from where it was at the exposure's middle.

| P1's streak, P4's SNR | P1 good, before | Fine good, before | P4's worst, before | P1 good, after | Fine good, after | P4's worst, after |
|---|---|---|---|---|---|---|
| none, 45 | 80 | 80 | 0.10 px | 80 | 80 | 0.07 px |
| 0.03 mm, 45 | 80 | 80 | 0.10 px | 80 | 77 | 0.09 px |
| 0.06 mm, 45 | 80 | **17** | 0.21 px | 80 | **80** | 0.13 px |
| 0.08 mm, 45 | **61** | **0** | | 80 | **80** | 0.14 px |
| 0.10 mm, 45 | **15** | **1** | 1.56 px | 80 | **80** | 0.21 px |
| 0.12 mm, 45 | **0** | **0** | | 80 | **80** | 0.25 px |
| 0.08 mm, 24 | 62 | 58 | 1.25 px | 80 | 80 | 0.32 px |
| 0.10 mm, 24 | 20 | 12 | 1.85 px | 80 | 79 | 0.30 px |

What is still lost at 24 is P4 below `p4_min_snr`: its light is spread over a longer line. No mark says that a sample was
taken while the eye moved: that needs a value the frozen live signal does not have (XY-044).

**The finder's time**, 342bdf2 against A1's build in turns, as above, on the same Mac under heavy other work (load 76 and 68):
middle 0.607 and 0.523 ms before, 0.636 and 0.529 ms after; 99% 0.873 and 0.747 before, 1.026 and 0.833 after; the longest 0.978
and 0.829 before, 1.606 and 1.374 after. So the middle costs 1 to 5% more, and the few images that hold a streak about 0.5 ms more.

## Weakness A2, a P1 that fills no pixel

P1's peak set from 120 DN up, of 255; the pupil is at about 41 DN and the iris at 78 (`dim`). 40 images each, each seen alone.

| P1's peak, P4 in view | Both signals good, before | After | P1's worst error, after |
|---|---|---|---|
| 120 DN | 0 of 40 | 0 of 40 | |
| 140 | **0** | **40** | 0.07 px |
| 200 | **0** | **40** | 0.05 px |
| 255 | **0** | **40** | 0.04 px |
| 400 (1.6 × full) | **4** | **40** | 0.03 px |
| 700 and 7200 | 40 | 40 | 0.03 px |

P1 growing dimmer by a tenth from image to image was good down to a peak of 465 DN before (419 without P4), and is down to 131 DN
after, with P4 or without. With P1 hidden and P4 in view, no image of 400 gives a P1, before or after, half of them just after an
image that shows both. A P1 this dim with neither a P4 nor an image before it to tell it by stays lost: nothing in the image says
that it is not P4. The other end, a core over 0.45 mm, needs a P1 of 0.05 mm width 25 000 times brighter than full and so did not come up.

## Weakness A3, two spots that could each be P1

A second spot just like P1 beside it from the first image on, P4 hidden for a second at 500/s and then seen for 100 images (`two`). For a day this
branch chose one by a guess after 50 images; the PI took that away on 2026-12-23 ("give no signal"), and what it did is in "The independent review's findings" below.

| Apart | Coarse good while P4 is hidden, before and now | The true P1 once P4 is seen, before | Now |
|---|---|---|---|
| 0.4 mm | 0 of 500 | 0 of 100 | 0 of 100 |
| 0.7 mm | 0 of 500 | 100 | 100 |
| 1.0 mm | 0 of 500 | 100 | 100 |

At 0.4 mm the second spot's P4 is looked for where the true one is, so P4 does not tell, and there is no signal. At 0.2 mm the two fill one patch, and P1 is lost before and now.

## Weakness A7, a split P4

P4 as two peaks, the second to the right of the first, 40 images each at SNR 45 (`split`). One width is 0.032 mm.

| Apart, widths | Second peak's height | Good fine, before | After | Fine is off the first peak by, arcmin |
|---|---|---|---|---|
| 0 (an ordinary P4) | - | 40 of 40 | **40** | 0.3 |
| 1 | the same | 40 | 40 | 6.2 |
| 1.25 | the same | 38 | 12 | 7.6 |
| 1.5 | the same | 2 | 0 | 8.7 |
| 1.5 | half | **40** | 16 | 4.8 |
| 2 | half | 3 | 0 | 4.8 |
| 2 | a third | **39** | 19 | 2.7 |

**Two peaks one width apart or less still pass**, up to about 6 arcmin off: that near, two bells look like one that is a little wide.
How far from round P4 is comes from one more linear step after its fit. Noise alone makes a round P4 long too, the more the dimmer it is, so
the limit has a part for it: of 300 round ones at each of SNR 8 to 180 and widths 0.028 to 0.038 mm, the longest 1 in 100 was 0.035 mm at
SNR 8, 0.016 at 45 and 0.012 at 90. A streak is long too, so a P4 that moved is kept: in simulated movements of 1 to 16° (peaks 156 to
600°/s, 500 and 1000 images a second) all 2412 images had a good fine signal; without that rule 5 of the 267 of them tried did not.

## XY-110, a lid just above P4 (welfare item 3)

P4 is no longer looked for on the upper lid, nor within 0.10 mm below its edge. `d1` at 40% of the pupil's edge hidden: **fine good in 0 of
1000 images before, 990 after** (the 10 are those right after the lid came to rest), 0.0004 px off on average, SD 0.028 px. 30% and
35% are as they were. In the blinks of `d1b`, a fine signal while the pupil's middle is covered: **0 of 1181** as before; kept with the
lid elsewhere on its way: 221 of 3175, at most 19 images (38 ms) in one blink, 0.092 px off at worst (251 and 20 before weakness A8's wait). A lid nearer to P4 than
0.15 mm is a blink still, by the rule of XY-020, which this does not touch.

## Weakness A4, focus

The same eye with more and more blur, its light the same, 100 images each (`focus`). Lost means wider than 0.050 mm for P1, 0.060 for P4.

| Blur added, SD | P1's width | P4's width | Fine good | The console warns, before | After |
|---|---|---|---|---|---|
| 0 | 0.040 mm | 0.032 mm | 100 | no | no |
| 20 µm | 0.045 | 0.038 | 100 | no | no |
| 25 µm | 0.047 | 0.041 | **100** | no | **yes** |
| 30 µm | 0.050 | 0.044 | **11** | no | yes |
| 35 µm | 0.053 | 0.048 | 0 | no | yes |

So it is said before anything is lost. P1 is lost before P4 is.

## Weakness A5, the head slips

How far the eye's place in the image is from where it was, gaze taken out (`slide`), 20 images each, all good in both signals. The console said nothing
of any of these before; now it warns from 0.5 mm on.

| The eye | Moved by |
|---|---|
| looks 10° right, left, up, down | at most **0.007 mm** |
| slides 0.51, 1.02, 3.0 mm | 0.510, 1.020, 3.000 mm |
| slides 1.02 mm and looks 10° right | 1.014 mm |

**The simulated eye moves P1 and the pupil by the same published figures that take gaze out** (Wu et al. 2023, people), so the first row says only that the
sum is right. In an eye where they are 10% off, looking 10° aside for the whole window would count as about 0.09 mm.

## Weakness A6, the pupil's size on coarse alone

A minute with both signals, in which the pupil varies about 3 mm; then P4 is gone for 3 s while the pupil grows to 6 mm (`size`). How far
off joined gaze is at the end, with coarse noise of 0.05° and maps that differ by 1% of gaze:

| Coarse moves by | Pupil varied by (SD) | Size not told, as before | Told |
|---|---|---|---|
| 0.56° a mm, an average person | 0.2 mm | **1.64°** | **0.12°** |
| 1.40° a mm, the worst of ten | 0.2 mm | **3.95°** | **0.12°** |
| 1.40° a mm | 0.4 mm | 3.59° | 0.11° |
| 1.40° a mm | 0.1 mm: too little to learn from | 4.13° | 4.13° |
| not at all | 0.2 mm | 0.11° | 0.12° |

**It helps no session until wl-xcon hands the joiner the size.** The effect is a straight line here by construction; a real eye's need not be.

## Weakness A8, the first value after a gap

0.2 s without P1, then one value 1 mm off, then true ones, given to the judge directly (`gap`).

| Images a second | The wrong value called good, before | After | True images refused after it, before | After |
|---|---|---|---|---|
| 500 | **yes** | **no** | 4 (8 ms) | 1 (2 ms) |
| 1000 | **yes** | **no** | 8 (8 ms) | 1 (1 ms) |

**What it costs:** with no wrong value, the first true one after a gap of 10 ms or more was good and is now refused, so an ordinary blink or loss that long lasts
one image more: 2 ms at 500 a second, 1 ms at 1000. (Until 2026-12-24 this said "every"; see the next tables.) Two wrong values in a row that agree with each other are still believed.

**What a wl-xcon session sees of it.** A saccade of itself costs no sample: the wait begins only where a signal was gone for 10 ms or more. Eyes that look about, drawn as streaks while they turn, P4 in view, 16 eyes of 2.4 s a row, C++, by a script that is
not in `tools/`; good samples, 9ef9b48 / now, within a saccade and one image on each side:

| | Saccades | Images | Fine | Coarse | Good then and not now, all images |
|---|---|---|---|---|---|
| 500 images a second | 78 | 1441 | 1430 / 1435 | 1441 / 1441 | 1 fine |
| the same, with blinks | 80 | 1591 | 1588 / 1591 | 1591 / 1591 | 2 coarse |
| 1000 images a second | 81 | 2887 | 2883 / 2882 | 2887 / 2887 | 5 fine |

Each of the eight is marked "not believable"; the three at 500 a second were looked at, and each is the one image after a loss of 120 to 564 ms. In wl-xcon's simulated session (12 trials, 2628 frames, 235 of them in saccades) the outcomes are the same, no frame of a saccade is without gaze, and 12 frames
are, where none was: the first of each trial. **That is the simulation's own rest:** it sends no picture for a second between trials, and a camera goes on.

**When losses follow each other.** The next image must come less than 10 ms later, or it waits in its turn. Every loss still costs one image, but if one follows
each image, none is good. An eye that never moves, the judge alone, C++, by `tools/measure_gaps.py`; the times are counted, not measured:

| Images measured, 1000 a second | Good of 120 | Longest without a good one |
|---|---|---|
| each 9 ms after the last | 120 | 9 ms |
| each 10, 12, 20 or 50 ms after the last | **0** | **1200, 1440, 2400, 6000 ms: all of it** |
| two, 2 ms apart, after each gap of 10 to 50 ms | 60 | the gap and 2 ms |
| three | 80 | the same |
| five | 96 | the same |

| Of 5000 images, 500 a second, at random | Measured | Losses of 10 ms or more | Good | Not believable | Longest without a good one | The same without the rule |
|---|---|---|---|---|---|---|
| 50% | 2549 | 137 | 2412 (95%) | 137 | 34 ms | 24 ms |
| 30% | 1577 | 343 | 1234 (78%) | 343 | 94 ms | 36 ms |
| 20% | 1044 | 390 | 654 (63%) | 390 | 156 ms | 58 ms |
| 10% | 496 | 328 | 168 (34%) | 328 | 460 ms | 108 ms |
| 5% | 253 | 206 | 47 (19%) | 206 | 1042 ms | 164 ms |

Without the rule (9ef9b48, all of `xeyes-track`, by a script that is not in `tools/`) every one of these was good. **The PI's choice, 2026-12-24: "Give no eye position"** while
images come so far apart, because then something is wrong with the rig (`docs/decisions.md`).

## The finder's time, weaknesses A1 to A8 and XY-110 together

`tools/measure_find.py --machine dev-mac --against` a build of 342bdf2, on 2026-12-23, on a development Mac that other work was
sharing (load 28 to 26); each picture counts by its fastest pass, and the two builds take turns.

| Finder and judge, ms | 342bdf2 | 7e3d9cf |
|---|---|---|
| middle | 0.402 | 0.442 |
| 99% | 0.588 | 0.720 |
| longest | 0.648 | 1.016 |

So the weaknesses cost 10% in the middle, 22% at 99%, and 57% in the longest picture, which is still half of the 2 ms between two images at 500 a second.
One run on a busy machine: it says which build is slower, not what the rig's PC will take.

# The independent review's findings (2026-12-23)

A review of all of the above, at 705fa26, found samples called good that were wrong. Here each finding is measured again on three builds: **before** the branch (9ef9b48),
**as reviewed** (705fa26) and **now**. Made by `tools/measure_two_spots.py`, the C++ finder and judge on the same pictures for all three, at 500 a second. A coarse sample is wrong
over 1 degree off, a fine one over 0.33. Simulated eyes only; a second spot is as wide and as bright as P1 unless said.

## Two spots alike (C1, I1), and no guess

A second spot toward the pupil's center, there from the first image; P4 hidden for 200 images, then in view for 300 (`first`).

| Apart | As reviewed: P4 hidden, coarse good; all wrong | P4 in view: fine and coarse good; wrong | Now: P4 hidden | P4 in view |
|---|---|---|---|---|
| 0.3 mm | 150 of 200, 3.4° | 300 of 300; **all**, 2.1 and 3.4° | 0 | 0 |
| 0.4 mm | 150, 4.5° | 300; **all**, 2.8 and 4.5° | 0 | 0 |
| 0.5 mm | 150, 5.6° | 300; **all**, 3.5 and 5.6° | 0 | 0 |
| 0.6 mm | 150, 6.7° | 300; none | 0 | 300; none wrong |
| 0.8 mm | 150, 9.0° | 300; none | 0 | 299; none wrong |

Before the branch: as now, but for one image. At a random place 0.3 to 1.5 mm from P1, 150 eyes each, P4 hidden for 120 images and then in view for 60:

| Second spot there | Eyes with a wrong good sample, before | As reviewed | Now | Coarse good with P4 hidden: before, reviewed, now | Fine good with P4 in view: before, reviewed, now |
|---|---|---|---|---|---|
| from the start | 6 | **56** | **0** | 5%, 60%, 0% | 69%, 94%, 71% |
| after a blink in which the eye turned | 7 | **40** | **0** | 6%, 99%, 0% | 69%, 93%, 70% |
| after a blink in which it did not | 5 | 5 | **0** | 5%, 99%, 0% | 69%, 93%, 70% |

**The rule now:** the spot with a good P4 is P1; if neither has one, the one clearly where P1 was in the image just before, if that image was believed; else no signal. Where two are seen, there is no guess; **a wrong spot that is the
only one seen is still taken**, and followed (the last section). "Now" in these sections is 301afd6; the last section says what changed after it.
A place more than one image old is never used, and two spots that share one P4 (nearer than about 0.5 mm) are never told apart by the place.

## Eyes that look about and blink

20 eyes of 2.4 s each in every row, with fast movements smeared, P4 there or not (`natural`), 24 000 images a row.

| Second spot, P4 | Wrong among coarse good, before | As reviewed | Now | Coarse good, before | As reviewed | Now |
|---|---|---|---|---|---|---|
| from the start, P4 at times | 866 | 2459 | **0** | 71% | 96% | 60% |
| from the start, never | 487 | 3664 | **0** | 20% | 95% | **0%** |
| from the start, always | 814 | 2506 | **0** | 78% | 97% | 71% |
| comes later, at times | 73 | 666 | **0** | 98% | 98% | 85% |
| comes later, never | 444 | 443 | **0** | 98% | 98% | 96% |
| comes later, always | 17 | 147 | **0** | 98% | 98% | 79% |
| none, any | 0 | 0 | 0 | 98% | 98% | 98% |

Fine, wrong in 919 images before, 3964 as reviewed: **none now**. So over 144 000 images with a second spot, from 120 eyes, not one good sample was wrong. That is what 120 eyes can say: true rates up to about
1 eye in 40 are not ruled out. Without a second spot nothing is lost.

**What it costs:** a second spot that comes within about 0.5 mm of a P1 already followed, with P4 in view, now ends the signal until it is gone (rows "later"): the two share one P4, and the
place may not decide there. Before, P1 was followed there, and in some eyes the wrong one was.

**Why a wrong one still won after a blink (the review's unexplained rest).** With the guess gone, 2 of its 20 eyes still settled on the wrong spot as the lid opened. Three causes, all closed:
the wrong spot came out from under the lid first, alone, was taken with the P4 that both share, and then kept its place when the true P1 appeared; the same in images marked as a blink, whose place was kept
too; and P1's own side was taken for the wrong spot's P4, or a chance bump in the noise was (6.1 noises high in 1 image of thousands), which then settled it. **What cannot be told from the images alone** is a
wrong spot that is the only one in view while the lid still hides P1: every image of it is an image of an eye with one P1. It lasts until P1 appears, and with P4 hidden longer: the wrong
spot was believed, so its place is then followed, until P4 tells or it is gone. It did not come up in these runs
as a good sample over the limits, since the lid is mostly still a blink then.

## Two spots side by side at rest (I2)

100 images each, P4 in view (`near`). Good in fine, and how far coarse is off in the middle:

| Second spot | Before | As reviewed | Now |
|---|---|---|---|
| as bright, 0.03 mm away | 100, 0.17° | 96, 0.17° | 100, 0.17° |
| 0.06 mm | 25, 0.45° | **96**, 0.34° | 0 |
| 0.08 mm | 0 | **96**, 0.45° | 0 |
| 0.10 mm | 0 | **96**, 0.56° | 0 |
| 0.15 mm | 5, 1.68° | 3, 1.68° | 0 |
| 0.20 mm | 26, 0.02° | 26, 0.02° | 0 |
| a third as bright, 0.08 mm | 0 | **96**, 0.32° | 0 |
| a tenth as bright, 0.08 mm | 27, 0.05° | 96, 0.18° | 25, 0.05° |

A streak is taken out of P1's width only if P1 moved at least half its length since the image before. From 0.13 mm on two spots share one patch of full pixels, and the fit settled on either: P1 must now lie within
0.05 mm of its patch's middle. **Fast movements are kept** (`saccades`): of 1358 images of 150 jumps of 1 to 16° at up to 800° a second, fine is good in 1132 before, 1358 as reviewed, **1358 now**, none wrong.

## Another spot where P1 was, P1 hidden (I3)

P1 seen 20 times, then hidden, and a spot within 0.5 mm of its place (`dim`), P4 in view; 720 images each. Good, and of them wrong:

| The spot's peak, DN of 255 | Before | As reviewed | Now |
|---|---|---|---|
| 100 | 0 | 571, **468** | **0** |
| 140 | 0 | 703, **583** | **0** |
| 200 | 0 | 704, **584** | **0** |
| 400: some full pixels, 1/18 of P1's height | 147, 142 | 704, 584 | 254, **206** |
| 1500: full, as P1 is | 704, 584 | 704, 584 | 704, **584** |

A spot without full pixels must now be at least half as bright as P1 was when it was last believed, or P4 must have dimmed with it, as when the lamp is turned down. **The full spots are the older case and are
not fixed** (XY-123; its other forms are in the last section): holding them to P1's last brightness as well could shut out the true P1 for good after one image in which a brighter reflection was believed. P1 still dims by a tenth from image to image down to a peak of 131 DN, as above.

## The time (I4)

`tools/measure_find.py --machine dev-mac --against`, once for ordinary pictures and once with `--worst`, the three builds in turns, each picture by its fastest pass, on a development Mac that other work shared (load
10 and 8). **It says which build is slower; every number that counts belongs to the tracker PC (XY-001).**

| One eye's picture, ms | Before | As reviewed | Now |
|---|---|---|---|
| Ordinary: middle | 0.438 | 0.548 | **0.399** |
| Ordinary: 99% | 0.516 | 0.868 | 0.718 |
| Ordinary: longest | 0.539 | 1.224 | 0.796 |
| Longest of: 8 round reflections | 0.936 | 1.107 | 0.666 |
| 8 long ones | 0.985 | **2.542** | **1.128** |
| 8 dim ones | 0.367 | 0.414 | 0.316 |
| 7 streaks beside P1 | 0.989 | **2.614** | 0.906 |
| 2 streaks beside P1 | 0.552 | 1.090 | 0.917 |
| an eye shut | 0.108 | 0.204 | 0.194 |
| six dark places, no eye | 0.229 | 0.836 | 0.836 |

Half of the time beside many reflections went into finding the lid beside each: that is now done for sixteen rows at once, with the same result. A streak is fitted only near where P1 was, and in at most two spots of an
image; with more there is no P1. The slowest of these pictures took up to 1.3 ms in earlier turns under more load. The ordinary longest is still half as long again as before the branch: an image that holds a streak.
**Not the slowest there is:** the second review timed seven long spots beside P1 at 2.18 ms, against 1.68 in 9ef9b48, on the same shared Mac at a load of about 80: longer than the 2 ms between images.

# The second review (2026-12-23)

A second independent review, of 301afd6 ("then" below), found no second spot called P1 where two were seen, but one way to see too few, and cases older than the branch that the texts did not name.
Simulated eyes only, 500 images a second, wrong as above.

## A spot that was left out made a wrong one the only one (N1): fixed

P1 in plain view and another spot like it in **one patch of full pixels**, and a third farther off. P1 must lie within 0.05 mm of its patch's middle; where it did not, the patch was left out, and the third spot was
the only one left. Now such a patch counts as a spot, with its P4, and if it is the one chosen there is no P1; the same for a patch longer than round that is no streak, and one in which nothing could be fitted.
On the reviewer's own pictures 236 of 240 fine samples were good and wrong, 41 of 88 before the branch, and **0 of 0 now**. In `tools/measure_two_spots.py --only three`, 20 turns of 60 images a row, good and (wrong):

| The neighbor, the third; P4 | Followed before | 9ef9b48 | 705fa26 | Then | Now |
|---|---|---|---|---|---|
| 0.18, 0.4 mm; in view: fine | yes | 828 (506) | 822 (503) | **1172 (1172)** | 0 |
| 0.18, 0.8 mm; in view: coarse | yes | 813 (492) | 809 (489) | **1132 (1132)** | 0 |
| 0.18, 0.4 mm; hidden: coarse | yes | 826 (504) | 820 (501) | **1180 (1180)** | 0 |
| 0.18, 0.8 mm; hidden: coarse | yes | 812 (491) | 808 (488) | **1139 (1139)** | 0 |
| 0.18, 0.4 mm; in view: fine | no | 420 (420) | 525 (512) | **1197 (1197)** | 0 |
| 0.18, 0.8 mm; hidden: coarse | no | 420 (420) | 520 (507) | **1200 (1200)** | 0 |
| 0.25, 0.8 mm; hidden: coarse | yes | 237 (0) | 308 (0) | 327 (**167**) | 160 (0) |

**More than eight patches** of full pixels: the ninth and later were not looked at, and with seven glints on the lid, one below, and P1 the ninth, the one below was good and 14 degrees off, in 9ef9b48 too. Now there is no P1.
**This has a price: the spots on a lid count too** (XY-134). With 12 glints on a wet lower lid, 2 mm below the pupil's center, and P1 in plain view, 0 of 200 images are good, where 9ef9b48 had all 200, with P4 in view and with it hidden.
Counting only those off the lids, of at most 24, was tried on 2026-12-23 and taken out. Good and (wrong), C++, from the reviewer's scripts and one made like them, which are not in `tools/`:

| | 9ef9b48 | Now | Tried |
|---|---|---|---|
| 12 glints on the lower lid, P4 in view: fine | 200 (0) | 0 | 200 (0) |
| the same, P4 hidden: coarse | 200 (0) | 0 | 200 (0) |
| 1000 random scenes, 0 to 11 spots each time the scene changes, 45,233 images: fine | 6067 (1591) | 7552 (1499) | 7552 (1499) |
| the same: coarse | 10664 (4202) | 10299 (2957) | 10299 (2957) |
| 400 random scenes with 4 to 13 glints along each lid that is near, and other spots, 17,885 images: fine | 1525 (498) | 739 (155) | 1848 (**497**) |
| the same: coarse | 3206 (1795) | 1162 (440) | 2789 (**1088**) |

In the last scenes P1 is hidden a fifth of the time, or lies near a lid, or has a neighbor, and the lids' glints no longer end the signal: what is left is taken as in XY-123. A lost signal is better than a wrong one.

**Nothing else is lost** in these eyes: every count is the same as then in 148 eyes that look about and blink for 2.4 s (177 600 images: a second spot from the start or later, or none, P4 always, at times or never there, 44 of the eyes with tears, lashes and a
glint on the lid), in the reviewer's 18 kinds of eye (one reflection, 9600 images each), and in the cases `first`, `start`, `blink`, `still`, `near`, `dim` and `saccades` of the tool. Counting a spot on a lid as well was tried and left out: it cost 0.3% of the coarse samples in
the eyes with a glint on the lid (XY-123).

## What is still called good and wrong (N2; XY-123, XY-131, XY-132)

The reviewer's counts. **All but the last row are older than the branch**, though the third is more frequent now. One cause: P1 is not among the spots, and the only one there is not doubted.

| Case | Wrong coarse samples: 9ef9b48 | Now | Of |
|---|---|---|---|
| P1 hidden, another spot of 1500 DN 0.1 to 0.5 mm from its place, P4 in view | 584 | 584 | 600 |
| the same at 0.7 and 1.0 mm: 7.9 and 11.2 degrees off | 216 | 216 | 240 |
| P1 hidden, a spot of 400 DN, 1/18 of P1's height, 0.1 to 0.5 mm, P4 in view | 130 | **220** | 600 |
| P1 in view but too dim for full pixels (180 DN), a full spot 0.3 to 0.8 mm away | 2160 | 2130 | 2160 |
| P1 in view 0.05 to 0.15 mm from the lower lid, a full spot 0.4 or 0.8 mm above it | 1800 | 1800 | 1800 |
| P1 hidden for 60 ms and a spot 0.8 mm away seen alone, then both, P4 hidden: after P1 is back | 400 | 400 | 400 |
| P1 dim (200 DN), then hidden, a spot of 120 DN within 0.45 mm, P4 in view | 0 | **379** | 1080 |

And with P1 hardly brighter than P4, which a lamp should not make, the two change places: at a peak of 200 DN 135 of 9600 fine samples are wrong, at 120 DN 536, where 9ef9b48 gave no signal (XY-131).

**A patch too long to be looked at is still left out** without a word: P1 run together with a tear 0.6 mm long, and another spot 0.45 mm away, P4 in view: 98 of 200 fine samples good and wrong, as in 9ef9b48 (XY-123).

None of the cases in the table came up in the reviewer's 124 800 images of eyes that look about with a second spot. **What could tell a full spot from P1** (the reviewer's measurements): with P4 in view, P4 lies off its model's place by 0.62 of the
distance, 0.058 mm at 0.1 mm and 0.305 at 0.5, and in 13 963 images of ordinary eyes never by more than 0.012; with P4 hidden, P1's step less half the pupil's, never more than 0.003 mm from image to image in ordinary eyes.
Nothing tells if P4 is hidden and P1 was not seen for a while, or the wrong spot came first. The simulated lens trembles by 1.5 um only; how far a real one swings after a saccade is not known, so it waits for an animal's video.

## A dim P1 that is refused until a restart (XY-124): not fixed, and said on the console

No signal comes back after: a dim P1 (180 DN) once a full spot was believed for as few as 5 images, P4 in view or not; or P1 from 600 to 230 DN at once, P4 never seen. **Two rules were tried, and each added wrong samples where there were none**, so neither is in:

| Rule | What it brings back | What it calls good and wrong |
|---|---|---|
| A dim spot also passes if it is half as bright as the last P1 that P4 confirmed, and P4 is as it was then | one of the three cases (1598 of 1600) | 1398 and 1396 of 1400 coarse, in two sequences: P1 hidden after a brighter one was believed, a dim glint near |
| P1's brightness is forgotten after 1 s without a believed P1 | all three, after that second | 796 of 1800 with P1 hidden and a dim glint near its place; 396 of 1400 in each of the two sequences above |

The console now says when a spot is refused only for its brightness (`p1_too_dim`), in a tenth of the images or more, and what to press. It cannot say it while P4 is hidden as well.
**A restart is not safe by itself:** with P1 hidden, the tracker then knows no brightness and takes a dim glint with a P4 and calls it good. The console says to look first, and not to restart if one is not sure which reflection it is.

## What the tests did not notice (N3)

Now they do, in C++ and in Python where both have it, each shown by breaking the code by hand: P1's place kept over a missed image, or over any gap; the live tracker always saying that P1 was believed; P1's brightness taken from an image that
was not believed, or forgotten when an image has no eye; P4's from any P4; the distances 0.25 mm, 0.12 mm and half of the next; reading again from patches never told that P1 was believed. Still not noticed: XY-133.
