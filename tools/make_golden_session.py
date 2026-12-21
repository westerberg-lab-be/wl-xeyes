"""Writes `tests/golden/files-v1/`: the same 2 simulated seconds as a session at 1000 images a second and at 500, and a session
whose program was killed and started again. And `tests/golden/deeper-v1/`: a session of one condensed recording from cameras of 10 bits,
copied to the lab's storage by `xeyes-copy --session`, with the `DONE` it wrote.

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
import signal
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
DEEPER = ROOT / "tests" / "golden" / "deeper-v1"
SECONDS, PATCHES_MS, FIRST_PULSE = 2, 500, 5000
#: Of each eye, as many as fit a repository; one more where the second eye's image was on its way when the video was stopped.
VIDEO_IMAGES = {"1000": 2, "500": 1, "killed": 1, "pieces": 1, "absent": 1, "missed": 1}
#: In ms from the first image, which is pulse 5000 at either rate. The lids take 30 ms to shut and 60 to open.
EYES = {
    "left": {"shut_ms": [150, 170], "p4_lost_ms": [330, 342], "dropped_ms": 400, "late_ms": 440},
    "right": {"shut_ms": [190, 210], "p4_lost_ms": [350, 360], "dropped_ms": 420, "late_ms": 460},
}
#: The rig's clock is 37 s ahead, and set on by 50 ms at 1790 ms: the answer at 1800 ms shows it. Trust needs half a second of
#: images and ten answers, so it is there from about 500 ms until then; the second before its end does not count (`promised`).
RIG = {"ahead_ms": 37_000, "asked_every_ms": 20, "answers_from_ms": 100, "set_at_ms": 1790, "set_by_ms": 50}
#: When this PC's calendar clock stops being synchronized, in ms; 0: nobody can tell. It is looked at once a second.
LAB_CLOCK = {"1000": {"synchronized_until_ms": 900}, "500": {"synchronized_until_ms": 0}, "killed": {"synchronized_until_ms": 5000},
             "pieces": {"synchronized_until_ms": 100_000}, "absent": {"synchronized_until_ms": 100_000}, "missed": {"synchronized_until_ms": 100_000}}
#: The third session, at 500 images a second: killed in the middle and started again, with nothing else in it. The second recording's
#: pulses start over, as a camera's do when it is opened again, and its first image comes `starts_ms` after the first one's.
KILLED = {"rate_hz": 500, "killed_ms": 900, "recordings": [
    {"first_pulse": 5000, "starts_ms": 0, "seconds": 1.0}, {"first_pulse": 0, "starts_ms": 2500, "seconds": 0.8}]}
KILLED_SIZE, KILLED_PATCHES = (280, 280), 20
BARCODES = [{"starts_ms": 500, "value": 305419896}, {"starts_ms": 1500, "value": 305419897}]
#: What the recordings are told of the hardware, none of it real.
HARDWARE = {
    "cameras": "the simulation's model of a camera: what it says of itself, and its sensor's warmth from 30 C toward 40 C after power-on",
    "eye_box": "the simulation's: its pulse count is the images', and both exposures start together",
    "pc": "says nothing of its warmth, so the files have no pc_temperature line",
    "optics": "made up, in the settings' file",
}
#: What a person would write of the optics and the lamp in the settings' file: made up, no real lens, lamp or reading.
OPTICS = """barcode_protocol = "wl-sync's barcode frame (an example)"
[left.optics]
camera = "example-left"
lens = "an example lens"
focal_mm = 50
f_number = 8
filter = "an example 850 nm band-pass"
um_per_px = 30.5
um_per_px_measured = "an example: a printed grid at the eye, made up"
camera_below_deg = 35
camera_distance_mm = 300
mirrored = false
[right.optics]
camera = "example-right"
lens = "an example lens"
focal_mm = 50
f_number = 8
filter = "an example 850 nm band-pass"
um_per_px = 30.25
um_per_px_measured = "an example: a printed grid at the eye, made up"
camera_below_deg = 35
camera_distance_mm = 300
mirrored = false
[lamp]
led = "an example 850 nm LED"
nd_od = 0.5
cap_ma = 1000
meter_w_m2 = 88
meter_read = "an example, made up: no meter has been read"
below_deg = 25
"""


#: Version 1's (XY-087, for wl-xpreproc's reader), at 500 images a second, the Blackfly pair's rate, in sessions of their own, each
#: with a barcode the whole way: a code each second of the session's time from 0.1 s on, worth 0x5EED0000 and one more each time.
#: `pieces`: recording 1 has two pieces of 2.2 s, its pulse count starting over 0.3 s after the first ends (`restarts` 1), and
#: both cameras read the barcode line as unknown for 10 ms, then the right one reads it opposite the left one for 10 ms, so that a
#: row's `barcode` is 2 for both reasons; recording 2 begins 6 s after the first and
#: ends with wl-xcon's `session_over`. `absent`: 1 s, 11 s in which neither camera gives an image, 1 s. `missed`, with no eye box
#: (XY-003), as a rig is until one is built: in recording 1 both cameras miss trigger 200 and the left one alone trigger 400, and
#: the right camera's clock began 7 s after the left's; in recording 2, 3 s after the first, the right camera's clock is set back
#: 50 ms at trigger 250. Triggers are counted from each recording's first.
V1_RATE, V1_SIZE, V1_PATCHES, V1_FIRST = 500, (280, 280), 20, 5000
PIECES = {"recordings": [{"starts_ms": 0, "pieces": [{"first_pulse": 5000, "seconds": 2.2}, {"first_pulse": 0, "seconds": 2.2, "after_ms": 300}]},
                         {"starts_ms": 6000, "pieces": [{"first_pulse": 0, "seconds": 2.2}], "session_over": "console"}],
          "barcode_unknown_ms": [1300, 1310], "right_barcode_opposite_ms": [1310, 1320]}
ABSENT = {"before_s": 1, "silent_s": 11, "after_s": 1}
MISSED = {"recordings": [{"starts_ms": 0, "seconds": 1.5, "missed": {"left": [200, 400], "right": [200]}, "right_clock_ahead_ns": 7_000_000_000},
                         {"starts_ms": 3000, "seconds": 1.0, "right_clock_set": {"at_trigger": 250, "by_ns": -50_000_000}}],
          "eye_box": "none"}


def running(ms: float) -> int:
    """The barcode throughout: wl-sync's frame (below) once a second of the session's time, from 0.1 s on, with a value of its own."""
    n, at = divmod(ms - 100, 1000)
    if n < 0:
        return 0
    value = 0x5EED0000 + int(n)
    if 0 <= at < 10 or 190 <= at < 200:
        return 1
    if 20 <= at < 180:
        return value >> (31 - int((at - 20) // 5)) & 1
    return 0


def line(ms: float) -> bool:
    """wl-sync's barcode frame: high 10 ms, low 10, 32 bits of 5 ms with the highest first, low 10, high 10."""
    for code in BARCODES:
        at = ms - code["starts_ms"]
        if 0 <= at < 10 or 190 <= at < 200:
            return True
        if 20 <= at < 180:
            return bool(code["value"] >> (31 - int((at - 20) // 5)) & 1)
    return False


def record(folder: Path, settings: Path, name: str, patches: int, kill: int, rig: list[int], dies: bool = False, restarts: int = 0,
           more: tuple[str, ...] = ()) -> None:
    """`more`: the record tool's `box=none` and `over=WHO`."""
    run = subprocess.run([
        program("xeyes_record_tool"), "path", folder / "left.ximg", folder / "right.ximg", settings, GOLDEN / name / "xeyes", "example",
        GOLDEN / "storage", name, str(VIDEO_IMAGES[name] - 1), str(patches), folder / "messages", str(LAB_CLOCK[name]["synchronized_until_ms"]), str(kill),
        str(restarts), *more, *map(str, rig)])
    if run.returncode != (-signal.SIGKILL if dies else 0):
        raise SystemExit(f"{name}: the recorder ended with {run.returncode}")


#: The second golden session: pictures of 16 x 12 pixels, 10 bits each packed as the contract says, at 1000 a second, condensed with every
#: span shortened so that a second and a half shows each kind of image kept: the start and the end, one each 100 ms, an audit stretch of
#: 0.1 s in every 0.5 s by the lab's clock (fixed, so the stretches fall where they fell here), and a blink of the left eye. Patches stop
#: after 50 pulses and wl-xcon says the session is over as it ends. Then copied, packed, to the lab's storage, which writes DONE.
DEEP = {"rate_hz": 1000, "pulses": 1500, "size": [16, 12], "pixel_format": "mono10p", "bits": 10,
        "limits": {"start_s": 0.2, "end_s": 0.2, "around_s": 0.02, "for_now_s": 0.3},
        "condensed": {"every_ms": 100, "audit_s": 0.1, "audit_every_s": 0.5},
        "lab_s": 1_800_000_000.3305, "left_blink": [700, 710], "patches_until": 50}


def deeper() -> None:
    shutil.rmtree(DEEPER, ignore_errors=True)
    with tempfile.TemporaryDirectory() as made:
        at = Path(made)
        settings = [f"{name}={value}" for name, value in {**DEEP["limits"], **DEEP["condensed"], "pixel_format": DEEP["pixel_format"],
                                                           "bits": DEEP["bits"], "lab_s": DEEP["lab_s"]}.items()]
        lines = [f"{p} {'b' if DEEP['left_blink'][0] <= p < DEEP['left_blink'][1] else 'g'} g" for p in range(DEEP["pulses"])]
        lines.insert(DEEP["patches_until"], "stop_patches")
        lines.append("over console")
        (at / "pc").mkdir()
        run = subprocess.run([program("xeyes_record_tool"), "feed", at / "session" / "xeyes", "example-deeper", at / "pc", "one", "condensed",
                              str(DEEP["rate_hz"]), *map(str, DEEP["size"]), "60", *settings], input="\n".join(lines), text=True, capture_output=True)
        if run.returncode != 0:
            raise SystemExit(f"deeper: the recorder ended with {run.returncode}: {run.stderr}")
        (at / "lab").mkdir()
        for args in (["--mark", at / "lab"], ["--from", at / "pc" / "one", "--to", at / "lab" / "one", "--session", at / "session" / "xeyes"]):
            run = subprocess.run([program("xeyes-copy"), *args], text=True, capture_output=True)
            if run.returncode != 0:
                raise SystemExit(f"deeper: xeyes-copy ended with {run.returncode}: {run.stdout} {run.stderr}")
        DEEPER.mkdir(parents=True)
        shutil.move(at / "session", DEEPER / "session")
        shutil.move(at / "lab", DEEPER / "storage")
    what = {**DEEP, "hardware": HARDWARE, "storage": "storage/ is the lab's storage root; the recording PC's leftovers are not kept"}
    (DEEPER / "what.json").write_text(json.dumps(what, indent=1) + "\n", encoding="utf-8")


def version_1(read_at: str, asked: list[int]) -> None:
    """The sessions version 1 added for wl-xpreproc's reader (XY-087): `pieces`, `absent` and `missed`."""
    period = 1000 / V1_RATE

    def made(name: str, recording: dict, images: int, eyes: dict, more: tuple[str, ...] = ()) -> None:
        with tempfile.TemporaryDirectory() as made_in:
            folder = Path(made_in)
            for eye in Eye:
                side = eye.name.lower()
                sessions.draw(folder / f"{side}.ximg", eye, eyes[side].get("images", images), first_pulse=V1_FIRST, rate_hz=V1_RATE,
                              size=V1_SIZE, late_on_time=True, starts_ms=recording["starts_ms"], **{k: v for k, v in eyes[side].items() if k != "images"})
            settings = sessions.settings_file(folder, sessions.camera_file(folder, *V1_SIZE, rate_hz=V1_RATE), read_at)
            record(folder, settings, name, V1_PATCHES, 0, asked, more=more)

    for one in PIECES["recordings"]:
        counts = [round(p["seconds"] * V1_RATE) for p in one["pieces"]]
        triggers, pulses = [], []
        for piece, n in zip(one["pieces"], counts, strict=True):
            begins = (triggers[-1] + 1 + round(piece.get("after_ms", 0) / period)) if triggers else 0
            triggers += [begins + k for k in range(n)]
            pulses += [piece["first_pulse"] + k for k in range(n)]
        unknown, opposite = (PIECES["barcode_unknown_ms"], PIECES["right_barcode_opposite_ms"]) if one["starts_ms"] == 0 else ([0, 0], [0, 0])

        def read(ms: float, side: str, s: float = one["starts_ms"], unknown=unknown, opposite=opposite) -> int:
            if unknown[0] <= ms + s < unknown[1]:
                return 2
            return 1 - running(ms + s) if side == "right" and opposite[0] <= ms + s < opposite[1] else running(ms + s)

        eyes = {side: {"trigger_of": triggers.__getitem__, "count_of": pulses.__getitem__, "line": lambda ms, side=side: read(ms, side)}
                for side in ("left", "right")}
        made("pieces", one, len(triggers), eyes, (f"over={one['session_over']}",) if "session_over" in one else ())

    before, after = ABSENT["before_s"] * V1_RATE, ABSENT["after_s"] * V1_RATE
    triggers = [*range(before), *range(before + ABSENT["silent_s"] * V1_RATE, before + ABSENT["silent_s"] * V1_RATE + after)]
    eyes = {side: {"trigger_of": triggers.__getitem__, "count_of": lambda k: V1_FIRST + triggers[k], "line": running} for side in ("left", "right")}
    made("absent", {"starts_ms": 0}, len(triggers), eyes)

    for one in MISSED["recordings"]:
        everything = round(one["seconds"] * V1_RATE)
        eyes = {}
        for side in ("left", "right"):
            seen = [k for k in range(everything) if k not in one.get("missed", {}).get(side, [])]
            shift = one.get(f"{side}_clock_ahead_ns", 0)
            set_at = one.get(f"{side}_clock_set", {"at_trigger": everything, "by_ns": 0})
            eyes[side] = {"images": len(seen), "trigger_of": seen.__getitem__,
                          "line": lambda ms, s=one["starts_ms"]: running(ms + s),
                          "clock_of": lambda k, seen=seen, shift=shift, set_at=set_at: shift + (set_at["by_ns"] if seen[k] >= set_at["at_trigger"] else 0)}
        made("missed", one, everything, eyes, ("box=none",))


def main() -> None:
    shutil.rmtree(GOLDEN, ignore_errors=True)
    (GOLDEN / "storage").mkdir(parents=True)
    read_at = "barcode_bit = 0\nbarcode_inverted = false\nbarcode_read_at_ns = 0\nbarcode_read_at_error_ns = 1000\n" + OPTICS
    asked = [RIG["asked_every_ms"], RIG["answers_from_ms"]]
    for rate in (1000, 500):
        with tempfile.TemporaryDirectory() as made:
            folder, period = Path(made), 1000 // rate
            for name, has in EYES.items():
                sessions.draw(
                    folder / f"{name}.ximg", Eye[name.upper()], SECONDS * rate, az=2.0 if name == "right" else 0.0,
                    blink_at=has["shut_ms"][0], p4_gone=range(has["p4_lost_ms"][0] // period, has["p4_lost_ms"][1] // period),
                    dropped={has["dropped_ms"] // period}, late={has["late_ms"] // period}, first_pulse=FIRST_PULSE,
                    rate_hz=rate, line=line, late_on_time=True)
            settings = sessions.settings_file(folder, sessions.camera_file(folder, rate_hz=rate), read_at)
            record(folder, settings, f"{rate}", PATCHES_MS // period, 0, [*asked, RIG["set_at_ms"], RIG["set_by_ms"]])
    for number, one in enumerate(KILLED["recordings"], 1):
        with tempfile.TemporaryDirectory() as made:
            folder, rate, dies = Path(made), KILLED["rate_hz"], number == 1
            for eye in Eye:
                sessions.draw(folder / f"{eye.name.lower()}.ximg", eye, round(one["seconds"] * rate), first_pulse=one["first_pulse"], rate_hz=rate,
                              line=lambda ms: False, starts_ms=one["starts_ms"], size=KILLED_SIZE)
            settings = sessions.settings_file(folder, sessions.camera_file(folder, *KILLED_SIZE, rate_hz=rate), read_at)
            record(folder, settings, "killed", KILLED_PATCHES, KILLED["killed_ms"] * rate // 1000 if dies else 0, asked, dies, number - 1)
    version_1(read_at, asked)
    what = {"seconds": SECONDS, "first_pulse": FIRST_PULSE, "video_images": VIDEO_IMAGES, "patches_ms": PATCHES_MS,
            "eyes": EYES, "late": "a late image's exposure begins on time, and its image comes half a period after it would have",
            "barcodes": BARCODES, "rig": RIG, "lab_clock": LAB_CLOCK, "killed": KILLED, "hardware": HARDWARE,
            "version_1": {"rate_hz": V1_RATE, "size": V1_SIZE, "first_pulse": V1_FIRST, "patches": V1_PATCHES,
                          "barcode": "a code each second of the session's time from 0.1 s on, 0x5EED0000 and one more each time",
                          "pieces": PIECES, "absent": ABSENT, "missed": MISSED}}
    (GOLDEN / "what.json").write_text(json.dumps(what, indent=1) + "\n", encoding="utf-8")
    deeper()


if __name__ == "__main__":
    main()
