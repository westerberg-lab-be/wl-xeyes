#!/usr/bin/env python3
"""How long a sample takes from the image in memory to the rig's side of the cable, and the record of it.

    python tools/measure_path.py --machine dev-mac [--cable HOST:PORT] [--seconds 60]

`tools/cable.py` says how to run it between two PCs. The tracker itself runs, at the example camera's full size and rate, on
pictures of two simulated eyes held in memory. The rig's end says when each sample came, by its own clock; the sample says when its
image was, by the same clock as the tracker knows it. So **each time here is off by as much as that clock's error**, which is given
beside it. A sample sent before the rig's clock is trusted is left out.
"""

from __future__ import annotations

import tempfile
from pathlib import Path

import cable
import numpy as np

from wl_xeyes import cameras, live, rawvideo, simeyes, simmotion

CAMERA = cable.ROOT / "cameras" / "example.toml"
PICTURES = 100
#: The plan's, for both eyes measured until the sample is there: the middle, and 99.9%.
TARGETS = {50.0: "200 µs", 99.9: "800 µs"}


def videos(folder: Path) -> list[Path]:
    """The same tenth of a second of both eyes, as raw video."""
    camera = cameras.load(CAMERA)
    paths = []
    for eye in rawvideo.Eye:
        rng = np.random.default_rng(int(eye))
        trace = simmotion.trace(PICTURES / camera.rate_hz, camera.rate_hz, rng)[:PICTURES]
        exposure = round(camera.exposure_ms * 1e6)
        records = []
        for k, state in enumerate(trace):
            pixels = simeyes.render(camera, simeyes.Eye(), state, rng)[0].tobytes()
            start = 1_000_000_000 + round(k * 1e9 / camera.rate_hz)
            records.append(rawvideo.pack(rawvideo.Record(eye, live.Barcode.UNKNOWN, k, k, start, exposure, camera.width_px, camera.height_px,
                                                         start, pixels)))
        paths.append(folder / f"{eye.name.lower()}.raw")
        paths[-1].write_bytes(b"".join(records))
    return paths


def main(argv: list[str] | None = None) -> None:
    with cable.run("path", __doc__, argv, seconds=60) as (run, args), tempfile.TemporaryDirectory() as temporary:
        folder = Path(temporary)
        left, right = videos(folder)
        (folder / "settings.toml").write_text(f'camera = "{CAMERA}"\n', encoding="utf-8")
        rows, lost = run.measure("path", "--rig", run.rig, "--seconds", args.seconds, "--settings", folder / "settings.toml", "--left", left,
                                 "--right", right)
    _, whole, sending, error = rows.T
    camera = cameras.load(CAMERA)
    table = ["| | Image in memory until there | Of that, both eyes measured until there | TARGET for the second |", "|---|---|---|---|"]
    for one, two in zip(cable.spread(whole), cable.spread(sending, TARGETS), strict=True):
        table.append(f"| {one[0]} | {one[1]} | {two[1]} | {two[2]} |")
    run.write("How long a sample takes to the rig's side of the cable", f"""
{chr(10).join(table)}

- **Each time is off by up to the error of the rig's clock**, as stated with the samples: middle {np.median(error) / 1e3:.0f} µs, most {error.max() / 1e3:.0f} µs.
- **What:** `Tracker`, with its five threads, real clock, {camera.rate_hz:g} images a second of {camera.width_px} x {camera.height_px} pixels from each of two simulated
  cameras, for {args.seconds} s. "In memory" is the later eye's image. A camera's own delay is not in it, nor wl-xcon's reading.
- **Counted:** {lost}. A sample waits 0.5 ms for an eye that is late and goes without it; that wait is in its time here.
""", "from_us,from_image,from_measured", cable.counted(whole, sending),
              "python tools/measure_path.py --machine linux-pair --cable HOST:9200 --seconds 600")


if __name__ == "__main__":
    main()
