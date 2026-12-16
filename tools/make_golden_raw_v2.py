"""Writes `tests/golden/raw-v2/`: three images of raw video version 2 in each of three pixel layouts, whose pixels follow the rule
in their `.json`, so a reader can check every value without trusting ours (`docs/contracts/raw-video.md`).

    python tools/make_golden_raw_v2.py

`mono16` holds 12 bits, as a 12-bit camera sends them unpacked. The third image of each has a frame skipped, and nothing known of
its arrival, triggers or gain. For `tests/test_rawvideo.py`, which reads them in both languages.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

from wl_xeyes import rawvideo  # noqa: E402
from wl_xeyes.rawvideo import PixelFormat, Record  # noqa: E402

OUT = ROOT / "tests" / "golden" / "raw-v2"
RULE = "(37 x + 11 y + 50 n) mod 2^bits, n the image's place from 0"


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    for name, bits in (("mono8", 8), ("mono10p", 10), ("mono16", 12)):
        images = [dict(eye=0, barcode=n, frame=80001 + n + (n == 2), pulse=220456 + n + (n == 2),
                       camera_ns=-7000000 + 1000000 * n, exposure_ns=850000, width=21, height=5,
                       arrived_ns=(887654321000 + 1000000042 * n) if n < 2 else 0,
                       bits=bits, pixel_format=name, lines=0b101 ^ n, lines_read=0b111,
                       triggers=(70000 + n) if n < 2 else rawvideo.TRIGGERS_UNKNOWN,
                       gain_mdb=(-1500 + 250 * n) if n < 2 else rawvideo.GAIN_UNKNOWN) for n in range(3)]
        records = []
        for n, r in enumerate(images):
            layout = PixelFormat[r["pixel_format"].upper()]
            values = np.array([(37 * x + 11 * y + 50 * n) % 2 ** r["bits"] for y in range(r["height"]) for x in range(r["width"])])
            records.append(Record(**{**r, "pixel_format": layout}, pixels=rawvideo.lay_out(values, layout)))
        (OUT / f"{name}.json").write_text(json.dumps({"format": 2, "pixel": RULE, "images": images}, indent=1) + "\n", encoding="utf-8")
        rawvideo.write(OUT / f"{name}.bin", records)


if __name__ == "__main__":
    main()
