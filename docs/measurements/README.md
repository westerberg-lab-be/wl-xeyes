# Measurements

One folder per machine, one file per measurement: `<machine>/<YYYY-MM-DD>-<what>.md`, with the raw
output beside it. A record names the script in `tools/` that made it, the commit, the machine, its
load, and the settings. Machines are named by kind (`dev-mac`, `linux-bench`), never by host name.

`simulation/` holds arithmetic on model eyes, the same on every machine. **It is no measurement**, and each
record there says so first.

## Between two PCs

`tools/measure_clock.py`, `measure_path.py` and `measure_transport.py` measure the cable from the tracker's PC to the rig's. Run
alone they use **loopback: one machine, no cable**, and their records say so. Between two Linux PCs, with this repository
built on both:

1. On the rig's PC: `build/xgaze-measure rig --at 0.0.0.0:9200`
2. On the tracker's PC, one after the other, with the rig's PC's address on that cable for `HOST`:
   - `python tools/measure_clock.py --machine linux-pair --cable HOST:9200 --seconds 3600`
   - `python tools/measure_path.py --machine linux-pair --cable HOST:9200 --seconds 600`
   - `python tools/measure_transport.py --machine linux-pair --cable HOST:9200`
3. Stop the first with Ctrl-C. The records are `linux-pair/<date>-<what>-cable.md`.

## Hours of writing

`tools/measure_write.py` runs the tracker and its recorder at full rate, two simulated cameras of 800 x 620 pixels at 1000 a second, 0.99 GB/s, and looks
through every file it wrote: each image is in them once, or counted as lost. **The plan's 8 hours need a Linux PC with two fast drives**, the system and the
measurements on one and the video on the other, as the tracker's PC will have them. With this repository built there, and nothing else running:

```sh
python tools/measure_write.py --machine linux-two-drives --seconds 28800 \
    --session /mnt/drive-1/xgaze-test/one/xeyes --storage /mnt/drive-2/xgaze-test
```

- Each video file is looked through, pushed to the drive and then emptied, so 215 GB free on the second drive are enough (two minutes of 60 GB, and the patches' 70 GB).
  29 TB are written to it all the same, which wears a drive: the PI chooses which.
- `--whole` keeps every file and leaves it to the system when to write it, both as in a session (XY-029), and shows a drive that gets slower as it fills. Eight hours of that need 29 TB free; one hour, 4 TB.
- It ends with 0 only if the count of what was lost is true. **None lost is the target**, and the record's table says how many there were, and when: the
  second-by-second numbers are in the `.csv` beside it.
- Both folders are new ones, and are removed at the end.

`tools/measure_copy.py` times `xgaze-copy` from one folder to another. For the real storage: `--machine linux-nas --here /mnt/drive-2/xgaze-test --there
/mnt/nas/xgaze-test --what "the lab's storage" --seconds 60`.

## The work after a session

`tools/measure_after.py` says whether a PC gets through a day's work in the night after it: 8 hours of two eyes copied, packed, made small, checked and sent
within 14 hours (TARGET). **This figure decides which tracker PC is bought.** It needs SVT-AV1 and dav1d ([dependencies](../dependencies.md)) and this
repository built, optimized. On a PC that may become the tracker's, with nothing else running:

```sh
python tools/measure_after.py --machine linux-candidate --tracker-pc --at-once 4 \
    --here /mnt/drive-2/xgaze-test --there /mnt/nas/xgaze-test
```

- Two minutes of images are drawn first, which can take longer than the rest, and need about 120 GB on the first folder and half of that on the second. Both folders are new ones, and are
  removed at the end.
- It draws one file of each eye for each minute, so `--at-once` helps only up to twice `--minutes`. More at once is what fills a PC with many cores: try some numbers.
- **"Together, every 4th image packed too" is the figure held against the 14 hours.** So it is for every session until the one-time test has passed, and always for one at `original`. "Together, after the one-time test" is
  the easier case later. Each step alone shows what to make quicker.
- **Judge by a row with at least 5 kB an image**, the least that the design reckons with; the record marks the others. Simulated eyes change too little from image to image, so high quality numbers look better and quicker there than they will be.
- Each choice is timed twice (`--repeat`), and the record has the least and the most. Before each timed step, what had been read is let go of from memory, on Linux.
- `--tracker-pc` refuses a build that is not Release and less than two minutes, and says so if something else runs. **Don't start it through a queue that lowers its priority** (`nice`).
- **Without `--tracker-pc` the record calls itself a trial of the tool**, and it is one. Put in `--note` whatever else ran, and how loaded the PC was.

## What there is

**Nothing has been measured on a rig, a camera or an eye.** Numbers in the design are targets. `dev-mac/` times the
finder on a development machine, on simulated pictures: it says nothing of the tracker PC. So do its records of writing at full rate (a minute, not hours), of
the copying, and of the compressors, which were chosen there on simulated pictures. It also holds the three cable tools'
loopback records, which say only that those tools work. `dev-mac-container/` has a trial of the tool for the work after a session, on 3 cores of a loaded
laptop, at a lowered priority.
