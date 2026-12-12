# Measurements

One folder per machine, one file per measurement: `<machine>/<YYYY-MM-DD>-<what>.md`, with the raw
output beside it. A record names the script in `tools/` that made it, the commit, the machine, its
load, and the settings. Machines are named by kind (`dev-mac`, `linux-bench`), never by host name.

`simulation/` holds arithmetic on model eyes, the same on every machine. **It is no measurement**, and each
record there says so first.

**Nothing has been measured on a rig, a camera or an eye.** Numbers in the design are targets. `dev-mac/` times the
finder on a development machine, on simulated pictures: it says nothing of the tracker PC.
