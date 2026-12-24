#!/usr/bin/env python3
"""How fast `xgaze-copy` takes a session's video to another place, and the record of it.

    python tools/measure_copy.py --machine dev-mac --here FOLDER --there FOLDER [--seconds 4]

`--here` is a new folder on the recording PC's drive, `--there` one on the lab's storage, or on whatever stands in for it. Both are
removed at the end. It records some seconds of two simulated eyes at full rate (0.99 GB for each second), and copies them.
"""

from __future__ import annotations

import argparse
import datetime
import os
import re
import shutil
import subprocess
from pathlib import Path

import cable
import measure_write


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--machine", required=True, help="the kind of machine, never its name: dev-mac, linux-nas")
    parser.add_argument("--here", type=Path, required=True)
    parser.add_argument("--there", type=Path, required=True)
    parser.add_argument("--what", default="another folder of the same drive", help="what --there is, for the record: never an address or a name")
    parser.add_argument("--seconds", type=int, default=4)
    parser.add_argument("--threads", type=int, default=0, help="0: as many as xgaze-copy takes by itself")
    parser.add_argument("--date", default=datetime.date.today().isoformat())
    args = parser.parse_args(argv)
    cable._build()
    for folder in (args.here, args.there):
        if folder.exists():
            raise SystemExit(f"{folder} is there already: give a new folder, for it is removed at the end")
    copy = cable._program("xgaze-copy")
    before = os.getloadavg()[0]
    try:
        measure_write.write(args.seconds, args.here / "one" / "xeyes", args.here / "storage", 2, whole=True)
        args.there.mkdir(parents=True)
        subprocess.run([copy, "--mark", args.there], check=True, capture_output=True)
        done = subprocess.run([copy, "--from", args.here / "storage" / "written", "--to", args.there / "one", "--threads", str(args.threads)],
                              capture_output=True, text=True)
        if done.returncode != 0:
            raise SystemExit(done.stdout + done.stderr)
    finally:
        shutil.rmtree(args.here, ignore_errors=True)
        shutil.rmtree(args.there, ignore_errors=True)
    said = done.stdout.strip().splitlines()[-1]
    recorded, stored, copying, checking = map(float, re.search(r"([\d.]+) GB as ([\d.]+) GB.*took ([\d.]+) s, checking ([\d.]+) s", said).groups())
    folder = cable.RECORDS / args.machine
    folder.mkdir(parents=True, exist_ok=True)
    rig = "" if args.machine != "dev-mac" else """**A development machine and no network: this says nothing of the recording PC or of the lab's storage, and is never quoted for
them.** It shows that the tool works.

"""
    (folder / f"{args.date}-copy.md").write_text(f"""# From the recording PC to the lab's storage ({args.date}, {args.machine})

{rig}| | Of the video as recorded | TARGET |
|---|---|---|
| Read, packed and written, synced | {recorded / copying:.2f} GB/s | 0.28 GB/s |
| Read back, unpacked and compared | {recorded / checking:.2f} GB/s | 0.28 GB/s |
| Both, one after the other | {recorded / (copying + checking):.2f} GB/s | |
| Size there | {stored / recorded:.1%} of the recording, {recorded / stored:.2f} times smaller | |

- **What:** `xgaze-copy` on {recorded:.1f} GB from {args.seconds} s of two simulated eyes, to {args.what}. The copy was read back with the PC's memory of
  it let go first. {"As many threads as it takes by itself" if not args.threads else f"{args.threads} threads"}.
- **In its own words:** {said}.
- The pictures are simulated, with noise like the design's. **Real ones may pack better or worse**, and size and speed with them.
{cable.conditions(before, "tools/measure_copy.py")}
""", encoding="utf-8")
    print(folder / f"{args.date}-copy.md")


if __name__ == "__main__":
    main()
