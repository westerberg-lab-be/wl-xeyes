#!/usr/bin/env python3
"""Mock-ups of the console's eye pages, in docs/mockups/: one for each place of the design's §6. For the PI to judge; wl-xcon builds
the real ones.

    cmake --build build && python tools/make_mockups.py

**The eyes are the simulated ones**: drawn by `simeyes`, measured by `finder`, believed or not by `validity`, and the suggested settings
are what `xgaze-find --suggest` said of them, in its own words. What those do not give (a day's counts, a disk) is made up and says so
on every page. Nothing on a page works: there is no script. `docs/mockups/console.css` is written by hand, after wl-xcon's `web.py`.
"""

from __future__ import annotations

import html
import math
import os
import re
import struct
import subprocess
import tomllib
import zlib
from dataclasses import dataclass, replace
from pathlib import Path

import numpy as np

from wl_xgaze import cameras, finder, simeyes, validity
from wl_xgaze.live import Mark
from wl_xgaze.simeyes import Eye, State

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "docs" / "mockups"
WIDE, HIGH = 480, 360
CAMERA = replace(cameras.load(ROOT / "cameras" / "example.toml"), width_px=WIDE, height_px=HIGH)
MM = CAMERA.um_per_px / 1000
SHRINK = 4  # the small pictures', as `Preview` sends them
LEFT = Eye.macaque()
RIGHT = replace(LEFT, p4_from_pupil_mm=(-LEFT.p4_from_pupil_mm[0], LEFT.p4_from_pupil_mm[1]),
                p1_from_pupil_mm=(-LEFT.p1_from_pupil_mm[0], LEFT.p1_from_pupil_mm[1]), texture_seed=1)
OPEN = State(0, 0, 4.4, 3.7, -4.0)

PAGES = {"always.html": "Always in view", "setup.html": "Setup", "calibration.html": "Calibration", "session.html": "Session",
         "daily-check.html": "Daily check"}


# ------------------------------------------------------------------------------------- the eyes


def settings_for(eye: Eye) -> finder.Settings:
    """Those an animal of this eye would have: where its P4 lies, learned from 24 looks (as `learn_p4_model` does)."""
    rng, found = np.random.default_rng(5), []
    wide = replace(finder.Settings(), p4_search_mm=1.0)
    start = replace(wide, p4_model=tuple(v if k else eye.p4_from_pupil_mm[0] for k, v in enumerate(wide.p4_model)))
    for az, el in np.stack(np.meshgrid([-9, -3, 3, 9], [-6, -2, 2, 6]), -1).reshape(-1, 2):
        found.append(finder.find(simeyes.render(CAMERA, eye, replace(OPEN, az_deg=az, el_deg=el), rng)[0], CAMERA.um_per_px, start))
    return replace(finder.Settings(), p4_model=finder.learn_p4_model(found, CAMERA.um_per_px))


#: By the eye's seed.
SETTINGS = {eye.texture_seed: settings_for(eye) for eye in (LEFT, RIGHT)}


@dataclass
class Shot:
    """One image, what was found in it and what is believed, and the small copy a console gets."""

    name: str
    found: finder.Found
    judged: object
    link: str
    full: str

    @property
    def signal(self) -> str:
        if self.judged.coarse_mark is Mark.BLINK:
            return "blink"
        if self.judged.fine_mark is Mark.GOOD:
            return "precise"
        return "coarse" if self.judged.coarse_mark is Mark.GOOD else "none"


def png(path: Path, image: np.ndarray) -> None:
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    high, wide = image.shape
    lines = b"".join(b"\0" + row.tobytes() for row in image)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", wide, high, 8, 0, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(lines, 9)) + chunk(b"IEND", b""))


def shot(name: str, eye: Eye, state: State, light: float = 1.0, full: bool = False, before: State = OPEN) -> Shot:
    """`light`: the lamp's, of what it should be. `before`: how the eye was in the half second before, for the judge."""
    rng, settings = np.random.default_rng([7, *name.encode()]), SETTINGS[eye.texture_seed]
    judge = validity.Judge(validity.Limits(), 100)

    def seen(now: State) -> tuple[np.ndarray, finder.Found]:
        image = simeyes.expose(CAMERA, simeyes.light(CAMERA, eye, now) * light, rng)
        return image, finder.find(image, CAMERA.um_per_px, settings)

    _, usual = seen(before)
    for pulse in range(50):
        judge.judge(usual, CAMERA.um_per_px, pulse)
    for pulse in range(50, 53):
        image, found = seen(state)
        judged = judge.judge(found, CAMERA.um_per_px, pulse)
    png(OUT / "img" / f"{name}.png", image.reshape(HIGH // SHRINK, SHRINK, WIDE // SHRINK, SHRINK).mean((1, 3)).round().astype(np.uint8))
    if full:
        png(OUT / "img" / f"{name}-full.png", image)
    return Shot(name, found, judged, f"img/{name}.png", f"img/{name}-full.png")


def picture(one: Shot, what: str, full: bool = False, over: str = "", doubted: bool = True) -> str:
    """The image with what was found drawn where it was found. Solid: believed. Broken: found and refused, if `doubted`."""
    line = 1.6 if full else 4.0
    f, draw = one.found, []
    p1_good, p4_good = one.judged.coarse_mark is Mark.GOOD, one.judged.fine_mark is Mark.GOOD

    def shape(tag: str, kind: str, good: bool, more: str) -> None:
        draw.append(f'<{tag} class="{kind}{"" if good else " refused"}" stroke-width="{line:g}" {more}/>')

    if math.isfinite(f.pupil[0]):
        x, y = f.pupil[0] + 0.5, f.pupil[1] + 0.5
        shape("ellipse", "pupil", p1_good, f'cx="{x:.2f}" cy="{y:.2f}" rx="{f.axes_px[0] / 2:.2f}" ry="{f.axes_px[1] / 2:.2f}" '
              f'transform="rotate({math.degrees(f.angle_rad):.2f} {x:.2f} {y:.2f})"')
    if math.isfinite(f.p1[0]):
        shape("circle", "p1", p1_good, f'cx="{f.p1[0] + 0.5:.2f}" cy="{f.p1[1] + 0.5:.2f}" r="{11 if full else 13}"')
    if math.isfinite(f.p4[0]) and (p4_good or doubted):
        x, y, r, c = f.p4[0] + 0.5, f.p4[1] + 0.5, 11 if full else 14, 5 if full else 7
        corners = " ".join(f"M{x + sx * r:.2f} {y + sy * (r - c):.2f}V{y + sy * r:.2f}H{x + sx * (r - c):.2f}" for sx in (-1, 1) for sy in (-1, 1))
        shape("path", "p4", p4_good, f'd="{corners}" data-x="{f.p4[0]:.3f}" data-y="{f.p4[1]:.3f}"')
    return (f'<svg class="eye" viewBox="0 0 {WIDE} {HIGH}" role="img" aria-label="{what}">'
            f'<image href="{one.full if full else one.link}" width="{WIDE}" height="{HIGH}"/>{"".join(draw)}{over}</svg>')


# ------------------------------------------------------------------------------------- what every page has


def e(text: object) -> str:
    return html.escape(str(text))


def spin(value: object, unit: str, label: str) -> str:
    after = f'<span class="unit">{unit}</span>'  # empty too, so that the fields stand in a line
    return (f'<span class="nb"><span class="spin"><button class="stp" type="button" aria-label="less">−</button>'
            f'<input class="field" value="{value}" aria-label="{e(label)}"><button class="stp" type="button" aria-label="more">+</button></span>{after}</span>')


def pill(kind: str, text: str) -> str:
    return f'<span class="pill {kind}">{text}</span>'


def kv(name: str, value: str) -> str:
    return f'<div class="kv"><span>{name}</span><span>{value}</span></div>'


def num(value: object, unit: str = "", kind: str = "") -> str:
    after = f'<span class="unit">{unit}</span>' if unit else ""
    return f'<span class="num {kind}">{value}</span>{after}' if kind else f'<span class="num">{value}</span>{after}'


def choose(options: list[object], now: object, label: str, words: bool = False) -> str:
    buttons = "".join(f'<button type="button" aria-pressed="{str(o == now).lower()}">{o}</button>' for o in options)
    return f'<span class="seg{" words" if words else ""}" role="group" aria-label="{e(label)}">{buttons}</span>'


SIGNALS = {"precise": ("ok", "Precise"), "coarse": ("warn", "Coarse only"), "none": ("crit", "Lost"), "blink": ("neutral", "Blink")}


def eyebox(side: str, one: Shot, lost: str, kind: str = "") -> str:
    return (f'<div class="eyebox"><div class="top"><h3>{side} eye</h3>{pill(*SIGNALS[one.signal])}</div>'
            f'{picture(one, f"the {side.lower()} eye, small")}'
            f'{kv("Lost, last 10 s", num(lost, "%", kind))}{kv("Newest sample", num("1", "ms ago"))}</div>')


def aside(left: Shot, right: Shot, lost: tuple[str, str], kinds: tuple[str, str] = ("", "")) -> str:
    return f"""<aside class="aside" aria-label="the eyes, always in view">
<section class="panel glass">
<div class="top"><h2>Eyes</h2><span class="sub">click to enlarge</span></div>
{eyebox("Left", left, lost[0], kinds[0])}
<div class="part">{eyebox("Right", right, lost[1], kinds[1])}</div>
<div class="part">{kv("Images a second", num(1000))}{kv("Lamp", num(40, "W/m²"))}{kv("Rig’s clock", num("±0.06", "ms"))}</div>
</section>
</aside>"""


LOGO = """<svg viewBox="0 0 395.67 147.54" role="img" aria-label="wl.works"><circle cx="130.40" cy="34.98" r="11" fill="currentColor"/>\
<circle cx="97.40" cy="11.00" r="11" fill="currentColor"/><circle cx="56.60" cy="11.00" r="11" fill="currentColor"/>\
<circle cx="23.60" cy="34.98" r="11" fill="#C9187B"/><circle cx="11.00" cy="73.77" r="11" fill="currentColor"/>\
<circle cx="23.60" cy="112.56" r="11" fill="currentColor"/><rect x="45.6" y="125.54" width="22" height="22" fill="currentColor"/>\
<circle cx="97.40" cy="136.54" r="11" fill="currentColor"/><text x="71" y="112.77" font-family="Newsreader, Georgia, serif" font-size="72" \
font-weight="700" letter-spacing="-1.44" fill="currentColor">w<tspan font-style="italic">l</tspan><tspan style="fill: var(--muted)">.works</tspan></text></svg>"""


def page(name: str, state: str, main: str, side: str) -> None:
    current = ' aria-current="page"'  # outside the f-string: Python before 3.12 allows no backslash in one
    tabs = "".join(f'<a class="tab" href="{file}"{current if file == name else ""}>{title}</a>' for file, title in PAGES.items())
    text = f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{PAGES[name]} · eyes · mock-up</title>
<link rel="stylesheet" href="console.css">
</head>
<!-- Made by tools/make_mockups.py: change that, not this. -->
<body>
<div class="wrap">
<header class="topbar glass">
<span class="logo">{LOGO}<span class="app">xcon</span></span>
{state}
<span class="bn"><span class="k">Animal</span><b>simulated</b></span>
<span class="bn"><span class="k">Session</span><b>example-1</b></span>
<span class="spacer"></span>
{pill("neutral", "Mock-up: simulated eyes, made-up counts")}
</header>
<nav class="tabs" aria-label="the eyes’ pages">{tabs}</nav>
<div class="shell">
<main class="main">
{main.strip()}
</main>
{side}
</div>
</div>
</body>
</html>
"""
    (OUT / name).write_text(text, encoding="utf-8")


KEY = """<div class="legend">
<span><svg viewBox="0 0 16 16"><ellipse cx="8" cy="8" rx="7" ry="5.5" fill="none" stroke="#12a5a1" stroke-width="1.6"/></svg>Pupil</span>
<span><svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="6" fill="none" stroke="#67b2ea" stroke-width="1.6"/></svg>Bright reflection of the lamp, from the cornea (P1)</span>
<span><svg viewBox="0 0 16 16"><path d="M2 6V2H6M10 2H14V6M14 10V14H10M6 14H2V10" fill="none" stroke="#faf8f3" stroke-width="1.6"/></svg>Fine reflection, from the back of the lens (P4)</span>
</div>"""

RUNNING = pill("ok", "Session running")
BEFORE = pill("neutral", "No session yet")


# ------------------------------------------------------------------------------------- always in view


def always(left: Shot, right: Shot) -> None:
    f, usual = left.found, left.found.p1_height
    shut, far = State(0, 0, 4.4, -0.9, -4.0), replace(OPEN, az_deg=20, el_deg=8, pupil_mm=3.0)
    blink = shot("blink-left", LEFT, shut), shot("blink-right", RIGHT, shut)
    side = shot("far-left", LEFT, far, before=far), shot("far-right", RIGHT, far, before=far)
    dim = shot("dim-left", LEFT, OPEN, light=0.5), shot("dim-right", RIGHT, OPEN, light=0.5)
    assert [one.signal for one in (*blink, *side, *dim)] == ["blink", "blink", "precise", "coarse", "precise", "precise"]

    def card(kind: str, title: str, words: str, pair: tuple[Shot, Shot | None], lost: tuple[str, str], marked: tuple[str, str] = ("", ""), foot: str = "") -> str:
        boxes = []
        for name, one, part, mark in zip(("Left", "Right"), pair, lost, marked, strict=True):
            drawn = picture(one, f"the {name.lower()} eye, small") if one else '<div class="none">No image<br>since 14:32:08</div>'
            boxes.append(f'<div class="eyebox"><h3>{name} eye</h3>{drawn}{kv("Lost", num(part, "%", mark))}</div>')
        return (f'<section class="panel glass state"><div class="top">{pill(kind, title)}</div><div class="pair">{"".join(boxes)}</div>{foot}'
                f'<p class="sub">{words}</p></section>')

    usually = ("0.4", "0.6")
    cards = [
        card("ok", "All is well", "Both eyes precise, and under 1% lost.", (left, right), usually),
        card("neutral", "A blink", "Both lids came down. Nothing to do: blinks are counted apart from lost samples.", blink, usually),
        card("warn", "Looking far to the side", "The right eye’s fine reflection is hidden behind the iris. Its gaze goes on from the pupil, which is coarser; "
             "holding still is not judged by it.", side, ("0.7", "38.2"), ("", "warned")),
        card("crit", "One eye lost", "The right camera has stopped. The left eye goes on, and every sample says that the right one is missing. Where "
             "the two eyes meet cannot be judged.", (left, None), ("0.4", "100"), ("", "bad")),
        card("warn", "The lamp is dim", "The bright reflections have lost half of their light. Look at the lamp and its cable before going on.", dim,
             ("0.9", "1.3"), ("", "warned"), kv("Bright reflections", num(f"{100 * dim[0].found.p1_height / usual:.0f}", "% of usual", "warned"))),
        card("warn", "Times not certain", "The rig’s computer does not say its time any more. Samples go on, each marked “time not certain”. Look at the "
             "cable between the two computers.", (left, right), usually, foot=kv("Rig’s clock", num("no answer", "for 4 s", "warned"))),
    ]

    def named(at: tuple[float, float], to: tuple[float, float], text: str, anchor: str, dy: float) -> str:
        """A name beside a found thing, with a thin line to it."""
        return (f'<path class="lead" d="M{at[0]:.1f} {at[1]:.1f}L{to[0]} {to[1]}"/>'
                f'<text class="name" x="{to[0]}" y="{to[1] + dy}" text-anchor="{anchor}" fill="#faf8f3">{text}</text>')

    names = (named((f.p4[0] + 12, f.p4[1] - 10), (330, 78), "Fine reflection (P4)", "middle", -7)
             + named((f.p1[0] - 8, f.p1[1] + 10), (170, 296), "Bright reflection (P1)", "middle", 17)
             + named((f.pupil[0] - f.axes_px[0] / 2 + 6, f.pupil[1] - 24), (118, 92), "Pupil", "middle", -7))
    page("always.html", RUNNING, f"""
<section class="panel glass">
<div class="top"><h2>Left eye, enlarged</h2><span class="row"><button class="btn small" type="button">Show the right eye</button><button class="btn small" type="button">Close</button></span></div>
<div class="cols wide">
{picture(left, "the left eye, full size, with what was found in it", full=True, over=names)}
<div class="eyebox">
<div class="row">{pill("ok", "Precise")}<span class="sub">the pupil and both reflections are found</span></div>
{kv("Pupil, across", num(f"{left.judged.pupil_mm:.1f}", "mm"))}
{kv("Bright reflection (P1)", num(f"{f.p1_height / f.noise_dn:,.0f}", "× the noise"))}
{kv("Fine reflection (P4)", num(f"{f.p4_height / f.noise_dn:.0f}", "× the noise"))}
{kv("Width of the fine reflection, less is sharper", num(f"{f.p4_sigma_px * CAMERA.um_per_px:.0f}", "µm"))}
{kv("Upper lid above the pupil’s middle", num(f"{f.lid_upper_mm:.1f}", "mm"))}
{kv("Lost, last 10 s", num("0.4", "%"))}
{kv("Newest sample", num("1", "ms ago"))}
<div class="part"><h3>Warn me</h3>
{kv("when more is lost than", spin("1.0", "%", "percent of samples lost"))}
{kv("counted over the last", spin("10", "s", "seconds counted over"))}
{kv("when the newest sample is older than", spin("20", "ms", "age of the newest sample"))}
</div>
</div>
</div>
{KEY}
</section>
<div class="top"><h2>How the corner on the right looks when something happens</h2></div>
<div class="cols c3">{"".join(cards)}</div>
""", aside(left, right, usually))


# ------------------------------------------------------------------------------------- setup


@dataclass
class Suggested:
    """What `xgaze-find --suggest` said of one eye."""

    said: str
    now: int
    then: int
    changes: list[tuple[str, object, object, str]]  # setting, was, is, why


def suggest(eye: Eye, snr: float, settings: finder.Settings) -> Suggested:
    """From five seconds of it, 25 images a second, a blink among them."""
    rng, images = np.random.default_rng(3), []
    for k in range(125):
        if k % 8 == 0:
            gaze = rng.uniform(-1, 1, 2) * (9, 7)
        lids = (-3.5, -4.0) if 60 <= k < 68 else (3.7, -4.0)
        images.append(simeyes.render(CAMERA, eye, State(*gaze, 4.4 + 0.05 * math.sin(k / 9), *lids, p4_snr=snr), rng)[0])
    was = settings.__dict__ | validity.Limits().__dict__
    given = OUT / "img" / "settings.toml"
    given.write_text("".join(f"{name} = {list(value) if isinstance(value, tuple) else value}\n" for name, value in was.items()), encoding="utf-8")
    try:
        run = subprocess.run([Path(os.environ.get("XGAZE_BUILD", ROOT / "build")) / "xgaze-find", "--width", str(WIDE), "--height", str(HIGH), "--um-per-px",
                              str(CAMERA.um_per_px), "--rate-hz", "25", "--settings", given, "--suggest"],
                             input=b"".join(one.tobytes() for one in images), capture_output=True, check=True)
    finally:
        given.unlink()
    text = run.stdout.decode()
    said, *whys = [line[2:] for line in text.splitlines() if line.startswith("# ")]
    then, now = map(int, re.findall(r"(\d+)%", said))
    new = tomllib.loads(text)
    return Suggested(said, now, then, [(name, was[name], new[name], why) for name, why in (line.split(": ", 1) for line in whys)])


TICK = '<svg viewBox="0 0 14 14" role="img" aria-label="ready"><path d="M2 7.5L5.5 11L12 3.5" fill="none" stroke="#5cba80" stroke-width="2"/></svg>'
CROSS = '<svg viewBox="0 0 14 14" role="img" aria-label="not ready"><path d="M3 3L11 11M11 3L3 11" fill="none" stroke="#f07166" stroke-width="2"/></svg>'
MARK = '<svg viewBox="0 0 14 14" role="img" aria-label="look at this"><path d="M7 2V8.5M7 10.5V12.5" fill="none" stroke="#e6a646" stroke-width="2.2"/></svg>'


def ring(model: tuple[float, ...], found: finder.Found, search: float, text: str, at: tuple[float, float], broken: bool) -> str:
    """Where the fine reflection is looked for: a ring of `search` mm around the place the model gives for this picture."""
    u, v = ((found.p1[k] - found.pupil[k]) * MM for k in (0, 1))
    x = found.pupil[0] + 0.5 + (model[0] + model[1] * u + model[2] * v) / MM
    y = found.pupil[1] + 0.5 + (model[3] + model[4] * u + model[5] * v) / MM
    r, (tx, ty) = search / MM, at
    way = math.atan2(ty - y, tx - x)
    dashes = ' stroke-dasharray="4 4"' if broken else ""  # outside the f-string: Python before 3.12 allows no backslash in one
    return (f'<circle class="ring" cx="{x:.1f}" cy="{y:.1f}" r="{r:.1f}" stroke-width="1.6"{dashes}/>'
            f'<path class="lead" d="M{x + r * math.cos(way):.1f} {y + r * math.sin(way):.1f}L{tx} {ty}"/>'
            f'<text class="name" x="{tx}" y="{ty + (15 if ty > y else -6)}" text-anchor="middle" fill="#faf8f3">{text}</text>')


def place(model: object) -> str:
    """Where the fine reflection lies from the pupil's middle, for an eye that looks where P1 lies 0.83 mm below it."""
    right, up = model[0] + model[2] * 0.83, -(model[3] + model[5] * 0.83)
    return f"{abs(right):.2f} mm {'right' if right > 0 else 'left'}, {abs(up):.2f} {'up' if up > 0 else 'down'}"


def reason(said: Suggested) -> str:
    why = said.changes[0][3]
    return e(why[0].upper() + why[1:] + ".")


def setup() -> None:
    moved = replace(LEFT, p4_from_pupil_mm=(0.80, -0.02))
    left_said, right_said = suggest(moved, 45, SETTINGS[0]), suggest(RIGHT, 9, SETTINGS[1])
    (old, new), = [(was, now) for name, was, now, _ in left_said.changes if name == "p4_model"]
    left = shot("setup-left", moved, OPEN, full=True)
    dim = shot("setup-right", RIGHT, replace(OPEN, p4_snr=9), full=True)
    assert (left.signal, dim.signal) == ("coarse", "precise") and [c[0] for c in right_said.changes] == ["p4_min_snr"]
    rings = (ring(old, left.found, 0.3, "looked for here now", (140, 84), True) + ring(new, left.found, 0.3, "suggested: drag to move", (350, 268), False))
    dim_snr = dim.found.p4_height / dim.found.noise_dn

    def focus(side: str, one: Shot, over: str, width: float, best: float, snr: float) -> str:
        low = snr < 12
        return f"""<section class="panel glass">
<div class="top"><h2>{side} eye</h2>{pill(*SIGNALS[one.signal])}</div>
{picture(one, f"the {side.lower()} eye, full size", full=True, over=over, doubted=False)}
{kv("Sharpness, best so far marked", num(f"{width:.0f}", "µm wide, less is sharper"))}
<div class="bar"><div class="fill" style="width: {100 * 28 / width:.0f}%"></div><div class="at" style="left: {100 * 28 / best:.0f}%"></div></div>
<div class="row"><button class="btn small" type="button">Focus nearer</button><button class="btn small" type="button">Focus farther</button>{spin(50, "µm a step", "focus step")}</div>
<div class="part">{kv("Fine reflection, limit marked", num(f"{snr:.0f}", "× the noise", "warned" if low else ""))}
<div class="bar"><div class="fill{" warn" if low else ""}" style="width: {100 * snr / 60:.0f}%"></div><div class="at" style="left: {100 * 8 / 60:.0f}%"></div></div></div>
</section>"""

    page("setup.html", BEFORE, f"""
<section class="panel glass">
<div class="top">
<span class="row"><h2>Animal and place</h2>
<select class="field" aria-label="animal"><option>simulated</option></select>
<select class="field" aria-label="head position"><option>head position 2</option></select>
<button class="btn small" type="button">Load its settings</button></span>
<span class="sub">loaded: those of 10 December, accepted by a person</span>
</div>
</section>
<div class="cols">
{focus("Left", left, rings, 33, 32, 45)}
{focus("Right", dim, "", 36, 33, dim_snr)}
</div>
<section class="panel glass">{KEY}</section>
<div class="cols">
<section class="panel glass">
<div class="top"><h2>Both cameras, sideways</h2><span class="sub">for another distance between the eyes</span></div>
<div class="row"><button class="btn small" type="button">Closer together</button><button class="btn small" type="button">Farther apart</button>{spin(200, "µm a step", "sideways step")}</div>
<label class="check"><input type="checkbox"><span>I am at the rig, and nothing touches the animal. Needed again for every move, of focus too.</span></label>
<p class="sub">Cameras can only be moved here, before a session. While one runs, these buttons are locked.</p>
</section>
<section class="panel glass">
<div class="top"><h2>Lamp, at the eye</h2><span class="sub">W/m²</span></div>
<div class="row">{choose([0, 2, 3, 4, 6, 8, 10, 12, 15, 20], 40, "lamp level in W/m², up to 20")}</div>
<div class="row">{choose([25, 30, 35, 40, 45, 50, 55, 60, 65, 70], 40, "lamp level in W/m², from 25 up")}</div>
<p class="sub">These are all the levels there are: there is none above 70. Setup starts at 2, and nothing
lights by itself. For 1000 images a second the published tracker used about 40, for 500 about 20.
The level stays for the whole session. Last measured with the light meter: 3 December.</p>
</section>
</div>
<section class="panel glass">
<div class="top"><span class="row"><h2>Suggested settings</h2><span class="sub">from</span>{spin(5, "s of images", "seconds looked at")}</span>
<span class="row"><button class="btn small" type="button">Look again</button><button class="btn small primary" type="button">Accept both</button></span></div>
<table>
<thead><tr><th>Eye</th><th>Setting</th><th>Now</th><th>Suggested</th><th>Why</th><th>Open images measured</th><th></th></tr></thead>
<tbody>
<tr><td>Left</td><td>Place of the fine reflection</td><td class="nb">{place(old)}</td><td class="nb">{place(new)}</td><td>{reason(left_said)}</td>
<td class="nb">{num(f"{left_said.now}%", "", "bad")} now, {num(f"{left_said.then}%", "", "fine")} then</td><td class="r"><button class="btn small" type="button">Accept</button></td></tr>
<tr><td>Right</td><td>Dimmest fine reflection</td><td class="nb">{right_said.changes[0][1]:g} × the noise</td><td>{spin(right_said.changes[0][2], "× the noise", "dimmest fine reflection")}</td><td>{reason(right_said)}</td>
<td class="nb">{num(f"{right_said.now}%", "", "warned")} now, {num(f"{right_said.then}%", "", "fine")} then</td><td class="r"><button class="btn small" type="button">Accept</button></td></tr>
</tbody></table>
<div class="top"><p class="sub">A suggestion changes nothing until a person accepts it. Change the number, or drag the ring in the picture, to take another value.</p>
<button class="btn small" type="button">Show all settings</button></div>
</section>
<section class="panel glass">
<div class="top"><h2>Ready?</h2>{pill("crit", "Two things first")}</div>
<ul class="ready">
<li>{TICK}<span>Both eyes are in the picture, with the lids out of the way</span><span></span></li>
<li>{TICK}<span>The rig’s clock is followed, to within {num("0.06", "ms")}</span><span></span></li>
<li>{CROSS}<span>Left eye: the fine reflection is not found where it is looked for</span><button class="btn small" type="button">See the suggestion</button></li>
<li>{MARK}<span>Right eye: the fine reflection is dim, {num(f"{dim_snr:.0f}")} times the noise; the limit is {num(8)}. Focus, or more light</span><span></span></li>
<li>{CROSS}<span>Full video fits for {num("1.6", "h")} on the disk, and the session is planned for {spin("3.0", "h", "planned hours")}</span><button class="btn small" type="button">Record condensed video</button></li>
</ul>
<div class="row"><span class="sub">Images a second</span>{choose([500, 1000], 1000, "images a second")}<span class="spacer"></span><button class="btn" type="button">Start all the same</button><button class="btn primary" type="button" disabled>Start recording</button></div>
</section>
""", aside(left, dim, ("100", "8.9"), kinds=("bad", "warned")))


# ------------------------------------------------------------------------------------- calibration

#: The screen: 32 inches seen from 57 cm, in cm.
AWAY, SCREEN = 57.0, (70.8, 39.9)


def on_screen(ecc_deg: float, way_deg: float) -> tuple[float, float]:
    """Where a point so far from the middle, in this direction, lies on the screen: cm, right and up."""
    r = AWAY * math.tan(math.radians(ecc_deg))
    return r * math.cos(math.radians(way_deg)), r * math.sin(math.radians(way_deg))


def look_at(x: float, y: float, pupil_mm: float) -> State:
    return State(math.degrees(math.atan2(x, AWAY)), math.degrees(math.atan2(y, math.hypot(x, AWAY))), pupil_mm, 3.7, -4.0)


def covered(eye: Eye, points: list[tuple[float, float]], pupil_mm: float) -> list[str]:
    """What an eye that looks there gives: "precise", "coarse" or "none", from three images of it."""
    rng, signals = np.random.default_rng(9), []
    for x, y in points:
        judge, marks = validity.Judge(validity.Limits(), 500), []
        for k in range(3):
            image, _ = simeyes.render(CAMERA, eye, look_at(x, y, pupil_mm), rng)
            judged = judge.judge(finder.find(image, CAMERA.um_per_px, SETTINGS[eye.texture_seed]), CAMERA.um_per_px, k)
            marks.append((judged.fine_mark is Mark.GOOD) + (judged.coarse_mark is Mark.GOOD))
        signals.append(("none", "coarse", "precise")[sorted(marks)[1]])
    return signals


def calibration(eyes: tuple[Shot, Shot]) -> None:
    pupil, step = 3.0, 2.95
    dots = [on_screen(0, 0)] + [on_screen(ecc, way) for ecc, ways in ((10, (0, 90, 180, 270)), (16, (30, 150, 210, 330))) for way in ways]
    targets = [on_screen(10, way) for way in range(0, 360, 45)]
    names = ["right", "up and right", "up", "up and left", "left", "down and left", "down", "down and right"]
    across, down = round(SCREEN[0] / step), round(SCREEN[1] / step)
    cells = [((i + 0.5) * SCREEN[0] / across - SCREEN[0] / 2, SCREEN[1] / 2 - (j + 0.5) * SCREEN[1] / down) for j in range(down) for i in range(across)]
    panels, said = [], []
    for side, eye in (("Left", LEFT), ("Right", RIGHT)):
        area, at_dots, at_targets = (covered(eye, points, pupil) for points in (cells, dots, targets))
        shades = {"precise": "#0f3a44", "coarse": "#0f1725", "none": "#3c1b1a"}
        wide, high = SCREEN[0] / across * 10, SCREEN[1] / down * 10
        draw = [f'<rect x="{x * 10 - wide / 2 + 0.5:.2f}" y="{-y * 10 - high / 2 + 0.5:.2f}" width="{wide - 1:.2f}" height="{high - 1:.2f}" rx="2" fill="{shades[k]}"/>'
                for (x, y), k in zip(cells, area, strict=True)]
        for (x, y), k in zip(targets, at_targets, strict=True):
            color = "#faf8f3" if k == "precise" else "#e6a646"
            draw.append(f'<rect x="{x * 10 - 13:.1f}" y="{-y * 10 - 13:.1f}" width="26" height="26" rx="3" fill="none" stroke="{color}" stroke-width="2.4"/>')
        for (x, y), k in zip(dots, at_dots, strict=True):
            fill = {"precise": "#12a5a1", "coarse": "none", "none": "none"}[k]
            color = "#f07166" if k == "none" else "#12a5a1"
            draw.append(f'<circle cx="{x * 10:.1f}" cy="{-y * 10:.1f}" r="7" fill="{fill}" stroke="{color}" stroke-width="3"/>')
        lost = [name for name, k in zip(names, at_targets, strict=True) if k != "precise"]
        said.append((side, lost))
        precise, coarse = at_dots.count("precise"), len(dots) - at_dots.count("none")
        panels.append(f"""<section class="panel glass">
<div class="top"><h2>{side} eye</h2><span class="sub">the screen, as the animal sees it</span></div>
<svg class="eye" viewBox="{-SCREEN[0] * 5:.0f} {-SCREEN[1] * 5:.1f} {SCREEN[0] * 10:.0f} {SCREEN[1] * 10:.0f}" role="img" aria-label="the screen with the dots, the targets and where each signal is seen">{"".join(draw)}</svg>
{kv("Dots with the precise signal", num(f"{precise} of {len(dots)}", "", "" if precise == len(dots) else "warned"))}
{kv("Dots with the coarse signal", num(f"{coarse} of {len(dots)}", "", "" if coarse == len(dots) else "bad"))}
{kv("Targets where the precise signal is lost", num(len(lost), "", "warned" if lost else ""))}
</section>""")
    count = sum(bool(lost) for _, lost in said)
    assert count and all(len(lost) < 8 for _, lost in said), said
    where = "; ".join(f"{side.lower()} eye: {', '.join(lost)}" for side, lost in said if lost)
    key = "".join(f'<span><svg viewBox="0 0 16 16">{mark}</svg>{text}</span>' for mark, text in (
        ('<circle cx="8" cy="8" r="6" fill="#12a5a1"/>', "Dot, precise and coarse"),
        ('<circle cx="8" cy="8" r="5.4" fill="none" stroke="#12a5a1" stroke-width="2.4"/>', "Dot, coarse only"),
        ('<rect x="2" y="2" width="12" height="12" rx="2" fill="none" stroke="#faf8f3" stroke-width="1.8"/>', "Target of this task"),
        ('<rect x="2" y="2" width="12" height="12" rx="2" fill="none" stroke="#e6a646" stroke-width="1.8"/>', "Target where the precise signal is lost"),
        ('<rect x="1" y="1" width="14" height="14" rx="2" fill="#0f3a44"/>', "Precise here, by the dots and the pupil’s size now"),
        ('<rect x="1" y="1" width="14" height="14" rx="2" fill="#0f1725" stroke="#131f32"/>', "Coarse only"),
        ('<rect x="1" y="1" width="14" height="14" rx="2" fill="#3c1b1a"/>', "Neither"),
    ))
    page("calibration.html", pill("ok", "Calibration done"), f"""
<div class="banner warn"><span class="tag">Targets where gaze is lost</span><p>At some of this task’s targets an eye gives only the coarse signal ({where}). A saccade
to them is judged on it, and holding still there is not.</p><button class="btn small" type="button">Move the targets nearer</button></div>
<div class="cols">{"".join(panels)}</div>
<section class="panel glass"><div class="legend">{key}</div></section>
<div class="cols">
<section class="panel glass">
<div class="top"><h2>The dots</h2><button class="btn small" type="button">Calibrate again</button></div>
{kv("Inner dots, from the middle", spin("10", "°", "inner dots"))}
{kv("Outer dots, from the middle", spin("16", "°", "outer dots"))}
{kv("Good samples needed at each dot", spin("80", "%", "good samples needed"))}
{kv("Looks at each dot", spin("3", "", "looks at each dot"))}
</section>
<section class="panel glass">
<div class="top"><h2>Why a signal is lost there</h2></div>
<p>The pupil is {pupil:.0f} mm across now. When the eye turns far, the fine reflection (P4) goes behind the edge of so small a pupil. In the small patch below the middle it
lies in the glare of the bright reflection (P1).</p>
<p class="sub">A darker screen makes the pupil larger and the teal area too. Calibrate again after changing it, or after settings of the eye tracker were changed.</p>
<div class="row"><button class="btn small" type="button">Only the dots that were lost</button></div>
</section>
</div>
""", aside(*eyes, ("0.4", "0.6")))


# ------------------------------------------------------------------------------------- session


def line_chart(values: dict[str, tuple[str, np.ndarray]], changes: dict[int, str]) -> str:
    """Percent lost each minute, for both eyes, and when a setting was changed."""
    wide, high, left, bottom, top = 1000, 170, 34, 24, 18
    minutes, most = len(next(iter(values.values()))[1]), 4
    x = [left + (wide - left - 8) * k / (minutes - 1) for k in range(minutes)]

    def y(v: float) -> float:
        return high - bottom - (high - bottom - top) * min(v, most) / most

    draw = [f'<path class="axis" d="M{left} {y(v):.1f}H{wide}"/><text x="{left - 8}" y="{y(v) + 4:.1f}" text-anchor="end">{v}</text>' for v in (0, 2, 4)]
    draw += [f'<text x="{x[k]:.1f}" y="{high - 6}" text-anchor="middle">{14 + (k + 2) // 60}:{(k + 2) % 60:02d}</text>' for k in range(8, minutes, 20)]
    for minute, text in changes.items():
        draw.append(f'<path d="M{x[minute]:.1f} {top - 2}V{high - bottom}" stroke="#8ea0bc" stroke-dasharray="3 4"/><text x="{x[minute] + 6:.1f}" y="{top + 22}">{text}</text>')
    for color, lost in values.values():
        points = " ".join(f"{a:.1f},{y(v):.1f}" for a, v in zip(x, lost, strict=True))
        draw.append(f'<polyline points="{points}" fill="none" stroke="{color}" stroke-width="2" stroke-linejoin="round"/>')
    return f'<svg class="chart" viewBox="0 0 {wide} {high}" role="img" aria-label="percent of samples lost, each minute">{"".join(draw)}</svg>'


def session(eyes: tuple[Shot, Shot]) -> None:
    rng = np.random.default_rng(4)
    left, right = (np.clip(level + rng.normal(0, 0.12, 90), 0.05, None) for level in (0.45, 0.6))
    right[66:] += 1.4
    reasons = [("Blinks (counted apart)", 2.1, 2.2, "slate"), ("Fine reflection (P4) lost", 0.31, 0.92, ""), ("Bright reflection (P1) lost", 0.05, 0.07, ""),
               ("Pupil lost", 0.04, 0.05, ""), ("Not believable", 0.03, 0.04, ""), ("Too late", 0.01, 0.01, ""), ("No image", 0.00, 0.01, "")]

    def losses(side: str, which: int) -> str:
        rows = "".join(f'<div class="lossrow"><span>{row[0]}</span><div class="bar"><div class="fill {row[3]}" style="width: {row[which] / 2.5 * 100:.1f}%"></div></div>'
                       f'<span class="num">{row[which]:.2f}%</span></div>' for row in reasons)
        total = sum(row[which] for row in reasons[1:])
        return (f'<section class="panel glass"><div class="top"><h2>{side} eye, lost samples</h2><span>{num(f"{total:.1f}%", "", "warned" if total > 1 else "")}'
                f'<span class="unit">without blinks</span></span></div>{rows}</section>')

    page("session.html", RUNNING, f"""
<div class="banner crit"><span class="tag">The disk is nearly full</span><p>Full video fits for 9 more minutes, so condensed video is recorded since 15:30: the images around losses and
blinks, and some from each minute. Every measurement goes on being kept.</p></div>
<div class="banner warn"><span class="tag">Worse since a change</span><p>The right eye loses more than twice as many samples since “search around it” was changed at 15:08.</p>
<span class="row"><button class="btn small primary" type="button">Back to the old value</button><button class="btn small" type="button">Keep the new one</button></span></div>
<section class="panel glass">
<div class="top"><h2>Lost samples, % of each minute</h2><div class="legend">
<span><svg viewBox="0 0 16 16"><path d="M1 8H15" stroke="#67b2ea" stroke-width="2.4"/></svg>Left eye</span>
<span><svg viewBox="0 0 16 16"><path d="M1 8H15" stroke="#12a5a1" stroke-width="2.4"/></svg>Right eye</span></div></div>
{line_chart({"left": ("#67b2ea", left), "right": ("#12a5a1", right)}, {66: "a setting changed"})}
</section>
<div class="cols">{losses("Left", 1)}{losses("Right", 2)}</div>
<div class="cols c3">
<section class="panel glass">
<div class="top"><h2>Recording</h2>{pill("warn", "Condensed")}</div>
{kv("Video", choose(["Full", "Condensed"], "Condensed", "video", words=True))}
{kv("Full video fits for", num("9", "min", "bad"))}
{kv("Condensed video fits for", num("31", "h"))}
{kv("Files waiting to be copied to the lab’s storage", num(4))}
{kv("Images dropped", num("12", "of 10.8 million"))}
<p class="sub">Back to full only with room on the disk, and only in the next recording.</p>
</section>
<section class="panel glass">
<div class="top"><h2>Quick saccade rule</h2>{pill("ok", "In use")}</div>
{kv("False starts, last 100 trials", num(3))}
{kv("Speeds in a row", spin("3", "", "speeds in a row"))}
{kv("faster than", spin("60", "°/s", "speed"))}
<p class="sub">A false start is a saccade that this rule called and the sure rule, a little later, did not find. The quick rule may change the screen; answers are always scored by the sure one.</p>
</section>
<section class="panel glass">
<div class="top"><h2>Suggested settings</h2></div>
{kv("Take them up without asking", choose(["Off", "On"], "Off", "automatic", words=True))}
{kv("Look every", spin("60", "s", "seconds between looks"))}
<p class="sub">On: a better setting is taken up between two trials, never inside one, and is written down. Off: it waits here for you.</p>
<div class="part">{kv("Waiting for you", num("nothing"))}</div>
</section>
</div>
<section class="panel glass">
<div class="top"><h2>Settings changed in this session</h2><span class="row">{pill("warn", "Check the calibration again")}<button class="btn small" type="button">Calibrate now</button></span></div>
<div>
<div class="ev"><span class="num">15:08</span><span>Right eye, <b>search around it</b>: 0.30 mm to 0.45 mm, by a person, from the first image after trial 412.</span></div>
<div class="ev"><span class="num">14:21</span><span>Left eye, <b>dimmest fine reflection</b>: 8 to 7 times the noise, by a person, from the first image after trial 63. The calibration was checked after it.</span></div>
</div>
<p class="sub">Fixed until the session ends: 1000 images a second, lamp at 40 W/m², where the cameras stand.</p>
</section>
""", aside(*eyes, ("0.5", "2.0"), kinds=("", "warned")))


# ------------------------------------------------------------------------------------- daily check


def days(values: np.ndarray, usual: tuple[float, float], low: float, high: float, form: str, unit: str, name: str) -> str:
    """Fifteen days, the usual range as a band, today's filled and marked when outside."""
    wide, tall, left, right, bottom, top = 440, 128, 44, 60, 32, 10

    def y(v: float) -> float:
        return tall - bottom - (tall - bottom - top) * (v - low) / (high - low)

    x = [left + 10 + (wide - left - right - 20) * k / (len(values) - 1) for k in range(len(values))]
    out = not usual[0] <= values[-1] <= usual[1]
    color = "#e6a646" if out else "#12a5a1"
    draw = [f'<rect x="{left}" y="{y(usual[1]):.1f}" width="{wide - left - right}" height="{y(usual[0]) - y(usual[1]):.1f}" fill="#0f1725"/>']
    draw += [f'<text x="{left - 8}" y="{y(v) + 4:.1f}" text-anchor="end">{v:{form}}</text>' for v in usual]
    draw += [f'<circle cx="{a:.1f}" cy="{y(v):.1f}" r="3.2" fill="#6f809a"/>' for a, v in zip(x[:-1], values[:-1], strict=True)]
    draw.append(f'<circle cx="{x[-1]:.1f}" cy="{y(values[-1]):.1f}" r="5" fill="{color}"/>')
    draw.append(f'<text x="{x[-1] + 12:.1f}" y="{y(values[-1]) + 5:.1f}" style="fill: {color}; font-weight: 600; font-size: 14px">{values[-1]:{form}}</text>')
    draw += [f'<text x="{x[0]:.1f}" y="{tall - 13}" text-anchor="middle">28 Nov</text>', f'<text x="{x[-1]:.1f}" y="{tall - 13}" text-anchor="middle">today</text>']
    return (f'<div class="eyebox"><div class="top"><h3>{name}</h3><span class="sub">{unit}</span></div>'
            f'<svg class="chart" viewBox="0 0 {wide} {tall}" role="img" aria-label="{name}, fifteen days">{"".join(draw)}</svg></div>')


def daily(eyes: tuple[Shot, Shot]) -> None:
    rng = np.random.default_rng(12)
    panels = []
    for side, one, today in (("Left", eyes[0], (0.021, None, 0.5)), ("Right", eyes[1], (0.034, 26.0, 1.9))):
        now = one.found.p4_height / one.found.noise_dn
        tremble, bright, lost = rng.normal(0.021, 0.0018, 15), rng.normal(now, 2.2, 15), np.clip(rng.normal(0.6, 0.18, 15), 0.1, None)
        tremble[-1], bright[-1], lost[-1] = today[0], today[1] or now, today[2]
        panels.append(f"""<section class="panel glass">
<div class="top"><h2>{side} eye</h2>{pill("ok", "As usual") if today[1] is None else pill("warn", "Not as usual")}</div>
{days(bright, (now - 5, now + 5), 15, now + 12, ".0f", "times the noise", "Fine reflection (P4), brightness")}
{days(tremble, (0.017, 0.026), 0.010, 0.040, ".3f", "degrees, less is better", "Trembling of gaze while the eye holds still")}
{days(lost, (0.2, 1.0), 0.0, 2.2, ".1f", "% of samples", "Lost, without blinks")}
</section>""")
    model = "".join(f'<tr><td class="nb">{day}</td><td class="r">{num(noise)}</td><td class="r">{num(step)}</td><td class="r"><span class="{kind}">{word}</span></td></tr>' for day, noise, step, kind, word in (
        ("11 December", "0.006", "1.00", "fine", "good"), ("4 December", "0.006", "1.00", "fine", "good"), ("27 November", "0.011", "0.97", "warned", "focus was off"), ("20 November", "0.006", "1.00", "fine", "good")))
    page("daily-check.html", BEFORE, f"""
<div class="banner warn"><span class="tag">Right eye, not as usual</span><p>Its fine reflection is dimmer than on the last 14 days, gaze trembles more and more samples are lost. Most often that is focus or a dirty filter:
look at Setup first.</p><a class="btn small" href="setup.html" style="text-decoration: none">Go to Setup</a></div>
<section class="panel glass">
<div class="top"><span class="row"><h2>Today, with the animal</h2><span class="sub">looks at</span>{spin(5, "s of images", "seconds looked at")}</span>
<span class="row"><span class="sub">last done 13:52</span><button class="btn small primary" type="button">Check now</button></span></div>
<div class="legend"><span><svg viewBox="0 0 16 16"><rect x="1" y="2" width="14" height="12" fill="#0f1725" stroke="#131f32"/></svg>Usual range of this animal</span>
<span><svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="3.4" fill="#6f809a"/></svg>One day</span>
<span><svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="5" fill="#12a5a1"/></svg>Today, in its range</span>
<span><svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="5" fill="#e6a646"/></svg>Today, outside it</span></div>
<div class="row"><span class="sub">The range is the middle 95% of the last</span>{spin(14, "days", "days of the usual range")}</div>
</section>
<div class="cols">{"".join(panels)}</div>
<div class="cols">
<section class="panel glass">
<div class="top"><h2>With the model eye, no animal</h2><span class="row"><span class="sub">3 minutes</span><button class="btn small" type="button">Start the check</button></span></div>
<table><thead><tr><th>Day</th><th class="r">Trembling, °</th><th class="r">1° turn read as, °</th><th class="r">Result</th></tr></thead><tbody>{model}</tbody></table>
<p class="sub">A plastic eye on a motor: it holds still, then turns by steps that are known. It shows faults of the tracker that an animal’s eye would hide.</p>
</section>
<section class="panel glass">
<div class="top"><h2>The lamp’s light</h2>{pill("ok", "In date")}</div>
{kv("Last measured with the light meter", num("3 December"))}
{kv("Read at the eye, at the level 40", num("39.2", "W/m²"))}
{kv("Highest the lamp can give, read that day", num("69.3", "W/m²"))}
{kv("Remind me after", spin("30", "days", "days between measurements"))}
<p class="sub">Only a reading with the meter says how strong the light is. No picture and no number on these pages can replace it.</p>
<div class="row"><button class="btn small" type="button">Enter a reading</button></div>
</section>
</div>
""", aside(*eyes, ("0.5", "1.9"), kinds=("", "warned")))


if __name__ == "__main__":
    (OUT / "img").mkdir(parents=True, exist_ok=True)
    eyes = shot("left", LEFT, OPEN, full=True), shot("right", RIGHT, OPEN, full=True)
    always(*eyes)
    setup()
    calibration((shot("small-left", LEFT, replace(OPEN, pupil_mm=3.0)), shot("small-right", RIGHT, replace(OPEN, pupil_mm=3.0))))
    session(eyes)
    daily(eyes)
