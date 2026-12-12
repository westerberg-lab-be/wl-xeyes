#!/usr/bin/env python3
"""Write down how far one lamp reaches: the simple model, and a ray trace beside it.

    python tools/measure_reach.py [YYYY-MM-DD]

Writes `docs/measurements/simulation/<date>-lamp-reach.md`. It is arithmetic on a model eye, the same
on every machine. `tests/test_reach.py` holds the record to what the code gives today.
"""

from __future__ import annotations

import datetime
import sys
from dataclasses import replace
from pathlib import Path

import numpy as np

from wl_xeyes import reach
from wl_xeyes.simeyes import Eye

OUT = Path(__file__).resolve().parent.parent / "docs" / "measurements" / "simulation"
STEP_DEG = 0.25
SIMPLE_EDGE = Eye().cornea_edge_deg

#: Other corneas, to show how much the answer hangs on its shape and width, which were not measured.
CORNEAS = (
    ("The traced eye: radius 7.77 mm, flattening Q = -0.15, 11.7 mm wide", {}),
    ("The same, 11.4 mm wide", {"cornea_width_mm": 11.4}),
    ("The same, 12.0 mm wide", {"cornea_width_mm": 12.0}),
    ("The same, flattening more: Q = -0.26", {"cornea_front": (7.77, -0.26)}),
    ("The same, a perfect ball: Q = 0", {"cornea_front": (7.77, 0.0)}),
    ("Macaque size (6.44 mm, 9.8 mm wide), Q = -0.15", {"cornea_front": (6.44, -0.15), "cornea_width_mm": 9.8}),
    ("Macaque size, Q = -0.26", {"cornea_front": (6.44, -0.26), "cornea_width_mm": 9.8}),
    ("Macaque size, Q = 0", {"cornea_front": (6.44, 0.0), "cornea_width_mm": 9.8}),
)


def farthest(found: reach.Reach, seen: np.ndarray, up_deg: float) -> str:
    """How far to each side `seen` lasts without a break, in the row of cells nearest `up_deg`."""
    row = int(np.argmin(np.abs(found.el_deg[:, 0] - up_deg)))
    right = found.az_deg[row] > 0
    lasts = np.flatnonzero(np.r_[~seen[row][right], True])[0]
    if lasts == 0:
        return "none"
    if lasts == right.sum():
        return "the whole side"
    return f"{found.az_deg[row][right][lasts - 1] + STEP_DEG / 2:.0f}°"


def simple_side(up_deg: float, edge_deg: float, screen: reach.Screen) -> str:
    side = reach.to_side(up_deg, edge_deg)
    return "none" if side is None else "the whole side" if side >= screen.half_width_deg else f"{side:.0f}°"


def main() -> int:
    date = sys.argv[1] if len(sys.argv) > 1 else datetime.date.today().isoformat()
    eye, screen = reach.Schematic(), reach.Screen()
    safe_edge = SIMPLE_EDGE - reach.SAFE_MARGIN_DEG
    pupils = (3.4, 5.0, 7.0)
    found = {mm: reach.traced(eye, screen, mm, STEP_DEG) for mm in pupils}
    one = found[5.0]
    p1, p4, _ = reach.trace_gaze(eye, np.array([0.0, 1.0, 0.0]), np.array([0.0, 0.0, 1.0]), 5.0)
    moved = np.abs((p1 - p4)[1:] - (p1 - p4)[0])

    lines = [
        f"# How far one lamp reaches ({date})",
        "",
        "**This is a simulation, not a measurement.** No eye, lamp or camera was involved. Script:",
        "`tools/measure_reach.py`. Lamp 25° and camera 35° below straight ahead; screen ±30° × ±17°, each part",
        "of it counted equally in degrees; \"safe\" stops 4° of gaze short of the cornea's edge.",
        "",
        "- **Simple:** the cornea is a ball, its edge 49° from its center (the design, §3.2).",
        "- **Traced:** rays through the four surfaces of Atchison and Charman's 2024 model of a relaxed human eye",
        "  ([doi](https://doi.org/10.1111/opo.13406)), camera 430 mm away. A real cornea flattens toward its edge, so",
        f"  its edge faces only {eye.edge_deg():.1f}° from its center. The 11.7 mm width is ASSUMED; the paper gives none.",
        "",
        "## P1, so any gaze at all",
        "",
        "| Share of the screen | Simple | Traced |",
        "|---|---|---|",
        f"| Safe | {reach.share(screen, safe_edge):.3f} | {one.share(one.p1_safe):.3f} |",
        f"| At the very edge | {reach.share(screen, SIMPLE_EDGE):.3f} | {one.share(one.p1_seen):.3f} |",
        "",
        "| Reach to each side | Simple, safe | Traced, safe | Simple, edge | Traced, edge |",
        "|---|---|---|---|---|",
    ]
    for up, name in ((0.0, "at eye level"), (10.0, "looking 10° up"), (16.875, "looking 17° up (the top)")):
        lines.append(
            f"| {name} | {simple_side(round(up), safe_edge, screen)} | {farthest(one, one.p1_safe, up)} "
            f"| {simple_side(round(up), SIMPLE_EDGE, screen)} | {farthest(one, one.p1_seen, up)} |"
        )
    lines += [
        "",
        "## How much that hangs on the cornea",
        "",
        "Traced, with the rest of the eye unchanged. Nobody here has measured a cornea. The flattenings are in the",
        "range published for people; the macaque radius and width are the camera study's (§7.1), and **no macaque",
        "flattening was found**. The safe share runs from about 0.71 to 0.86, so the design's 0.83 is possible but",
        "not the middle of the range.",
        "",
        "| Cornea | Its edge faces | Safe share | Share at the edge |",
        "|---|---|---|---|",
    ]
    for name, change in CORNEAS:
        other = replace(eye, **change)
        there = reach.traced(other, screen, 5.0, 0.5)
        lines.append(
            f"| {name} | {other.edge_deg():.1f}° | {there.share(there.p1_safe):.2f} | {there.share(there.p1_seen):.2f} |"
        )
    lines += [
        "",
        "## P4, so the precise signal",
        "",
        "Pupil width is as a camera sees it. Traced only, with no margin.",
        "",
        "| Pupil | Share of the gaze within 10° | Share of the screen | Straight up, from center |",
        "|---|---|---|---|",
    ]
    for mm in pupils:
        r = found[mm]
        column = int(np.argmin(np.abs(r.az_deg[0])))
        up = r.el_deg[:, column] > 0
        lasts = np.flatnonzero(np.r_[~r.p4_seen[up, column], True])[0]
        height = "none" if lasts == 0 else "the whole screen" if lasts == up.sum() else (
            f"{r.el_deg[up, column][lasts - 1] + STEP_DEG / 2:.0f}°")
        lines.append(f"| {mm:.1f} mm | {r.share(r.p4_seen, 10):.2f} | {r.share(r.p4_seen):.2f} | {height} |")
    lines += [
        "",
        "## How far P1 − P4 moves",
        "",
        f"For 1° from straight ahead the trace gives {moved[0, 0]:.3f} mm across and {moved[1, 1]:.3f} mm up, in the plane",
        "facing the camera. The simulated eyes use 0.144 and 0.118 (Wu et al. 2023, and the camera's angle).",
        "",
        "## What it leaves out",
        "",
        "The angle between where an eye looks and its optical axis, which differs between people, animals and the two",
        "eyes; lids; and any bulge where the cornea meets the white of the eye. Only an animal gives the real limits.",
        "",
    ]
    OUT.mkdir(parents=True, exist_ok=True)
    path = OUT / f"{date}-lamp-reach.md"
    path.write_text("\n".join(lines), encoding="utf-8")
    print(path.relative_to(OUT.parent.parent.parent))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
