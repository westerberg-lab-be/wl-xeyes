#!/usr/bin/env python3
"""Whether a session at full rate gets onto the drives whole, for as long as it is asked to, and the record of it.

    python tools/measure_write.py --machine dev-mac --seconds 60 --session FOLDER --storage FOLDER [--file-seconds 1]

The tracker and its recorder run at the example camera's full size and rate on pictures of two simulated eyes, 0.99 GB/s. Every
image must be in the files exactly once, or be counted as lost: the tool looks through each file and says so. **It empties each file
it has looked through**, once it is on the drive and not only in memory, so that hours fit on a drive with room for four files. `--whole`
keeps them all and leaves the drive to the system, as a session does. Both folders must be new, and are removed at the end.
"""

from __future__ import annotations

import argparse
import datetime
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

import cable
import measure_path
import numpy as np

from wl_xeyes import cameras

#: One eye's video file of the example camera, for each second in it.
CAMERA = cameras.load(measure_path.CAMERA)
BYTES_A_SECOND = (48 + CAMERA.width_px * CAMERA.height_px) * CAMERA.rate_hz


def write(seconds: float, session: Path, storage: Path, file_seconds: float, whole: bool) -> tuple[np.ndarray, dict[str, float], str]:
    """Writes it. A row a second, what was counted, and that in words."""
    storage.mkdir(parents=True)
    with tempfile.TemporaryDirectory() as temporary:
        left, right = measure_path.videos(Path(temporary))
        settings = Path(temporary) / "settings.toml"
        # Nothing is given up as the drive fills: what is measured is the drive.
        none = "".join(f"space_{name} = 0\n" for name in ("warn_hours", "condense_minutes", "patches_hours", "rows_hours"))
        settings.write_text(f'camera = "{measure_path.CAMERA}"\n{none}', encoding="utf-8")
        done = subprocess.run([cable._program(), "write", "--seconds", str(seconds), "--settings", settings, "--left", left, "--right", right,
                               "--session", session, "--storage", storage, "--file-seconds", str(file_seconds), "--reuse", "no" if whole else "yes"],
                              capture_output=True, text=True)
    said = done.stderr.strip().splitlines()[-1] if done.stderr.strip() else ""
    if done.returncode != 0:
        raise SystemExit(done.stderr)
    counted = {name.strip(): float(value) for name, value in re.findall(r"([a-z][a-z ]*?) ([\d.]+)", said)}
    return np.array([line.split() for line in done.stdout.splitlines()], dtype=np.int64), counted, said


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--machine", required=True, help="the kind of machine, never its name: dev-mac, linux-two-drives")
    parser.add_argument("--session", type=Path, required=True, help="a new folder on the drive for measurements, ending in /xeyes")
    parser.add_argument("--storage", type=Path, required=True, help="a new folder on the drive for video and patches")
    parser.add_argument("--seconds", type=int, default=60)
    parser.add_argument("--file-seconds", type=float, default=60, help="how long each video file is. A session's are 60 s")
    parser.add_argument("--whole", action="store_true", help="keep every file until the end: 3.6 TB an hour")
    parser.add_argument("--date", default=datetime.date.today().isoformat())
    args = parser.parse_args(argv)
    build = cable._build()
    for folder in (args.session, args.storage):
        if folder.exists():
            raise SystemExit(f"{folder} is there already: give a new folder, for it is removed at the end")
    place = args.storage.absolute()
    while not place.exists():
        place = place.parent
    needs = 2 * BYTES_A_SECOND * (args.seconds if args.whole else min(args.seconds, 2 * args.file_seconds + 5)) + 2.4e6 * args.seconds
    if shutil.disk_usage(place).free < 1.1 * needs:
        raise SystemExit(f"that needs {1.1 * needs / 1e9:.0f} GB free where --storage is. Try a shorter --file-seconds")
    before = os.getloadavg()[0]
    try:
        rows, counted, said = write(args.seconds, args.session, args.storage, args.file_seconds, args.whole)
    finally:
        shutil.rmtree(args.storage, ignore_errors=True)
        shutil.rmtree(args.session, ignore_errors=True)
    lost = np.diff(rows[:, 3] + rows[:, 4], prepend=0)
    folder = cable.RECORDS / args.machine
    folder.mkdir(parents=True, exist_ok=True)
    name = f"{args.date}-write"
    (folder / f"{name}.csv").write_text("second,left_given,right_given,left_lost,right_lost,rows_lost\n" + "".join(
        ",".join(map(str, row)) + "\n" for row in rows.tolist()), encoding="utf-8")
    rig = "" if args.machine != "dev-mac" else """**A development machine, not the recording PC: this says nothing of the rig and is never quoted for it.** It shows that the tool and
the recorder work, and what they count.

"""
    (folder / f"{name}.md").write_text(f"""# A session written at full rate ({args.date}, {args.machine})

{rig}| | | TARGET |
|---|---|---|
| How long | {args.seconds:,} s | 28,800 s |
| Written | {counted['written']:,.0f} images, {counted['together']:,.1f} GB, {counted['together'] / counted['in']:.2f} GB/s | 0.99 GB/s |
| **Images lost** | **{counted['lost']:,.0f}** of {counted['given']:,.0f} | 0 |
| Rows lost, patches lost | {counted['rows lost']:,.0f}, {counted['patches lost']:,.0f} | 0, 0 |
| Seconds in which an image was lost | {np.count_nonzero(lost)} | 0 |
| The last of it on the drive | {counted['the last of it on the drive']:.1f} s after the end | |

- **What:** `Tracker` and `Recorder`, real clock, {CAMERA.rate_hz:g} images a second of {CAMERA.width_px} x {CAMERA.height_px} pixels from each of two simulated cameras. Every
  video file was looked through: each image is in them once, or counted as lost. Files of {args.file_seconds:g} s, {"kept to the end" if args.whole else "each pushed to the drive, then emptied"}.
- **In its own words:** {said}.
{cable.conditions(before, "tools/measure_write.py")} Second by second: `{name}.csv`.
- `{build}` is the only build whose speed means anything. {CAMERA.name} is no camera anybody has.
""", encoding="utf-8")
    print(folder / f"{name}.md")


if __name__ == "__main__":
    main()
