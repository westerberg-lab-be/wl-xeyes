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
