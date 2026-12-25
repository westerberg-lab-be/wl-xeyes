"""What the finder's tests share: small pictures of the example camera, and both finders run alike.

A statistical test comes in two sizes (`sizes`): every day on fewer pictures, and `long`, with the plan's
numbers, in the full check. The C++ side runs as `xgaze-find`: build it first (README).
"""

from __future__ import annotations

import csv
import io
import math
import os
import subprocess
import threading
import tomllib
from collections.abc import Iterable
from dataclasses import dataclass, fields, replace
from pathlib import Path

import numpy as np
import pytest

from wl_xgaze import cameras, finder, simeyes, validity
from wl_xgaze.finder import Found, Settings
from wl_xgaze.live import Mark

ROOT = Path(__file__).resolve().parent.parent
CAMERA = cameras.load(ROOT / "cameras" / "example.toml")
UM = CAMERA.um_per_px

#: For a test of both finders, and for one in both sizes.
both = pytest.mark.parametrize("engine", ["cpp", "numpy"])
sizes = pytest.mark.parametrize("full", [False, pytest.param(True, marks=pytest.mark.long)], ids=["short", "full"])


def camera(width: int, height: int, um_per_px: float = UM):
    """The example camera with a smaller picture, or another scale. Numbers per pixel stay."""
    return replace(CAMERA, width_px=width, height_px=height, um_per_px=um_per_px)


def count(engine: str, full: bool, whole: int, cpp: int, numpy: int) -> int:
    """How many pictures. The numpy finder is about 30 times slower, so it sees fewer: a fifth of them in
    the full check, where `test_agreement` has the two say the same of every picture."""
    if full:
        return whole if engine == "cpp" else whole // 5
    return {"cpp": cpp, "numpy": numpy}[engine]


def program(name: str) -> Path:
    path = Path(os.environ.get("XGAZE_BUILD", ROOT / "build")) / name
    assert path.is_file(), f"{name} is not built: cmake -S . -B build -G Ninja && cmake --build build"
    return path


@dataclass(frozen=True)
class Judged:
    """A judged picture, as either side gives it."""

    fine_mark: Mark
    coarse_mark: Mark
    fine: tuple[float, float]
    coarse: tuple[float, float]
    fine_confidence: float
    coarse_confidence: float
    pupil_mm: float


def settings_text(*parts) -> str:
    """Settings and limits as the file `xgaze-find --settings` reads."""
    lines = []
    for part in parts:
        for f in fields(part):
            value = getattr(part, f.name)
            lines.append(f"{f.name} = {list(value) if isinstance(value, tuple) else value}")
    return "\n".join(lines) + "\n"


def look(
    pictures: Iterable[np.ndarray], engine: str = "cpp", um: float = UM, rate_hz: float = 1000.0,
    settings: Settings | None = None, limits: validity.Limits | None = None, tmp: Path | None = None,
    alone: bool = False,
) -> tuple[list[Found], list[Judged]]:
    """Find and judge each picture in order, as one eye's. `alone`: each as the first ever seen."""
    settings, limits = settings or Settings(), limits or validity.Limits()
    if engine == "cpp":
        return _look_cpp(pictures, um, rate_hz, settings, limits, tmp, alone)
    found, judged, before = [], [], None
    judge = validity.Judge(limits, rate_hz)
    for pulse, picture in enumerate(pictures):
        if alone:
            judge = validity.Judge(limits, rate_hz)
        before = finder.find(picture, um, settings, None if alone else before, judge.p1_held(pulse))
        e = judge.judge(before, um, pulse)
        found.append(before)
        judged.append(Judged(e.fine_mark, e.coarse_mark, e.fine, e.coarse, e.fine_confidence, e.coarse_confidence,
                             e.pupil_mm))
    return found, judged


def _look_cpp(pictures, um, rate_hz, settings, limits, tmp, alone):
    command = [program("xgaze-find"), "--um-per-px", repr(um), "--rate-hz", repr(rate_hz)] + ["--alone"] * alone
    if (settings, limits) != (Settings(), validity.Limits()):
        file = tmp / "settings.toml"
        file.write_text(settings_text(settings, limits), encoding="utf-8")
        command += ["--settings", file]
    pictures = iter(pictures)
    first = next(pictures)
    command += ["--width", str(first.shape[1]), "--height", str(first.shape[0])]
    with subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as run:
        # Rows come out while pictures go in, so something must read them.
        out: list[bytes] = []
        reader = threading.Thread(target=lambda: out.append(run.stdout.read()))
        reader.start()
        run.stdin.write(first.tobytes())
        for picture in pictures:
            assert picture.shape == first.shape and picture.dtype == np.uint8
            run.stdin.write(picture.tobytes())
        run.stdin.close()
        reader.join()
        errors = run.stderr.read().decode()
    assert run.returncode == 0, errors
    found, judged = [], []
    for row in csv.DictReader(io.StringIO(out[0].decode())):
        v = {name: float(text) for name, text in row.items()}
        found.append(Found(
            pupil=(v["pupil_x"], v["pupil_y"]), axes_px=(v["long_px"], v["short_px"]), angle_rad=v["angle_rad"],
            rays_used=int(v["rays_used"]), p1=(v["p1_x"], v["p1_y"]), p1_height=v["p1_height"],
            p1_sigma_px=v["p1_sigma_px"], p1_misfit=v["p1_misfit"], p4=(v["p4_x"], v["p4_y"]),
            p4_height=v["p4_height"], p4_sigma_px=v["p4_sigma_px"], p4_misfit=v["p4_misfit"], noise_dn=v["noise_dn"],
            lid_upper_mm=v["lid_upper_mm"], lid_lower_mm=v["lid_lower_mm"],
            p1_smear_px=v["p1_smear_px"], p4_smear_px=v["p4_smear_px"], p4_stretch_px=v["p4_stretch_px"], p1_dim=v["p1_dim"] == 1, p1_two=v["p1_two"] == 1,
            p1_too_dim=v["p1_too_dim"] == 1,
        ))
        judged.append(Judged(
            Mark(int(v["fine_mark"])), Mark(int(v["coarse_mark"])), (v["fine_x"], v["fine_y"]),
            (v["coarse_x"], v["coarse_y"]), v["fine_confidence"], v["coarse_confidence"], v["pupil_mm"],
        ))
    return found, judged


def judge(found, engine="numpy", um: float = UM, rate_hz: float = 1000.0, pulses=None) -> list:
    """Judge findings that no picture need have given, in order, at these pulses."""
    pulses = list(pulses or range(len(found)))
    if engine == "numpy":
        one = validity.Judge(validity.Limits(), rate_hz)
        return [one.judge(f, um, k) for f, k in zip(found, pulses, strict=True)]
    lines = [
        ",".join(repr(float(v)) for v in (
            k, *f.pupil, *f.axes_px, f.angle_rad, f.rays_used, *f.p1, f.p1_height, f.p1_sigma_px, f.p1_misfit, *f.p4, f.p4_height, f.p4_sigma_px,
            f.p4_misfit, f.noise_dn, f.lid_upper_mm, f.lid_lower_mm, f.p1_smear_px, f.p4_smear_px, f.p4_stretch_px, f.p1_dim, f.p1_two))
        for f, k in zip(found, pulses, strict=True)
    ]
    command = [program("xgaze-find"), "--judge", "--um-per-px", repr(um), "--rate-hz", repr(float(rate_hz))]
    run = subprocess.run(command, input="\n".join(lines) + "\n", capture_output=True, text=True)
    assert run.returncode == 0, run.stderr
    rows = list(csv.DictReader(io.StringIO(run.stdout)))
    assert len(rows) == len(found)
    return [
        Judged(Mark(int(r["fine_mark"])), Mark(int(r["coarse_mark"])), *(
            (float(r[f"{what}_x"]), float(r[f"{what}_y"])) for what in ("fine", "coarse")),
            float(r["fine_confidence"]), float(r["coarse_confidence"]), float(r["pupil_mm"]))
        for r in rows
    ]


def smeared(cam, eye, state, over_deg, parts=25):
    """The light of an eye that turns by `over_deg` (across, up), evenly, while the picture is exposed; `state` is its middle."""
    out = 0.0
    for k in range(parts):
        t = (k + 0.5) / parts - 0.5
        out = out + simeyes.light(cam, eye, replace(state, az_deg=state.az_deg + t * over_deg[0], el_deg=state.el_deg + t * over_deg[1]))
    return out / parts


def two_p1s(cam, eye, state, apart_mm: float, turn: float = math.pi, part: float = 1.0, both: bool = True):
    """The light of an eye with a second spot just like P1, or this part as bright, this far from it: to its left, or this way (radians).
    Not `both`: P1 itself is hidden."""
    light, truth = simeyes.light(cam, eye if both else replace(eye, p1_over_p4=0.0), state), simeyes.truth(cam, eye, state)
    px = apart_mm * 1000 / cam.um_per_px
    at = truth.p1[0] + px * math.cos(turn), truth.p1[1] + px * math.sin(turn)
    (rows, columns), spot = simeyes.spot(light.shape, *at, eye.p1_sigma_um / cam.um_per_px)
    light[rows, columns] += part * eye.p1_over_p4 * 45 * simeyes.pupil_noise_e(cam, eye) * spot
    return light


def p1_at_peak(cam, eye, state, peak_dn: float):
    """The light of an eye whose P1 is this bright at its middle, dark level and all, and not as bright as the lamp should make it."""
    light, truth = simeyes.light(cam, replace(eye, p1_over_p4=0.0), state), simeyes.truth(cam, eye, state)
    (rows, columns), spot = simeyes.spot(light.shape, *truth.p1, eye.p1_sigma_um / cam.um_per_px)
    under = light[round(truth.p1[1]), round(truth.p1[0])] * cam.dn_per_e + simeyes.black_dn(cam)
    light[rows, columns] += (peak_dn - under) / cam.dn_per_e * spot / spot.max()
    return light


def cpp_defaults() -> dict:
    run = subprocess.run([program("xgaze-find"), "--print-settings"], check=True, capture_output=True, text=True)
    return tomllib.loads(run.stdout)


def is_nothing(found: Found) -> bool:
    """Whether a picture gave nothing at all."""
    numbers = (*found.pupil, *found.axes_px, found.angle_rad, *found.p1, found.p1_height, found.p1_sigma_px,
               found.p1_misfit, *found.p4, found.p4_height, found.p4_sigma_px, found.p4_misfit, found.noise_dn,
               found.lid_upper_mm, found.lid_lower_mm)
    return found.rays_used == 0 and all(map(math.isnan, numbers))
