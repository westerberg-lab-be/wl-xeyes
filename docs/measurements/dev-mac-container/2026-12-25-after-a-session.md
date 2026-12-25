# How long the work after a session takes (2026-12-25, dev-mac-container)

**A trial of the tool, not the tracker PC: a development machine's time is not the tracker PC's, and nothing here says which PC to buy.** It shows
that the tool and the steps work.

**The images are simulated: sizes and packing on real eyes will differ,** and with them the speeds, and so may the quality number at which a copy is good
enough.

## An 8-hour day

The TARGET is all of it within 14 hours, on the tracker PC: about 290 4th images a second. 14.4 million 4th images, both eyes.

| Preset, quality, threads | Time lost | All together | One after another | The same, 4th images packed too | Slowest step |
|---|---|---|---|---|---|
| 8, 20, 0 | 21% lost | 75.6 h | 79.0 h | 86.7 h | **encode small**, 54.4 h |
| 8, 20, 0 | 35% lost | 80.5 h | 84.5 h | 90.8 h | **encode small**, 54.4 h |
| 8, 28, 0 | 21% lost | 40.6 h | 47.9 h | 55.6 h | **encode small**, 31.9 h |
| 8, 28, 0 | 35% lost | 46.8 h | 53.4 h | 59.8 h | **encode small**, 31.9 h |
| 8, 35, 0 | 21% lost | 36.8 h | 40.2 h | 47.9 h | **encode small**, 25.4 h |
| 8, 35, 0 | 35% lost | 34.5 h | 45.6 h | 52.0 h | **encode small**, 25.4 h |
| 10, 20, 0 | 21% lost | 39.1 h | 39.9 h | 47.7 h | **encode small**, 19.9 h |
| 10, 20, 0 | 35% lost | 39.5 h | 45.4 h | 51.8 h | **encode small**, 19.9 h |
| 10, 28, 0 | 21% lost | 24.2 h | 30.1 h | 37.9 h | **encode small**, 14.3 h |
| 10, 28, 0 | 35% lost | 27.3 h | 35.6 h | 42.0 h | **pack**, 15.1 h |
| 10, 35, 0 | 21% lost | 18.9 h | 29.6 h | 37.3 h | **encode small**, 14.5 h |
| 10, 35, 0 | 35% lost | 23.0 h | 35.1 h | 41.4 h | **pack**, 15.1 h |
| 12, 20, 0 | 21% lost | 29.9 h | 40.9 h | 48.6 h | **encode small**, 19.1 h |
| 12, 20, 0 | 35% lost | 29.5 h | 46.4 h | 52.7 h | **encode small**, 19.1 h |
| 12, 28, 0 | 21% lost | 19.8 h | 25.1 h | 32.9 h | **encode small**, 10.7 h |
| 12, 28, 0 | 35% lost | 25.6 h | 30.6 h | 37.0 h | **pack**, 15.1 h |
| 12, 35, 0 | 21% lost | 17.5 h | 24.4 h | 32.1 h | **encode small**, 9.8 h |
| 12, 35, 0 | 35% lost | 20.0 h | 29.9 h | 36.2 h | **pack**, 15.1 h |

- **All together** was timed as one, with that share of originals, and is multiplied up from 6 s of recording. "One after another" is a sum, from each step's speed alone.
- **"4th images packed too"** is the time until the one-time test has passed, when they are all sent. It is a sum too: no run had them.

## Each step alone, images a second

Each step's own images: a very small video has every 10th 4th image, and the finder looks at one image a second, twice.

| Preset, quality, threads | sums | encode small | encode very small | decode small | decode very small | find | write | pack |
|---|---|---|---|---|---|---|---|---|
| 8, 20, 0 | 2,030 | 74 | 367 | 348 | 1,988 | 567 | 26,835 | 395 |
| 8, 28, 0 | 2,030 | 125 | 368 | 1,301 | 2,810 | 475 | 179,191 | 395 |
| 8, 35, 0 | 2,030 | 158 | 412 | 1,932 | 4,913 | 611 | 169,736 | 395 |
| 10, 20, 0 | 2,030 | 202 | 662 | 524 | 3,573 | 501 | 59,170 | 395 |
| 10, 28, 0 | 2,030 | 281 | 766 | 1,136 | 3,441 | 566 | 80,308 | 395 |
| 10, 35, 0 | 2,030 | 276 | 803 | 1,436 | 3,961 | 493 | 312,413 | 395 |
| 12, 20, 0 | 2,030 | 210 | 649 | 428 | 3,288 | 431 | 47,475 | 395 |
| 12, 28, 0 | 2,030 | 375 | 1,095 | 1,701 | 6,299 | 474 | 153,684 | 395 |
| 12, 35, 0 | 2,030 | 407 | 996 | 1,718 | 3,460 | 711 | 62,850 | 395 |

## The copies

Differences are the largest / the median. "Good" is as the design's §16 has it: the same found, and every difference inside its limit.

| Preset, quality, threads | kB an image, small | very small | pupil, % (limit 1) | fine sideways, µm (limit 12.2) | fine up and down, µm (limit 9.8) | coarse sideways, µm (limit 7.6) | coarse up and down, µm (limit 6.1) | Good | Found in one only |
|---|---|---|---|---|---|---|---|---|---|
| 8, 20, 0 | 17.79 | 1.38 | 0.19 / 0.03 | 8.10 / 1.84 | 6.99 / 1.74 | 5.08 / 0.88 | 5.05 / 0.81 | 120 of 120 | 0 |
| 8, 28, 0 | 0.50 | 0.95 | 0.24 / 0.03 | 8.86 / 2.41 | 9.68 / 1.84 | 7.33 / 1.11 | 6.71 / 0.86 | 119 of 120 | 0 |
| 8, 35, 0 | 0.29 | 0.71 | 0.28 / 0.04 | 12.95 / 2.50 | 23.60 / 2.54 | 7.23 / 1.40 | 16.40 / 1.14 | 112 of 120 | 0 |
| 10, 20, 0 | 15.33 | 1.35 | 0.53 / 0.04 | 8.23 / 2.46 | 10.58 / 2.69 | 8.82 / 0.80 | 28.08 / 0.72 | 114 of 120 | 0 |
| 10, 28, 0 | 0.66 | 0.89 | 0.19 / 0.05 | 16.27 / 3.00 | 14.33 / 2.98 | 9.84 / 1.14 | 8.25 / 0.99 | 114 of 120 | 0 |
| 10, 35, 0 | 0.29 | 0.67 | 0.37 / 0.05 | 39.27 / 3.18 | 32.38 / 3.48 | 11.79 / 1.21 | 30.48 / 1.14 | 107 of 120 | 1 |
| 12, 20, 0 | 17.21 | 1.34 | 0.36 / 0.04 | 11.25 / 2.33 | 20.71 / 2.98 | 8.14 / 0.78 | 18.90 / 0.71 | 113 of 120 | 0 |
| 12, 28, 0 | 0.99 | 0.88 | 0.22 / 0.04 | 9.48 / 3.19 | 16.86 / 3.20 | 10.23 / 1.16 | 12.55 / 0.93 | 111 of 120 | 0 |
| 12, 35, 0 | 0.31 | 0.68 | 0.22 / 0.05 | 128.81 / 3.15 | 184.73 / 3.54 | 9.65 / 1.50 | 13.22 / 1.48 | 107 of 120 | 0 |

- **What:** two simulated eyes, 6 s of each, 1200 x 478 pixels, 8 bits, 1000 a second, with noise, blinks and gaze that moves; 4th images in files of
  6 s, 2 worked on at once. An original packs to 49% of its size. 10 images a second were compared; the check that is timed has one.
- **With:** SVT-AV1 v4.3.0 (release); dav1d 1.5.5; `xgaze-copy` and `xgaze-find` of this build. Python stands between them, as it will not in `xgaze-copy`: what it costs is in the figures.
  "Threads" is the encoder's own level (`--lp`), 0 its own choice. BLAKE2b stands in for BLAKE3.
- **Every image's size and time stamp came back from the encoder as it was given.** It is told 60 images a second, since it takes no more than 240.
- **Not in it:** a network, and the drive's own speed where what was drawn still lay in memory.
- **Machine:** aarch64, 14 cores, Linux aarch64, nothing done to keep it quiet. Load over the last
  minute: 7.7 before, 19.3 after.
- **Build:** Release, commit 3bd281f. **Script:** `tools/measure_after.py`. The numbers: `2026-12-25-after-a-session.json`.
- It could use 3 cores. A Linux container on a development laptop that other work kept busy: the load above is the container's machine's, and the laptop's own was between 32 and 163 over the last minute, on 14 cores.
