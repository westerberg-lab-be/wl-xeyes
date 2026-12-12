"""Writes `tests/golden/files-v1/`: the same 2 simulated seconds as a session at 1000 images a second and at 500.

    python tools/make_golden_session.py

In each eye are one blink, one loss of P4 alone, one image that never came and one that came late, and on the barcode
line two codes. A simulated rig answers time messages, more often than a real one is asked, and near the end its clock is
set. `what.json` says where. The video is cut short after a few images and the patches after half a second,
as the sessions' own events say, so that the files fit a repository; the rows are all there. For whoever reads these
files (`docs/contracts/xeyes-files.md`), and for `tests/test_files.py`. A new one differs in its times and its number.
"""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests"))

import sessions  # noqa: E402
from pictures import program  # noqa: E402

from wl_xeyes.rawvideo import Eye  # noqa: E402

GOLDEN = ROOT / "tests" / "golden" / "files-v1"
SECONDS, VIDEO_IMAGES, PATCHES_MS, FIRST_PULSE = 2, 1, 500, 5000
#: In ms from the first image, which is pulse 5000 at either rate. The lids take 30 ms to shut and 60 to open.
EYES = {
    "left": {"shut_ms": [150, 170], "p4_lost_ms": [330, 342], "dropped_ms": 400, "late_ms": 440},
    "right": {"shut_ms": [190, 210], "p4_lost_ms": [350, 360], "dropped_ms": 420, "late_ms": 460},
}
#: The rig's clock is 37 s ahead, and set on by 50 ms at 1790 ms: the answer at 1800 ms shows it. Trust needs half a second of
#: images and ten answers, so it is there from about 500 ms until then; the second before its end does not count (`promised`).
RIG = {"ahead_ms": 37_000, "asked_every_ms": 20, "answers_from_ms": 100, "set_at_ms": 1790, "set_by_ms": 50}
BARCODES = [{"starts_ms": 500, "value": 305419896}, {"starts_ms": 1500, "value": 305419897}]


def line(ms: float) -> bool:
    """wl-sync's barcode frame: high 10 ms, low 10, 32 bits of 5 ms with the highest first, low 10, high 10."""
    for code in BARCODES:
        at = ms - code["starts_ms"]
        if 0 <= at < 10 or 190 <= at < 200:
            return True
        if 20 <= at < 180:
            return bool(code["value"] >> (31 - int((at - 20) // 5)) & 1)
    return False


def main() -> None:
    shutil.rmtree(GOLDEN, ignore_errors=True)
    (GOLDEN / "storage").mkdir(parents=True)
    for rate in (1000, 500):
        with tempfile.TemporaryDirectory() as made:
            folder, period = Path(made), 1000 // rate
            for name, has in EYES.items():
                sessions.draw(
                    folder / f"{name}.ximg", Eye[name.upper()], SECONDS * rate, az=2.0 if name == "right" else 0.0,
                    blink_at=has["shut_ms"][0], p4_gone=range(has["p4_lost_ms"][0] // period, has["p4_lost_ms"][1] // period),
                    dropped={has["dropped_ms"] // period}, late={has["late_ms"] // period}, first_pulse=FIRST_PULSE,
                    rate_hz=rate, line=line)
            settings = sessions.settings_file(
                folder, sessions.camera_file(folder, rate_hz=rate),
                'barcode_bit = 0\nbarcode_inverted = false\nbarcode_read_at = "start of exposure (simulated)"\n')
            subprocess.run([
                program("xeyes_record_tool"), "path", folder / "left.ximg", folder / "right.ximg", settings,
                GOLDEN / f"{rate}" / "xeyes", "example", GOLDEN / "storage", f"{rate}", str(VIDEO_IMAGES),
                str(PATCHES_MS // period), folder / "messages", *(str(RIG[name]) for name in (
                    "asked_every_ms", "answers_from_ms", "set_at_ms", "set_by_ms"))], check=True)
    what = {"seconds": SECONDS, "first_pulse": FIRST_PULSE, "video_images": VIDEO_IMAGES, "patches_ms": PATCHES_MS,
            "eyes": EYES, "barcodes": BARCODES, "rig": RIG}
    (GOLDEN / "what.json").write_text(json.dumps(what, indent=1) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
