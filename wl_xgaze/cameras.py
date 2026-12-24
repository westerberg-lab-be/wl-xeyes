"""A camera's numbers, read from `cameras/<model>.toml`. No camera's numbers live in the code."""

from __future__ import annotations

import math
import tomllib
from dataclasses import dataclass, fields
from pathlib import Path

from wl_xgaze import rawvideo


@dataclass(frozen=True)
class Camera:
    """What the rest of the package may know about a camera and where it stands."""

    name: str
    width_px: int
    height_px: int
    pixel_um: float
    um_per_px: float
    rate_hz: float
    exposure_ms: float
    bits: int
    read_noise_e: float
    well_e: float
    dn_per_e: float
    qe_850: float
    camera_below_deg: float
    lamp_below_deg: float
    #: What the quickest image of any half second takes from the end of its exposure to this PC's memory: at least, at
    #: most. Measured on the bench; None until then.
    image_delay_ms: tuple[float, float] | None = None
    #: How its pixels are laid out (`docs/contracts/raw-video.md`): "mono8" unless the file says another, which `bits` must fit.
    pixel_format: str = "mono8"


def load(path: str | Path) -> Camera:
    """Read one camera file. Refuses a missing, unknown, mistyped or impossible value by its name."""
    found = tomllib.loads(Path(path).read_text(encoding="utf-8"))
    delay = found.pop("image_delay_ms", None)
    if delay is not None:
        delay = _delay(path, delay)
    pixel_format = found.pop("pixel_format", "mono8")
    formats = {f.name.lower(): f for f in rawvideo.PixelFormat}
    if pixel_format not in formats:
        raise ValueError(f"{path}: pixel_format is {pixel_format!r}, not one of {', '.join(formats)}")
    wanted = {f.name: f.type for f in fields(Camera) if f.name not in ("image_delay_ms", "pixel_format")}
    for problem, names in (("missing", wanted.keys() - found.keys()), ("unknown", found.keys() - wanted.keys())):
        if names:
            raise ValueError(f"{path}: {problem}: {', '.join(sorted(names))}")
    values = {}
    for name, kind in wanted.items():
        value = found[name]
        allowed = {"str": str, "int": int, "float": (int, float)}[kind]
        if not isinstance(value, allowed) or isinstance(value, bool):
            raise ValueError(f"{path}: {name} is {value!r}, not {kind}")
        if kind != "str" and not (math.isfinite(value) and value > 0):
            raise ValueError(f"{path}: {name} is {value!r}, not above zero")
        values[name] = float(value) if kind == "float" else value
    if values["bits"] not in rawvideo.FITS[formats[pixel_format]]:
        raise ValueError(f"{path}: bits is {values['bits']!r}, which {pixel_format} does not hold")
    return Camera(**values, image_delay_ms=delay, pixel_format=pixel_format)


def _delay(path: str | Path, given: object) -> tuple[float, float]:
    if isinstance(given, list) and len(given) == 2 and all(type(g) in (int, float) for g in given):
        least, most = map(float, given)
        if 0 <= least <= most < 1000:
            return least, most
    raise ValueError(f"{path}: image_delay_ms is {given!r}, not two numbers of ms, at least and at most")
