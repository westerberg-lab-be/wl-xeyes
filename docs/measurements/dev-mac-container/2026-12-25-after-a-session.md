# How long the work after a session takes (2026-12-25, dev-mac-container)

**A trial of the tool, not the tracker PC: a development machine's time is not the tracker PC's, and nothing here says which PC to buy.** It shows
that the tool and the steps work.

**The images are simulated: sizes and packing on real eyes will differ,** and with them the speeds, and so may the quality number at which a copy is good
enough.

## An 8-hour day

The TARGET is all of it within 14 hours, on the tracker PC: 14.4 million 4th images, both eyes, about 286 a second.
**Held against the 14 hours is the column "Together, every 4th image packed too"**: so it is for every session until the one-time test has passed, and always for one at `original`.

| Preset, quality, encoder level | kB an image | Time lost | **Together, every 4th image packed too** | Together, after the one-time test | One after another, after the test | Slowest step |
|---|---|---|---|---|---|---|
| 8, 20, 0 | 18.2 | 21% lost | **50.5 to 62.4 h** | 56.1 to 74.4 h | 63.6 to 82.0 h | encode small, 42.6 to 53.2 h |
| 8, 20, 0 | 18.2 | 35% lost | **57.5 to 61.9 h** | 60.0 to 63.5 h | 69.3 to 89.9 h | encode small, 42.6 to 53.2 h |
| 8, 28, 0 | 0.6 (too few) | 21% lost | **29.8 to 31.7 h** | 27.2 to 29.6 h | 35.6 to 40.3 h | encode small, 21.0 to 21.3 h |
| 8, 28, 0 | 0.6 (too few) | 35% lost | **33.0 to 38.8 h** | 27.8 to 28.5 h | 41.2 to 48.1 h | encode small, 21.0 to 21.3 h |
| 8, 35, 0 | 0.3 (too few) | 21% lost | **25.6 to 26.0 h** | 22.6 to 23.8 h | 30.7 to 36.5 h | encode small, 16.8 to 17.1 h |
| 8, 35, 0 | 0.3 (too few) | 35% lost | **30.0 to 32.5 h** | 22.0 to 25.9 h | 36.4 to 44.3 h | pack, 15.6 to 21.5 h |
| 10, 20, 0 | 15.3 | 21% lost | **25.0 to 31.2 h** | 22.2 to 26.6 h | 32.1 to 34.5 h | encode small, 12.6 to 14.2 h |
| 10, 20, 0 | 15.3 | 35% lost | **34.0 to 38.6 h** | 27.8 to 27.9 h | 37.8 to 42.4 h | pack, 15.6 to 21.5 h |
| 10, 28, 0 | 0.7 (too few) | 21% lost | **22.6 to 26.7 h** | 16.9 to 19.8 h | 24.4 to 30.8 h | pack, 10.0 to 13.7 h |
| 10, 28, 0 | 0.7 (too few) | 35% lost | **27.8 to 30.5 h** | 18.5 to 22.7 h | 30.0 to 38.7 h | pack, 15.6 to 21.5 h |
| 10, 35, 0 | 0.3 (too few) | 21% lost | **25.2 to 25.9 h** | 17.8 to 17.9 h | 24.9 to 29.2 h | pack, 10.0 to 13.7 h |
| 10, 35, 0 | 0.3 (too few) | 35% lost | **29.1 to 31.5 h** | 21.7 to 23.1 h | 30.6 to 37.1 h | pack, 15.6 to 21.5 h |
| 12, 20, 0 | 17.3 | 21% lost | **26.8 to 30.9 h** | 25.2 to 26.9 h | 34.1 to 37.1 h | encode small, 14.1 to 14.9 h |
| 12, 20, 0 | 17.3 | 35% lost | **29.0 to 37.4 h** | 24.3 to 30.9 h | 39.8 to 44.9 h | pack, 15.6 to 21.5 h |
| 12, 28, 0 | 1.2 (too few) | 21% lost | **21.4 to 29.8 h** | 15.6 to 17.5 h | 24.6 to 26.9 h | pack, 10.0 to 13.7 h |
| 12, 28, 0 | 1.2 (too few) | 35% lost | **25.0 to 33.6 h** | 19.2 to 27.1 h | 30.2 to 34.7 h | pack, 15.6 to 21.5 h |
| 12, 35, 0 | 0.3 (too few) | 21% lost | **20.3 to 25.3 h** | 12.1 to 18.1 h | 23.5 to 24.7 h | pack, 10.0 to 13.7 h |
| 12, 35, 0 | 0.3 (too few) | 35% lost | **24.3 to 30.2 h** | 18.8 to 20.5 h | 29.2 to 32.6 h | pack, 15.6 to 21.5 h |

- **Judge by a row with at least 5 kB an image,** the least that the design reckons with. "Too few" marks the others: real skin and iris change from image to image in ways that the
  simulated ones do not (here the whole picture sways by 30 µm and the iris turns with the eye), so a high quality number leaves out nearly everything, and its size and hours are likely too good.
- **Together** was timed as one and is multiplied up from 6 s of recording. "One after another" is a sum, from each step's speed alone.
- Each choice was timed 2 times: the least and the most. **The noise is larger than the difference between the two "together" columns**: at 8, 20 the run that packs more even came out quicker, so nothing here says what packing every 4th image costs.

What is packed and sent in a day, of all images. 4th images in a kept stretch are copied out of the 4th file before it is replaced, and are originals from then on:

| Time lost | The recorder's originals | 4th images copied out of their stretches | **Packed after the test** | The other 4th images | **Packed with every 4th image** |
|---|---|---|---|---|---|
| 21% | 17.7% (10.2 million) | 5.9% (3.4 million) | 23.6% (13.6 million) | 19.1% (11.0 million) | 42.7% (24.6 million) |
| 35% | 27.9% (16.1 million) | 9.3% (5.4 million) | 37.2% (21.4 million) | 15.7% (9.0 million) | 52.9% (30.5 million) |

## Each step alone, images a second

Each step's own images: a very small video has every 10th 4th image, and the finder looks at one image a second, twice. "Read again" is a 4th file's last read before it is deleted, in the runs after the test only.

| Preset, quality, encoder level | sums | encode small | encode very small | decode small | decode very small | find | write | read again | pack |
|---|---|---|---|---|---|---|---|---|---|
| 8, 20, 0 | 1,672 to 2,584 | 75 to 94 | 378 to 461 | 373 to 505 | 3,435 to 4,919 | 798 to 903 | 38,228 to 62,545 | 5,482 to 8,297 | 277 to 381 |
| 8, 28, 0 | 1,672 to 2,584 | 188 to 191 | 541 to 583 | 2,452 to 2,689 | 5,671 to 6,455 | 945 to 1,045 | 252,468 to 258,904 | 5,482 to 8,297 | 277 to 381 |
| 8, 35, 0 | 1,672 to 2,584 | 234 to 238 | 518 to 617 | 2,351 to 3,311 | 4,781 to 7,122 | 892 to 997 | 135,157 to 375,726 | 5,482 to 8,297 | 277 to 381 |
| 10, 20, 0 | 1,672 to 2,584 | 282 to 318 | 747 to 847 | 759 to 885 | 4,669 to 6,298 | 1,060 to 1,100 | 63,339 to 67,227 | 5,482 to 8,297 | 277 to 381 |
| 10, 28, 0 | 1,672 to 2,584 | 349 to 394 | 851 to 982 | 2,036 to 2,319 | 4,923 to 6,831 | 826 to 1,008 | 303,391 to 304,200 | 5,482 to 8,297 | 277 to 381 |
| 10, 35, 0 | 1,672 to 2,584 | 396 to 409 | 708 to 824 | 1,906 to 1,968 | 3,886 to 5,255 | 843 to 861 | 286,729 to 330,929 | 5,482 to 8,297 | 277 to 381 |
| 12, 20, 0 | 1,672 to 2,584 | 268 to 283 | 865 to 1,047 | 616 to 716 | 3,847 to 5,953 | 890 to 921 | 61,898 to 77,907 | 5,482 to 8,297 | 277 to 381 |
| 12, 28, 0 | 1,672 to 2,584 | 388 to 495 | 1,132 to 1,225 | 2,246 to 2,545 | 4,861 to 7,591 | 944 to 1,025 | 283,825 to 311,823 | 5,482 to 8,297 | 277 to 381 |
| 12, 35, 0 | 1,672 to 2,584 | 502 to 625 | 985 to 1,507 | 1,661 to 3,436 | 3,200 to 8,320 | 556 to 1,017 | 7,195 to 303,639 | 5,482 to 8,297 | 277 to 381 |

## The copies

Differences are the largest / the median. "Good" is as the design's §16 has it: the same found, and every difference inside its limit.

| Preset, quality, encoder level | kB an image, small | very small | pupil, % (limit 1) | fine sideways, µm (limit 12.2) | fine up and down, µm (limit 9.8) | coarse sideways, µm (limit 7.6) | coarse up and down, µm (limit 6.1) | Good | Found in one only |
|---|---|---|---|---|---|---|---|---|---|
| 8, 20, 0 | 18.15 | 1.22 | 0.23 / 0.03 | 7.05 / 2.01 | 7.25 / 1.84 | 6.74 / 1.08 | 16.11 / 0.85 | 119 of 120 | 0 |
| 8, 28, 0 | 0.55 | 0.88 | 0.35 / 0.04 | 12.17 / 2.27 | 12.49 / 2.54 | 12.86 / 1.27 | 29.35 / 1.26 | 112 of 120 | 0 |
| 8, 35, 0 | 0.31 | 0.69 | 0.46 / 0.03 | 11.85 / 2.93 | 9.47 / 2.53 | 7.02 / 1.47 | 32.67 / 1.53 | 116 of 120 | 0 |
| 10, 20, 0 | 15.34 | 1.14 | 0.48 / 0.04 | 13.96 / 2.70 | 10.56 / 2.52 | 10.71 / 1.25 | 41.32 / 1.09 | 113 of 120 | 0 |
| 10, 28, 0 | 0.72 | 0.86 | 0.32 / 0.04 | 11.55 / 3.33 | 15.18 / 2.79 | 10.02 / 1.42 | 27.43 / 1.18 | 114 of 120 | 0 |
| 10, 35, 0 | 0.32 | 0.66 | 0.47 / 0.05 | 19.21 / 3.03 | 12.17 / 3.04 | 11.87 / 1.43 | 28.15 / 1.36 | 104 of 120 | 0 |
| 12, 20, 0 | 17.26 | 1.14 | 0.28 / 0.04 | 12.80 / 2.50 | 15.22 / 2.48 | 6.38 / 1.14 | 27.71 / 1.08 | 115 of 120 | 0 |
| 12, 28, 0 | 1.15 | 0.85 | 0.23 / 0.04 | 22.02 / 3.37 | 13.51 / 2.37 | 9.28 / 0.98 | 10.38 / 1.34 | 110 of 120 | 0 |
| 12, 35, 0 | 0.34 | 0.66 | 0.61 / 0.06 | 90.04 / 3.06 | 92.61 / 3.06 | 13.30 / 1.56 | 46.57 / 1.23 | 100 of 120 | 0 |

- **What:** two simulated eyes, 6 s of each, 1200 x 478 pixels, 8 bits, 1000 a second, with noise, blinks, gaze that moves and that sway; 4th images in files of
  6 s, 2 worked on at once. An original packs to 50% of its size. 10 images a second were compared; the check that is timed has one.
- **With:** SVT-AV1 v4.3.0 (release); dav1d 1.5.5; `xgaze-copy`, packing with 1 thread, and `xgaze-find` of this build. Python stands between them, as it will not in `xgaze-copy`: what it costs is in the figures.
  "Encoder level" is SVT-AV1's `--lp`, how much it does side by side and no count of threads; 0 is its own choice. BLAKE2b stands in for BLAKE3.
- **Every image's size and time stamp came back from the encoder as it was given.** It is told 60 images a second, since it takes no more than 240.
- Before each step that is timed, what had been written or read was put on the drive and let go of from memory, file by file (`posix_fadvise`).
- **Not in it:** a network, unless the second folder is on one; copying the 4th images of kept stretches out, reading them back and comparing them; keeping one whole image a second; the tables of rows and
  their comparison with `live.bin`; the very small video's gray levels against the original; `DONE`'s and `VIDEO_DONE`'s sums; the start's 2 minutes and the end's 30 s, which are kept whole; patches; deleting.
- **Machine:** aarch64, 14 cores, Linux aarch64, nothing done to keep it quiet. Load over the last
  minute: 2.2 before, 11.9 after.
- **Build:** Release, commit 1c848f3. **Script:** `tools/measure_after.py`. The numbers: `2026-12-25-after-a-session.json`.
- It could use 3 cores. A Linux container on a development laptop that other work kept busy. It was started through the lab's queue for long tests (labrun, 3 slots) and ran at a lowered priority (nice 10). The load above is that of the container's machine; the laptop's own was between 8 and 31 over the last minute, on 14 cores. The tool is the one committed with this record.
