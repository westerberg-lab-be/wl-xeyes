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

1. On the rig's PC: `build/xeyes-measure rig --at 0.0.0.0:9200`
2. On the tracker's PC, one after the other, with the rig's PC's address on that cable for `HOST`:
   - `python tools/measure_clock.py --machine linux-pair --cable HOST:9200 --seconds 3600`
   - `python tools/measure_path.py --machine linux-pair --cable HOST:9200 --seconds 600`
   - `python tools/measure_transport.py --machine linux-pair --cable HOST:9200`
3. Stop the first with Ctrl-C. The records are `linux-pair/<date>-<what>-cable.md`.

## What there is

**Nothing has been measured on a rig, a camera or an eye.** Numbers in the design are targets. `dev-mac/` times the
finder on a development machine, on simulated pictures: it says nothing of the tracker PC. It also holds the three cable tools' loopback records, which say
only that those tools work.
