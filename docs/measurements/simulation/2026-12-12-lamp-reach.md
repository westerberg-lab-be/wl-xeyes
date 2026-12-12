# How far one lamp reaches (2026-12-12)

**This is a simulation, not a measurement.** No eye, lamp or camera was involved. Script:
`tools/measure_reach.py`. Lamp 25° and camera 35° below straight ahead; screen ±30° × ±17°, each part
of it counted equally in degrees; "safe" stops 4° of gaze short of the cornea's edge.

- **Simple:** the cornea is a ball, its edge 49° from its center (the design, §3.2).
- **Traced:** rays through the four surfaces of Atchison and Charman's 2024 model of a relaxed human eye
  ([doi](https://doi.org/10.1111/opo.13406)), camera 430 mm away. A real cornea flattens toward its edge, so
  its edge faces only 46.3° from its center. The 11.7 mm width is ASSUMED; the paper gives none.

## P1, so any gaze at all

| Share of the screen | Simple | Traced |
|---|---|---|
| Safe | 0.844 | 0.762 |
| At the very edge | 0.951 | 0.889 |

| Reach to each side | Simple, safe | Traced, safe | Simple, edge | Traced, edge |
|---|---|---|---|---|
| at eye level | the whole side | the whole side | the whole side | the whole side |
| looking 10° up | 21° | 15° | 29° | 25° |
| looking 17° up (the top) | none | none | 14° | none |

## How much that hangs on the cornea

Traced, with the rest of the eye unchanged. Nobody here has measured a cornea. The flattenings are in the
range published for people; the macaque radius and width are the camera study's (§7.1), and **no macaque
flattening was found**. The safe share runs from about 0.71 to 0.86, so the design's 0.83 is possible but
not the middle of the range.

| Cornea | Its edge faces | Safe share | Share at the edge |
|---|---|---|---|
| The traced eye: radius 7.77 mm, flattening Q = -0.15, 11.7 mm wide | 46.3° | 0.76 | 0.89 |
| The same, 11.4 mm wide | 44.9° | 0.72 | 0.84 |
| The same, 12.0 mm wide | 47.7° | 0.81 | 0.93 |
| The same, flattening more: Q = -0.26 | 44.7° | 0.71 | 0.84 |
| The same, a perfect ball: Q = 0 | 48.8° | 0.84 | 0.95 |
| Macaque size (6.44 mm, 9.8 mm wide), Q = -0.15 | 46.9° | 0.78 | 0.91 |
| Macaque size, Q = -0.26 | 45.2° | 0.73 | 0.85 |
| Macaque size, Q = 0 | 49.5° | 0.86 | 0.96 |

## P4, so the precise signal

Pupil width is as a camera sees it. Traced only, with no margin.

| Pupil | Share of the gaze within 10° | Share of the screen | Straight up, from center |
|---|---|---|---|
| 3.4 mm | 0.44 | 0.36 | none |
| 5.0 mm | 0.96 | 0.64 | 8° |
| 7.0 mm | 1.00 | 0.90 | 17° |

## How far P1 − P4 moves

For 1° from straight ahead the trace gives 0.129 mm across and 0.134 mm up, in the plane
facing the camera. The simulated eyes use 0.144 and 0.118 (Wu et al. 2023, and the camera's angle).

## What it leaves out

The angle between where an eye looks and its optical axis, which differs between people, animals and the two
eyes; lids; and any bulge where the cornea meets the white of the eye. Only an animal gives the real limits.
