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
| Images with the lid elsewhere on its way, fine kept | 227 of 3175, at most 20 (40 ms) in one blink |
| Their error, SD; the worst | 0.028, 0.026 px; 0.092 px |
| The open eye's in the same runs, SD | 0.027, 0.027 px |

Before, `main` calls every one of those 227 a blink by its rule: it had no way to keep fine while a blink lasts.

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

The eye turns evenly while the image is exposed, in four directions, 80 images each seen alone (`blur`). P1 of 0.10 mm is
1160 degrees a second at the example camera's 0.95 ms. "Worst" is the farthest a good P4 lay from where it was at the exposure's middle.

| P1's streak, P4's SNR | P1 good, before | Fine good, before | P4's worst, before | P1 good, after | Fine good, after | P4's worst, after |
|---|---|---|---|---|---|---|
| none, 45 | 80 | 80 | 0.10 px | 80 | 80 | 0.10 px |
| 0.03 mm, 45 | 80 | 80 | 0.10 px | 80 | 80 | 0.08 px |
| 0.06 mm, 45 | 80 | **17** | 0.21 px | 80 | **80** | 0.12 px |
| 0.08 mm, 45 | **61** | **0** | | 80 | **80** | 0.14 px |
| 0.10 mm, 45 | **15** | **1** | 1.56 px | 80 | **80** | 0.18 px |
| 0.12 mm, 45 | **0** | **0** | | 80 | **80** | 0.29 px |
| 0.08 mm, 24 | 62 | 58 | 1.25 px | 80 | 80 | 0.28 px |
| 0.10 mm, 24 | 20 | 12 | 1.85 px | 80 | 71 | 0.41 px |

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

A second spot just like P1 beside it from the first image on, P4 hidden for a second at 500/s and then seen for 100 images (`two`).

| Apart | Coarse good while P4 is hidden, before | After | First P1, before | After | The true P1 once P4 is seen, before | After |
|---|---|---|---|---|---|---|
| 0.4 mm | **0 of 500** | **450** | never | the 51st image | 0 of 100 | 100 of 100 |
| 0.7 mm | **0 of 500** | **450** | when P4 came | the 51st image | 100 | 100 |
| 1.0 mm | **0 of 500** | **450** | when P4 came | the 51st image | 100 | 100 |

At 0.2 mm the two grow into one patch that is no spot, and P1 is lost before and after. The guess is the spot nearest the pupil's center.
Here that is the true one; where it is not, coarse is off by the distance between the two, and is called good, until P4 is
seen (`test_p4_tells_which_of_two_it_was_after_a_wrong_guess`).

## Weakness A7, a split P4

P4 as two peaks, the second to the right of the first, 40 images each at SNR 45 (`split`). One width is 0.032 mm.

| Apart, widths | Second peak's height | Good fine, before | After | Fine is off the first peak by, arcmin |
|---|---|---|---|---|
| 0 (an ordinary P4) | - | 40 of 40 | **40** | 0.3 |
| 1 | the same | 40 | 40 | 6.2 |
| 1.25 | the same | 38 | 15 | 7.6 |
| 1.5 | the same | 2 | 0 | 8.7 |
| 1.5 | half | **40** | 17 | 4.9 |
| 2 | half | 3 | 0 | 4.8 |
| 2 | a third | **39** | 19 | 2.9 |

**Two peaks one width apart or less still pass**, up to about 6 arcmin off: that near, two bells look like one that is a little wide.
How far from round P4 is comes from one more linear step after its fit. Noise alone makes a round P4 long too, the more the dimmer it is, so
the limit has a part for it: of 300 round ones at each of SNR 8 to 180 and widths 0.028 to 0.038 mm, the longest 1 in 100 was 0.035 mm at
SNR 8, 0.016 at 45 and 0.012 at 90. A streak is long too, so a P4 that moved is kept: in simulated movements of 1 to 16° (peaks 156 to
600°/s, 500 and 1000 images a second) all 2412 images had a good fine signal; without that rule 5 of the 267 of them tried did not.

## XY-110, a lid just above P4 (welfare item 3)

P4 is no longer looked for on the upper lid, nor within 0.10 mm below its edge. `d1` at 40% of the pupil's edge hidden: **fine good in 0 of
1000 images before, 991 after** (the 9 are those right after the lid came to rest), 0.0004 px off on average, SD 0.028 px. 30% and
35% are as they were. In the blinks of `d1b`, a fine signal while the pupil's middle is covered: **0 of 1181** as before; kept with the
lid elsewhere on its way: 251 of 3175 (227 before), at most 20 images (40 ms) in one blink, 0.092 px off at worst. A lid nearer to P4 than
0.15 mm is a blink still, by the rule of XY-020, which this does not touch.

## Weakness A4, focus

The same eye with more and more blur, its light the same, 100 images each (`focus`). Lost means wider than 0.050 mm for P1, 0.060 for P4.

| Blur added, SD | P1's width | P4's width | Fine good | The console warns, before | After |
|---|---|---|---|---|---|
| 0 | 0.040 mm | 0.032 mm | 100 | no | no |
| 20 µm | 0.045 | 0.038 | 100 | no | no |
| 25 µm | 0.047 | 0.041 | **100** | no | **yes** |
| 30 µm | 0.050 | 0.044 | **21** | no | yes |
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

**What it costs:** with no wrong value, the first true one after a gap of 10 ms or more was good and is now refused, so every blink and loss that long lasts
one image more: 2 ms at 500 a second, 1 ms at 1000. Two wrong values in a row that agree with each other are still believed.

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
