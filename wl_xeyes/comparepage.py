"""The comparison's page: the answer, then why, then the numbers (`compare.Report.page`). One file that needs no other and runs no script.

It says what `about` holds and works nothing out. Ours is teal and OpenIris navy in every figure; magenta is the one mark beside the title.
"""

from __future__ import annotations

import base64
import math
from html import escape
from pathlib import Path

from wl_xeyes.compare import _signed as signed

NAVY, MAGENTA, TEAL, TEAL_INK, PAPER, INK, GRAY, HAIRLINE = "#030711", "#C9187B", "#12A5A1", "#0A6E6B", "#FAF8F3", "#16202E", "#55606F", "#8894A6"
THEIRS = "OpenIris"
NAMES = {"noise": "Noise", "place": "Place", "usable": "Usable", "blinks": "Blinks"}
HOW = {
    "noise": "An eye cannot move back and forth more than 200 times a second, so whatever a trace does there is the tracker’s own jitter. It is read from the same pieces of "
             "steady gaze in both traces, in degrees, and given as the jitter from one image to the next, in arcmin (′, a sixtieth of a degree).",
    "place": "At each dot, our place less OpenIris’s, on the same images. A difference that grows evenly with distance is one of scale; the offset is what is left at the dot after it.",
    "usable": "Of the images in which people saw an open eye, with gaze within reach: how many each program gives a fine position for. An image that a program has not counts as one it could not use.",
    "blinks": "Caught: we mark at least one image of the blink. Called good: an image with the middle of the pupil covered for which we still give a position. False: a blink of ours where people saw an open eye.",
}
HEAD = {
    "pass": ("Passed", "Every test passed in both eyes, for this animal and this pair of cameras. Another animal needs one session of its own, and another camera its own numbers."),
    "fail": ("Not passed", "At least one test failed. Our data go to training only, and not to analysis."),
    "not enough": ("Not enough to say", "Nothing failed, and not every test could be answered. Until each passes in both eyes, our data go to training only, and not to analysis."),
}
MARKS = {"pass": "✓", "fail": "✕", "not enough": "–"}

STYLE = f"""
:root {{ color-scheme: light; }}
* {{ box-sizing: border-box; }}
body {{ margin: 0; background: {PAPER}; color: {INK}; font: 16px/1.5 "Plex", system-ui, sans-serif; }}
main {{ max-width: 1180px; margin: 0 auto; padding: 48px 40px 80px; }}
h1, h2 {{ font-family: "Newsreader", Georgia, serif; line-height: 1.1; margin: 0; letter-spacing: -0.01em; }}
h1 {{ font-size: 54px; }}
h2 {{ font-size: 32px; }}
h3 {{ font-size: 16px; font-weight: 600; margin: 0; }}
p {{ margin: 0; max-width: 78ch; }}
section {{ margin-top: 56px; padding-top: 24px; border-top: 1px solid {HAIRLINE}; display: grid; gap: 20px; }}
.over {{ display: flex; align-items: center; gap: 10px; color: {GRAY}; margin-bottom: 16px; }}
.mark {{ width: 12px; height: 12px; border-radius: 50%; background: {MAGENTA}; flex: none; }}
.lead {{ font-size: 19px; margin-top: 14px; }}
.quiet {{ color: {GRAY}; font-size: 14px; }}
.changed {{ border: 2px solid {NAVY}; padding: 16px 20px; margin-top: 28px; display: grid; gap: 6px; }}
.badge {{ display: inline-flex; gap: 8px; padding: 3px 12px 3px 10px; border-radius: 4px; font-weight: 600; white-space: nowrap; border: 1.5px solid; line-height: 1.4; }}
.pass {{ color: {TEAL_INK}; border-color: {TEAL_INK}; }}
.fail {{ color: {PAPER}; background: {NAVY}; border-color: {NAVY}; }}
.notenough {{ color: {GRAY}; border-color: {GRAY}; border-style: dashed; }}
table {{ border-collapse: collapse; width: 100%; font-variant-numeric: tabular-nums; }}
th, td {{ text-align: left; vertical-align: top; padding: 9px 20px 9px 0; border-bottom: 1px solid {HAIRLINE}; }}
th {{ font-weight: 600; font-size: 14px; color: {GRAY}; }}
tbody th {{ color: {INK}; font-size: 16px; }}
td.n, th.n {{ text-align: right; white-space: nowrap; }}
table.small td, table.small th {{ font-size: 14px; padding-top: 6px; padding-bottom: 6px; }}
.verdicts {{ margin-top: 32px; }}
.verdicts td {{ padding-top: 14px; padding-bottom: 14px; }}
.verdicts tbody th {{ font-size: 18px; padding-top: 14px; }}
.eyes {{ display: grid; grid-template-columns: 1fr 1fr; gap: 24px 48px; }}
.eye {{ display: grid; gap: 14px; align-content: start; min-width: 0; }}
.eye header {{ display: flex; justify-content: space-between; align-items: center; gap: 16px; }}
ul {{ margin: 0; padding-left: 20px; }}
.eye li::first-letter, .changed li::first-letter {{ text-transform: uppercase; }}
.eye li + li {{ margin-top: 4px; }}
summary {{ cursor: pointer; color: {GRAY}; font-size: 14px; }}
.legend {{ display: flex; flex-wrap: wrap; gap: 6px 24px; font-size: 14px; }}
.legend span {{ display: inline-flex; align-items: center; gap: 8px; }}
.legend i {{ width: 14px; height: 14px; border-radius: 3px; flex: none; }}
svg {{ display: block; width: 100%; height: auto; }}
svg text {{ font-size: 13px; fill: {GRAY}; }}
svg text.strong {{ fill: {INK}; font-weight: 600; }}
code {{ font-size: 13px; overflow-wrap: anywhere; }}
"""


def _fonts() -> str:
    """The lab's typefaces inside the page, where this is a checkout; else whatever the reader's computer has."""
    folder = Path(__file__).resolve().parents[1] / "docs" / "mockups" / "fonts"
    out = []
    for family, weight, name in (("Newsreader", 700, "Newsreader72pt-Bold"), ("Plex", 400, "IBMPlexSans-Regular"), ("Plex", 600, "IBMPlexSans-SemiBold")):
        path = folder / f"{name}.woff2"
        if path.is_file():
            out.append(f'@font-face {{ font-family: "{family}"; font-weight: {weight}; src: url(data:font/woff2;base64,{base64.b64encode(path.read_bytes()).decode()}) format("woff2"); }}')
    return "\n".join(out)


def _n(value, digits: int = 0, unit: str = "") -> str:
    return "none" if value is None else f"{value:,.{digits}f}{unit}"


def _used(limit: dict, which: str) -> str:
    unit = limit["unit"]
    return f"{limit[which]:g}{' ' if unit.isalpha() else ''}{unit}"


def _badge(verdict: str) -> str:
    return f'<span class="badge {verdict.replace(" ", "")}"><span aria-hidden="true">{MARKS[verdict]}</span>{verdict}</span>'


def _table(head: list[str], rows: list[list], numbers: bool = True, kind: str = "small") -> str:
    """The first column names the row; the others are numbers at the right where `numbers`."""
    side = ' class="n"' if numbers else ""
    top = "".join(f"<th{side if n else ''}>{escape(h)}</th>" for n, h in enumerate(head))
    body = "".join("<tr>" + "".join(f"<td{side if n else ''}>{cell if str(cell).startswith('<') else escape(str(cell))}</td>" for n, cell in enumerate(row)) + "</tr>" for row in rows)
    return f'<table class="{kind}"><thead><tr>{top}</tr></thead><tbody>{body}</tbody></table>'


def _legend(*also: tuple[str, str]) -> str:
    return '<div class="legend">' + "".join(f'<span><i style="background:{color}"></i>{escape(name)}</span>' for name, color in (("ours", TEAL), (THEIRS, NAVY), *also)) + "</div>"


# The figures ---------------------------------------------------------------------------------------------------------------------------


def _spectrum(one: dict) -> str:
    """Both traces' jitter by how fast it is; the band that is judged is marked."""
    hz, series = one["hz"], {"ours": one["ours"], THEIRS: one["theirs"]}
    wide, high, left, top, right, bottom = 560, 300, 58, 14, 16, 44
    keep = [n for n, f in enumerate(hz) if 12 < f <= 250]  # slower than that, a piece of 0.128 s does not say
    hz, series = [hz[n] for n in keep], {name: [line[n] or 1e-6 for n in keep] for name, line in series.items()}
    values = [v for line in series.values() for v in line]
    ticks = [m * 10.0**k for k in range(-6, 4) for m in (1, 2, 5)]
    least, most = max((t for t in ticks if t < min(values)), default=ticks[0]), min((t for t in ticks if t > max(values)), default=ticks[-1])
    low, up = math.log10(least), math.log10(most)
    last = 250.0

    def x(f: float) -> float:
        return left + (wide - left - right) * f / last

    def y(v: float) -> float:
        return top + (high - top - bottom) * (up - math.log10(v)) / (up - low)

    out = [f'<rect x="{x(200):.1f}" y="{top}" width="{x(last) - x(200):.1f}" height="{high - top - bottom}" fill="none" stroke="{HAIRLINE}"/>',
           f'<text x="{x(200) - 8:.1f}" y="{top + 14}" text-anchor="end">judged here</text>']
    shown = [t for t in ticks if least <= t <= most]
    for t in shown if len(shown) < 8 else [t for t in shown if f"{t:e}"[0] == "1"]:
        out.append(f'<line x1="{left}" x2="{wide - right}" y1="{y(t):.1f}" y2="{y(t):.1f}" stroke="{HAIRLINE}" stroke-width="0.5"/>'
                   f'<text x="{left - 8}" y="{y(t) + 4:.1f}" text-anchor="end">{t:g}</text>')
    out.append(f'<line x1="{left}" x2="{wide - right}" y1="{high - bottom}" y2="{high - bottom}" stroke="{HAIRLINE}"/>')
    for f in (0, 50, 100, 150, 200, 250):
        out.append(f'<text x="{x(f):.1f}" y="{high - bottom + 18}" text-anchor="{"end" if f == 250 else "middle"}">{f}</text>')
    out.append(f'<text x="{(left + wide - right) / 2}" y="{high - 6}" text-anchor="middle">times a second</text>')
    for (name, line), color, width in zip(series.items(), (TEAL, NAVY), (4, 1.75), strict=True):
        points = " ".join(f"{x(f):.1f},{y(v):.1f}" for f, v in zip(hz, line, strict=True))
        out.append(f'<polyline points="{points}" fill="none" stroke="{color}" stroke-width="{width}" stroke-linejoin="round"><title>{name}</title></polyline>')
    step = x(hz[1]) - x(hz[0])
    for f, a, b in zip(hz, series["ours"], series[THEIRS], strict=True):
        out.append(f'<rect x="{x(f) - step / 2:.1f}" y="{top}" width="{step:.1f}" height="{high - top - bottom}" fill="none" pointer-events="all">'
                   f"<title>{f:.0f} times a second: ours {_n(a, 3)}, {THEIRS} {_n(b, 3)} ′/√Hz</title></rect>")
    return f'<svg viewBox="0 0 {wide} {high}" role="img" aria-label="Jitter of both traces, by how fast it is">{"".join(out)}</svg>'


def _offsets(dots: list[dict], limit: float) -> str:
    """What is left of the difference at each dot in each session, and the circle none may leave."""
    size, middle, room = 360, 180, 135
    reach = max(limit * 1.35, *(one["off_arcmin"] * 1.1 for one in dots))
    scale = room / reach
    out = [f'<line x1="{middle - room}" x2="{middle + room}" y1="{middle}" y2="{middle}" stroke="{HAIRLINE}" stroke-width="0.5"/>',
           f'<line x1="{middle}" x2="{middle}" y1="{middle - room}" y2="{middle + room}" stroke="{HAIRLINE}" stroke-width="0.5"/>',
           f'<circle cx="{middle}" cy="{middle}" r="{limit * scale:.1f}" fill="none" stroke="{NAVY}" stroke-width="1.25"/>']
    for one in dots:
        x, y = one["left_arcmin"]
        says = f"session {one['session']}, dot at {one['dot'][0]:g}, {one['dot'][1]:g}°: {one['off_arcmin']:.2f}′ (95% sure: {one['range'][0]:.2f} to {one['range'][1]:.2f})"
        out.append(f'<circle cx="{middle + x * scale:.1f}" cy="{middle - y * scale:.1f}" r="5" fill="{TEAL}" stroke="{PAPER}" stroke-width="1.5"><title>{escape(says)}</title></circle>')
    worst = max(dots, key=lambda one: one["off_arcmin"])
    if worst["off_arcmin"] > limit:
        x, y = worst["left_arcmin"]
        out.append(f'<text class="strong" x="{middle + x * scale:.1f}" y="{middle - y * scale - 11:.1f}" text-anchor="middle">{worst["dot"][0]:g}, {worst["dot"][1]:g}°</text>')
    out += [f'<text x="{middle}" y="20" text-anchor="middle">up</text>', f'<text x="{middle}" y="{size - 8}" text-anchor="middle">the circle: {limit:g}′ off</text>',
            f'<text x="{middle + room + 8}" y="{middle + 4}">right</text>']
    return f'<svg viewBox="0 0 {size} {size}" style="max-width:360px" role="img" aria-label="What is left of the difference at each dot">{"".join(out)}</svg>'


def _shares(share: dict) -> str:
    """Of each 100 open images: on fine, on coarse, on neither."""
    out, wide, bar = [], 560, 26
    for row, (key, name) in enumerate((("ours", "ours"), ("theirs", THEIRS))):
        one, at, top = share[key], 80.0, 8 + row * 44
        out.append(f'<text class="strong" x="0" y="{top + 18}">{name}</text>')
        for part, color in (("fine", TEAL_INK), ("coarse", "#67B2EA"), ("none", "#6F809A")):
            percent = one[f"percent_{part}"] or 0
            long = (wide - 80) * percent / 100
            if long > 0:
                said = {"fine": "on the fine signal", "coarse": "on the coarse signal", "none": "on neither"}[part]
                out.append(f'<rect x="{at:.1f}" y="{top}" width="{max(long - 2, 1):.1f}" height="{bar}" rx="3" fill="{color}"><title>{name}: {percent:.2f}% {said}</title></rect>')
            at += long
    return f'<svg viewBox="0 0 {wide} 86" role="img" aria-label="Share of the open images on each signal">{"".join(out)}</svg>'


# The sections --------------------------------------------------------------------------------------------------------------------------------


def _why(one: dict) -> str:
    first, rest = one["why"][:6], one["why"][6:]
    out = "<ul>" + "".join(f"<li>{escape(why)}</li>" for why in first) + "</ul>"
    if rest:
        out += f"<details><summary>and {len(rest)} more</summary><ul>" + "".join(f"<li>{escape(why)}</li>" for why in rest) + "</ul></details>"
    if one.get("would_be", "not enough") != "not enough":
        out += f'<p class="quiet">The numbers alone would say “{one["would_be"]}”. They do not count.</p>'
    return out


def _left_out(rows: list[tuple[str, str]]) -> str:
    return "<h3>Left out, and why</h3>" + _table(["why", "how much"], [list(row) for row in rows]) if rows else ""


def _minutes(seconds: float) -> str:
    return f"{seconds / 60:.1f} min" if seconds >= 60 else f"{seconds:.1f} s"


def _noise(one: dict, about: dict) -> str:
    n = one["numbers"]
    if not n:
        return _left_out([(x["why"], _minutes(x["seconds"])) for x in one["left_out"]])
    rows = [[axis, _n(a, 2, "′"), _n(b, 2, "′"), _n(r, 2), f"{low:.2f} to {high:.2f}"] for axis, a, b, r, (low, high) in
            zip(("sideways", "up and down"), n["ours_arcmin"], n["theirs_arcmin"], n["ratio"], n["ratio_range"], strict=True)]
    each = [[f"session {s['session']}", _minutes(s["seconds"]), _n(s["looks"])] for s in n["sessions"]]
    return (_legend() + _spectrum(one["spectrum"]) + '<p class="quiet">Jitter in arcmin per √Hz, both directions together.</p>' + _table(["", "ours", THEIRS, "ours over theirs", "95% sure"], rows)
            + _table(["rests on", "steady gaze", "looks at a dot"], each) + _left_out([(x["why"], _minutes(x["seconds"])) for x in one["left_out"]]))


def _place(one: dict, about: dict) -> str:
    left = _left_out([(x["why"], _minutes(x["seconds"])) for x in one["left_out"]])
    if not one.get("dots"):
        return left
    limit = next(x["value"] for x in about["limits"] if x["name"] == "offset_arcmin")
    scales: dict[str, dict] = {}
    for s in one["numbers"]["scales"]:
        scales.setdefault(s["session"], {})[s["axis"]] = f"{signed(s['percent'])}%"
    rows = [[f"session {d['session']}", f"{d['dot'][0]:g}, {d['dot'][1]:g}°", f"{signed(d['raw_arcmin'][0])}, {signed(d['raw_arcmin'][1])}′", f"{d['off_arcmin']:.2f}′",
             f"{d['range'][0]:.2f} to {d['range'][1]:.2f}", _minutes(d["seconds"])] for d in one["dots"]]
    return ('<p class="quiet">Each mark is one dot in one session: what is left of the difference there, after scale.</p>' + _offsets(one["dots"], limit)
            + _table(["our scale less theirs", "sideways", "up and down"], [[f"session {k}", v["sideways"], v["up and down"]] for k, v in scales.items()])
            + f"<details><summary>every dot ({len(rows)})</summary>" + _table(["", "dot", "as measured", "after scale", "95% sure", "rests on"], rows) + "</details>" + left)


def _usable(one: dict, about: dict) -> str:
    n = one["numbers"]
    if not n:
        return ""
    people = about["labels"][one["eye"]]
    rows = [[w["labels"], _n(w["numbers"]["ours_percent"], 2, "%"), _n(w["numbers"]["theirs_percent"], 2, "%"), _n(w["numbers"]["minutes"], 1, " min"), w["verdict"]] for w in one["ways"]]
    each = [[f"session {s['session']}", _n(s["ours_percent"], 2, "%"), _n(s["theirs_percent"], 2, "%"), _n(s["open"])] for s in n["sessions"]]
    return (_table(["eye called open", "ours", THEIRS, "rests on", ""], rows) + _table(["by session", "ours", THEIRS, "open images"], each)
            + _left_out([("gaze farther out than is judged", f"{_n(n['farther_out'])} images")]
                        + ([("the two people do not agree", f"{_n(people['disputed_images'])} images"), ("labeled by one person only", f"{_n(people['by_one_only'])} images")] if "disputed_images" in people else []))
            + f'<p class="quiet">Neither program can use {_n(n["lost_by_both_percent"], 2, "%")}. Counted as not usable because the table has no line for them: {_n(n["ours_has_not"])} images in ours, '
              f'{_n(n["theirs_has_not"])} in {THEIRS}’s.</p>')


def _blinks(one: dict, about: dict) -> str:
    n = one["numbers"]
    if not n:
        return ""
    rows = [[w["labels"], f"{_n(w['numbers']['caught'])} of {_n(w['numbers']['blinks'])}", _n(w["numbers"]["called_good_percent"], 2, "%"),
             f"{_n(w['numbers']['false_blinks'])} in {_n(w['numbers']['open_minutes'], 1)} min", w["verdict"]] for w in one["ways"]]
    halves = " and ".join(str(w["numbers"]["half_blinks"]) for w in one["ways"] if "person" in w["labels"] and "alone" in w["labels"])
    missed = ", ".join(f"session {m['session']} image {m['image']:,}" for m in n["missed"][:10])
    return (_table(["blinks as seen", "caught", "called good", "false", ""], rows)
            + _left_out([("blinks that only one person saw", f"{_n(n['blinks_of_one_only'])} blinks"), ("half blinks: the lid never covered the middle of the pupil, by each person’s labels", halves or "none"),
                         ("a lid partly over the pupil: not counted among those called good", f"{_n(n['moving_images'])} images")])
            + f'<p class="quiet">Rests on {_n(n["covered_images"])} images with the pupil covered. Of them {THEIRS} calls {_n(n["theirs_called_good_percent"], 2, "%")} usable. With a lid partly over the pupil, '
              f'we give a position in {_n(n["moving_called_good_percent"], 1, "%")}.{" Missed: " + escape(missed) + "." if missed else ""}</p>')


def _passes(name: str, about: dict) -> str:
    """What it takes to pass, with the limits that were used."""
    v = {one["name"]: f"{one['value']:g}" for one in about["limits"]}
    return {
        "noise": f"Passes if our jitter over OpenIris’s is at most {float(v['noise_ratio']):.2f}, sideways and up and down, and we are 95% sure of at most {v['noise_spread']}.",
        "place": f"Passes if the offset is within {v['offset_arcmin']}′ at every dot of every session, and our scale within {v['scale_percent']}%.",
        "usable": f"Passes if ours is no lower, within {v['within_deg']}° of straight ahead.",
        "blinks": f"Passes if we catch at least {v['caught_percent']}%, call at most {v['called_good_percent']}% of the covered images good, and report at most {v['false_in_10_min']} false blink in 10 minutes.",
    }[name]


def _matching(about: dict) -> str:
    rows = []
    for eye, one in about["matching"].items():
        for s in one.get("sessions", []):
            rows.append([f"session {s['session']}, {eye} eye", _n(s["minutes"], 1), _n(s["both"]), _n(s["only_ours"]), _n(s["only_theirs"]), _n(s["neither"]), _n(s["images_apart"])])
        if one:
            rows.append([f"all, {eye} eye", "", _n(one["both"]), _n(one["only_ours"]), _n(one["only_theirs"]), _n(one["neither"]), ""])
    return ("<section><h2>The same images</h2><p>Every figure above compares the two programs on images that both were given. Images that only one has are counted here, and more than a few of them "
            "leave every test unanswered.</p>" + _table(["", "minutes", "in both", "only in ours", f"only in {THEIRS}’s", "in neither", "images apart"], rows) + "</section>")


def _people(about: dict) -> str:
    rows, notes = [], []
    for eye, one in about["labels"].items():
        for n, person in enumerate(one.get("people", []), 1):
            rows.append([f"person {n}, {eye} eye", *(_n(person[k]) for k in ("open", "moving", "closed", "unclear"))])
        if "both_labeled" in one:
            notes.append(f"<li>{eye.capitalize()} eye: both labeled {_n(one['both_labeled'])} images and differ in {_n(one['disputed_images'])} of them ({_n(one['disputed_percent'], 2, '%')}). "
                         f"Both saw {_n(one['blinks_of_both'])} blinks; {_n(one['blinks_of_one_only'])} blinks only one of them saw.</li>")
    return ("<section><h2>What the two people saw</h2><p>People’s labels say when an eye was open and when it blinked, never either program. Where the two disagree, the images count in neither direction. "
            "Usable and Blinks are then worked out again from each person’s labels alone, and pass only if all three answers are a pass.</p>" + _table(["images called", "open", "moving", "closed", "unclear"], rows)
            + f"<ul>{''.join(notes)}</ul></section>")


def _coarse(about: dict) -> str:
    cells = []
    for eye, one in about["coarse_share"].items():
        body = '<p class="quiet">No images to show.</p>'
        if one and one["ours"]["images"]:
            body = _shares(one) + _table(["", "fine", "coarse", "neither", "open images"], [[name, *(_n(one[key][f"percent_{part}"], 2, "%") for part in ("fine", "coarse", "none")), _n(one[key]["images"])]
                                                                                         for key, name in (("ours", "ours"), ("theirs", THEIRS))])
        cells.append(f'<div class="eye"><h3>{eye.capitalize()} eye</h3>{body}</div>')
    legend = '<div class="legend">' + "".join(f'<span><i style="background:{c}"></i>{n}</span>' for n, c in (("fine", TEAL_INK), ("coarse", "#67B2EA"), ("neither", "#6F809A"))) + "</div>"
    return ("<section><h2>How often the coarse signal stands in</h2><p>Not a test, and worth a look beside Usable. After each image without a fine position, the experiment uses the coarse one, pupil "
            "against reflection, until the fine has been back for 50 ms. A tracker can be usable nearly always and still be on the coarse signal much of the time.</p>"
            + legend + f'<div class="eyes">{"".join(cells)}</div></section>')


def _inputs(about: dict) -> str:
    limits = _table(["limit", "used", "from", "what it says"], [[x["name"], _used(x, "value"), x["whose"], x["says"]] for x in about["limits"]], numbers=False)
    files = _table(["file", "", "SHA-256"], [[x["file"], x["is"], f"<code>{x['sha256']}</code>"] for x in about["inputs"]], numbers=False) if about["inputs"] else ""
    said = "".join(f"<li>{escape(one['program'])}: usable means “{escape(one.get('usable', ''))}”; filter: {escape(one.get('filter', ''))}.</li>" for one in about["programs"].values())
    return (f"<section><h2>The limits, and what went in</h2><ul>{said}</ul>{limits}{files}<p class=\"quiet\">Made {escape(about['made'])} by {escape(about['made_by'])}. What each test does in words: "
            "docs/contracts/comparing.md. This compares the two programs on one camera pair’s video. The numbers of Ressmeyer and others (2026), 0.39′ sideways and 0.44′ up and down, "
            "are for the camera that is chosen, and are still to be shown with it.</p></section>")


def page(about: dict) -> str:
    """The whole page."""
    title, means = HEAD[about["verdict"]]
    if about["changed_limits"] and about["verdict"] == "pass":
        title, means = "Passed, by other limits", "Every test passed in both eyes, but not by the design’s limits. This decides nothing: our data go to training only, and not to analysis."
    out = [f'<div class="over"><span class="mark"></span>{escape(about["programs"]["ours"]["program"])} against {escape(about["programs"]["theirs"]["program"])}, on the same images</div><h1>{title}</h1><p class="lead">{means}</p>']
    if about["changed_limits"]:
        out.append('<div class="changed"><h3>Not the design’s limits</h3><p>This report was made with other limits than the standard ones, so it decides nothing about whether our data can be analyzed:</p><ul>'
                   + "".join(f"<li>{escape(x['says'])}: {_used(x, 'value')}, and the standard is {_used(x, 'was')}</li>" for x in about["changed_limits"]) + "</ul></div>")
    rows = "".join(f"<tr><th>{NAMES[name]}</th><td>{escape(test['asks'])}</td>" + "".join(f"<td>{_badge(test['eyes'][eye]['verdict'])}</td>" for eye in ("left", "right")) + "</tr>"
                   for name, test in about["tests"].items())
    out.append(f'<table class="verdicts"><thead><tr><th>test</th><th>what it asks</th><th>left eye</th><th>right eye</th></tr></thead><tbody>{rows}</tbody></table>')
    for name, test in about["tests"].items():
        shown = {"noise": _noise, "place": _place, "usable": _usable, "blinks": _blinks}[name]
        eyes = "".join(f'<div class="eye"><header><h3>{eye.capitalize()} eye</h3>{_badge(one["verdict"])}</header>{_why(one)}{shown({**one, "eye": eye}, about)}</div>'
                       for eye, one in test["eyes"].items())
        out.append(f'<section><h2>{NAMES[name]}</h2><p>{_passes(name, about)}</p><p class="quiet">{HOW[name]}</p><div class="eyes">{eyes}</div></section>')
    out += [_coarse(about), _matching(about), _people(about), _inputs(about)]
    return (f'<!doctype html>\n<html lang="en">\n<head>\n<meta charset="utf-8">\n<meta name="viewport" content="width=device-width">\n<title>wl-xeyes against OpenIris: {title.lower()}</title>\n'
            f"<style>{_fonts()}{STYLE}</style>\n</head>\n<body>\n<main>\n" + "\n".join(out) + "\n</main>\n</body>\n</html>\n")
