#!/usr/bin/env python3
"""Write the live sample's golden files, `tests/golden/live-v1/`, or check them.

    python tools/make_golden.py           write <name>.bin and <name>.json for each message below
    python tools/make_golden.py --check   change nothing; exit 1 and name every file that differs

Both languages' tests read these, and so will wl-xcon's. Every number here is an example: none is a
camera's, an animal's or a measurement. Each fits a 32-bit float exactly, so the JSON's are the message's."""

from __future__ import annotations

import argparse
import json
import math
import sys
from dataclasses import asdict, replace
from pathlib import Path

from wl_xgaze import live
from wl_xgaze.live import Barcode, EyeSample, Flag, Mark, Message, PulseMark, SaidBy, Sample, Tracker

GOLDEN = Path(__file__).resolve().parent.parent / "tests" / "golden" / "live-v1"
NAN = math.nan
NOWHERE = (NAN, NAN)
GOOD_CLOCK = Flag.IN_STEP | Flag.CLOCK_TRUSTED

LEFT = EyeSample(
    fine_mark=Mark.GOOD, coarse_mark=Mark.GOOD, said_by=SaidBy.MEASURED, lamp=1,
    fine=(-12.375, 4.25), coarse=(18.5, -7.125), fine_confidence=0.9375, coarse_confidence=0.875,
    pupil_mm=3.5, lid_upper_mm=2.75, lid_lower_mm=-3.25, torsion_deg=NAN, p1=(401.625, 298.75),
)
RIGHT = EyeSample(
    fine_mark=Mark.GOOD, coarse_mark=Mark.GOOD, said_by=SaidBy.MEASURED, lamp=1,
    fine=(-11.0625, 5.5), coarse=(16.25, -6.375), fine_confidence=0.96875, coarse_confidence=0.8125,
    pupil_mm=3.625, lid_upper_mm=2.5, lid_lower_mm=-3.125, torsion_deg=NAN, p1=(389.5, 305.1875),
)
P4_LOST = {"fine_mark": Mark.P4_LOST, "fine": NOWHERE, "fine_confidence": 0.0}
#: Both signals and P1 gone. What is left of a blink is where the lids are.
GONE = P4_LOST | {"coarse": NOWHERE, "coarse_confidence": 0.0, "pupil_mm": NAN, "p1": NOWHERE}
BLINK = GONE | {"fine_mark": Mark.BLINK, "coarse_mark": Mark.BLINK, "lid_upper_mm": 0.25}
NO_IMAGE = GONE | {
    "fine_mark": Mark.NO_IMAGE, "coarse_mark": Mark.NO_IMAGE, "lid_upper_mm": NAN, "lid_lower_mm": NAN,
}

NEWEST = Sample(
    pulse=120456, mid_ns=987_654_321_000, error_ns=20_000, gap=0, barcode=Barcode.HIGH, flags=GOOD_CLOCK,
    left=LEFT, right=RIGHT,
)
ONE = Message(
    tracker=Tracker.WL_XGAZE, version=(0, 1, 2), setup=3, settings=41, run=0x1A2B3C4D, rate_hz=1000,
    um_per_px=(30.0, 30.5), optical_setup=0, sent_ns=987_656_789_012, samples=(NEWEST,),
)


def _before(n: int) -> Sample:
    """The good sample `n` pulses before the newest: every eye's numbers a little different."""
    step = n / 16
    return replace(
        NEWEST, pulse=NEWEST.pulse - n, mid_ns=NEWEST.mid_ns - n * 1_000_000, barcode=Barcode(n // 2 % 2),
        left=replace(LEFT, fine=(LEFT.fine[0] + step, LEFT.fine[1] - step)),
        right=replace(RIGHT, fine=(RIGHT.fine[0] + step, RIGHT.fine[1] - step)),
    )


def _one(**changes) -> Message:
    return replace(ONE, samples=(replace(NEWEST, **changes),))


def messages() -> dict[str, Message]:
    blinking = [
        replace(s, left=replace(LEFT, **BLINK), right=replace(RIGHT, **BLINK)) for s in (_before(0), _before(1))
    ]
    inferred = {"said_by": SaidBy.INFERRED, "fine_confidence": 1.0, "coarse_confidence": 1.0,
                "pupil_mm": NAN, "lid_upper_mm": NAN, "lid_lower_mm": NAN}
    certain, in_doubt = {"pulse_mark": PulseMark.CERTAIN}, {"pulse_mark": PulseMark.NOT_CERTAIN}
    # An eye in doubt by one pulse, at 1000 a second: no vergence, the time not promised, its error a period wider.
    one_off = {"flags": Flag(0), "error_ns": NEWEST.error_ns + 1_000_000}
    return {
        "one_good": ONE,
        "five_good": replace(ONE, samples=tuple(_before(n) for n in range(5))),
        "p4_lost_left": _one(left=replace(LEFT, **P4_LOST)),
        # The two newest of three: the blink has just begun.
        "blink_both": replace(ONE, samples=(*blinking, _before(2))),
        "one_eye_no_image": _one(flags=Flag.CLOCK_TRUSTED, right=replace(RIGHT, **NO_IMAGE)),
        "clock_unknown": _one(error_ns=live.ERROR_UNKNOWN, flags=Flag.IN_STEP, barcode=Barcode.UNKNOWN),
        "from_openiris": replace(
            _one(error_ns=live.ERROR_UNKNOWN, flags=Flag.ARRIVAL_TIME, barcode=Barcode.UNKNOWN,
                 left=replace(LEFT, **inferred), right=replace(RIGHT, **inferred)),
            tracker=Tracker.OPENIRIS, version=(0, 0, 0), setup=0, settings=0, rate_hz=0, um_per_px=NOWHERE,
        ),
        "gap_saturated": _one(gap=live.GAP_MAX),
        # Its optics and lamp stated in the settings: the id of the golden sessions' (tests/golden/files-v1/, `optical_setup`).
        "optical_setup_stated": replace(ONE, optical_setup=0xA2EB68C5),
        # With an eye box: what each eye says of its pulse.
        "pulse_certain_both": _one(left=replace(LEFT, **certain), right=replace(RIGHT, **certain)),
        "pulse_in_doubt_left": _one(**one_off, left=replace(LEFT, **in_doubt), right=replace(RIGHT, **certain)),
        "pulse_in_doubt_beside_no_image": _one(**one_off, left=replace(LEFT, **in_doubt), right=replace(RIGHT, **NO_IMAGE)),
    }


def _plain(value):
    if isinstance(value, dict):
        return {key: _plain(v) for key, v in value.items()}
    if isinstance(value, (list, tuple)):
        return [_plain(v) for v in value]
    if isinstance(value, float):
        return None if math.isnan(value) else value
    return int(value)


def _values(message: Message) -> dict:
    """By name. `pulse_mark` is left out where no eye of the message states it: the files from before it stay as they were."""
    values = _plain(asdict(message))
    eyes = [sample[eye] for sample in values["samples"] for eye in ("left", "right")]
    if not any(eye["pulse_mark"] for eye in eyes):
        for eye in eyes:
            del eye["pulse_mark"]
    return values


def files() -> dict[str, bytes]:
    made = {}
    for name, message in messages().items():
        values = {"format": live.FORMAT_VERSION} | _values(message)
        made[f"{name}.bin"] = live.pack(message)
        made[f"{name}.json"] = (json.dumps(values, indent=1, allow_nan=False) + "\n").encode()
    return made


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Write or check the live sample's golden files.")
    parser.add_argument("--check", action="store_true", help="change nothing; exit 1 if a file differs")
    parser.add_argument("--dir", type=Path, default=GOLDEN, help="where (default: tests/golden/live-v1)")
    args = parser.parse_args(argv)
    made = files()
    if not args.check:
        args.dir.mkdir(parents=True, exist_ok=True)
        for name, data in made.items():
            (args.dir / name).write_bytes(data)
        print(f"wrote {len(made)} files")
        return 0
    there = {path.name: path.read_bytes() for path in args.dir.iterdir()} if args.dir.is_dir() else {}
    wrong = [f"missing: {name}" for name in made.keys() - there.keys()]
    wrong += [f"not one of ours: {name}" for name in there.keys() - made.keys()]
    wrong += [f"differs: {name}" for name in made.keys() & there.keys() if made[name] != there[name]]
    print("\n".join(sorted(wrong)) or f"{len(made)} files as the code writes them")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
