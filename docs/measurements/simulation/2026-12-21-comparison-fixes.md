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
