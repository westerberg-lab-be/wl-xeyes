"""The mock-ups of the console's eye pages, opened in a real browser from disk, at the two widths they must hold.

Where there is no browser these are skipped, and with `WLXE_REQUIRE_BROWSER=1` (CI) that fails. The first one found is used: the
one Playwright was told to fetch (`python -m playwright install chromium`), or an installed Chrome.
"""

from __future__ import annotations

import math
import os
import re
import struct
import zlib
from dataclasses import replace

import numpy as np
import pytest
from pictures import ROOT

from wl_xgaze import finder

FOLDER = ROOT / "docs" / "mockups"
PAGES = sorted(path.name for path in FOLDER.glob("*.html"))
WIDTHS = (1280, 1920)

#: What overlaps, is cut, sticks out of its box or stands too close, each in words. Text is taken line by line, as it is drawn.
FAULTS = r"""() => {
  const faults = [], lines = [], shown = (r) => r.width > 0.5 && r.height > 0.5;
  const walk = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
  for (let node = walk.nextNode(); node; node = walk.nextNode()) {
    const text = node.textContent.trim(), box = node.parentElement;
    if (!text || box.closest("option, script, style")) continue;
    if (box.closest("svg") && box.closest(".logo")) continue;  // the lab's mark: its parts touch by design
    const range = document.createRange();
    range.selectNodeContents(node);
    const rects = box.closest("svg") ? [box.getBoundingClientRect()] : [...range.getClientRects()].filter(shown);
    if (!rects.length) faults.push(`not shown: "${text}"`);
    for (const r of rects) lines.push({text: text.slice(0, 50), box, r});
  }
  for (const input of document.querySelectorAll("input.field, select.field")) {
    if (input.tagName === "INPUT" && input.scrollWidth > input.clientWidth) faults.push(`cut: "${input.value}" in its field`);
    lines.push({text: input.value, box: input, r: input.getBoundingClientRect()});
  }
  for (const svg of document.querySelectorAll("svg.eye")) lines.push({text: svg.getAttribute("aria-label"), box: svg, r: svg.getBoundingClientRect()});
  const inside = (r, b) => r.left >= b.left - 0.5 && r.right <= b.right + 0.5 && r.top >= b.top - 1.5 && r.bottom <= b.bottom + 1.5;
  for (const {text, box, r} of lines) {
    if (r.right > document.documentElement.clientWidth || r.left < 0) faults.push(`outside the page: "${text}"`);
    for (let up = box; up && up !== document.body; up = up.parentElement) {
      const style = getComputedStyle(up), b = up.getBoundingClientRect();
      const framed = style.borderTopWidth !== "0px" || style.overflow !== "visible" || style.backgroundColor !== "rgba(0, 0, 0, 0)" || up.tagName === "svg";
      if (framed && up !== box && !inside(r, b)) faults.push(`sticks out of its ${up.tagName.toLowerCase()}.${up.getAttribute("class")}: "${text}"`);
      if (framed && up === box && !box.matches("input, select, svg") && !inside(r, b)) faults.push(`sticks out of its box: "${text}"`);
    }
  }
  for (let a = 0; a < lines.length; ++a) {
    for (let b = a + 1; b < lines.length; ++b) {
      const p = lines[a], q = lines[b];
      if (p.box.contains(q.box) || q.box.contains(p.box)) {
        if (p.box !== q.box && (p.box.matches("svg, input, select") || q.box.matches("svg, input, select"))) continue;  // named on purpose, inside the picture
      }
      const wide = Math.min(p.r.right, q.r.right) - Math.max(p.r.left, q.r.left), high = Math.min(p.r.bottom, q.r.bottom) - Math.max(p.r.top, q.r.top);
      if (wide > 1 && high > 3) faults.push(`over each other: "${p.text}" and "${q.text}"`);
      const flow = (n) => getComputedStyle(n).display === "inline" ? flow(n.parentElement) : n;  // one sentence with a bold word in it
      if (high > 3 && wide <= 1 && wide > -4 && flow(p.box) !== flow(q.box)) faults.push(`too close: "${p.text}" and "${q.text}"`);
    }
  }
  return faults;
}"""

MAGENTA = r"""() => [...document.querySelectorAll("body, body *")].filter((n) => {
  const style = getComputedStyle(n);
  return [style.color, style.backgroundColor, style.borderTopColor, style.fill, style.stroke].includes("rgb(201, 24, 123)");
}).length"""


@pytest.fixture(scope="module")
def browser():
    sync = pytest.importorskip("playwright.sync_api")
    with sync.sync_playwright() as playwright:
        tries = []
        for how in ({}, {"channel": "chrome"}):
            try:
                found = playwright.chromium.launch(**how)
                break
            except sync.Error as no:
                tries.append(str(no).splitlines()[0])
        else:
            if os.environ.get("WLXE_REQUIRE_BROWSER"):
                pytest.fail(f"no browser: {tries}")
            pytest.skip("no browser: python -m playwright install chromium")
        yield found
        found.close()


def open_page(browser, url: str, width: int):
    page = browser.new_page(viewport={"width": width, "height": 900})
    asked = []
    page.on("request", lambda request: asked.append(request.url))
    page.goto(url)
    page.evaluate("document.fonts.ready")
    return page, asked


def test_there_is_a_page_for_each_place():
    assert PAGES == ["always.html", "calibration.html", "daily-check.html", "session.html", "setup.html"]


@pytest.mark.parametrize("width", WIDTHS)
@pytest.mark.parametrize("name", PAGES)
def test_nothing_overlaps_is_cut_or_crowded(browser, name, width):
    page, asked = open_page(browser, (FOLDER / name).as_uri(), width)
    assert page.evaluate("document.documentElement.scrollWidth") <= width
    assert page.evaluate(FAULTS) == []
    assert all(url.startswith(FOLDER.as_uri()) for url in asked) and len(asked) > 8, "from disk, and nothing from a network"
    assert page.evaluate("[...document.images, ...document.querySelectorAll('image')].length") > 0
    missing = page.evaluate("[...document.fonts].filter((f) => f.status === 'error').map((f) => f.family)")
    assert not missing and page.evaluate("document.fonts.check('600 12px \"IBM Plex Sans Condensed\"')")
    assert page.evaluate("getComputedStyle(document.body).backgroundColor") == "rgb(3, 7, 17)"
    assert page.evaluate(MAGENTA) <= 1
    page.close()


@pytest.mark.parametrize("html, fault", [
    ('<p style="position:absolute;left:10px;top:10px">one</p><p style="position:absolute;left:20px;top:14px">two</p>', "over each other"),
    ('<div style="width:40px;overflow:hidden;white-space:nowrap">much too long for it</div>', "sticks out"),
    ('<button style="width:30px;white-space:nowrap;padding:0">too long</button>', "sticks out"),
    ('<div style="display:flex"><span>one</span><b style="display:block">two</b></div>', "too close"),
    ('<input class="field" style="width:30px" value="123456789">', "cut"),
    ('<p style="white-space:nowrap;margin-left:1250px">off the page at the right</p>', "outside the page"),
])
def test_the_browser_test_can_fail(browser, tmp_path, html, fault):
    path = tmp_path / "bad.html"
    path.write_text(f"<!doctype html><meta charset=utf-8><body>{html}", encoding="utf-8")
    page, _ = open_page(browser, path.as_uri(), 1280)
    assert any(fault in one for one in page.evaluate(FAULTS)), page.evaluate(FAULTS)
    page.close()


# ------------------------------------------------------------------------------------- what needs no browser


@pytest.mark.parametrize("name", PAGES)
def test_a_page_says_what_it_is(name):
    raw = (FOLDER / name).read_bytes()
    assert raw.startswith(b'<!doctype html>\n<html lang="en">\n<head>\n<meta charset="utf-8">\n'), "Safari guesses wrong otherwise"
    text = raw.decode("utf-8")
    assert "Mock-up: simulated eyes, made-up counts" in text
    assert not re.search(r"<script|https?://", text)
    for word, meaning in (("P1", "right reflection"), ("P4", "ine reflection")):
        seen = re.sub(r"<[^>]*>", "", text)
        assert word not in seen or re.search(rf"{meaning}[^.]*\({word}\)", seen), f"{word} is not explained"


def test_only_the_labs_colors():
    """The navies that were retired, and the browser's own, are not near."""
    allowed = {"#030711", "#0b111d", "#0f1725", "#131f32", "#faf8f3", "#c9187b", "#12a5a1", "#67b2ea", "#6f809a",  # wl-style BRAND.md
               "#8ea0bc", "#0f3a44", "#5cba80", "#133427", "#e6a646", "#382a12", "#f07166", "#3c1b1a"}  # wl-xcon's console
    for path in (FOLDER / "console.css", *(FOLDER / name for name in PAGES)):
        text = path.read_text(encoding="utf-8")
        assert {color.lower() for color in re.findall(r"#[0-9a-fA-F]{6}\b", text)} <= allowed, path.name
        assert not re.search(r"opacity|rgba?\(|: navy\b", text), path.name


@pytest.mark.parametrize("side", ["left", "right"])
def test_the_marks_are_where_the_finder_finds_them(side):
    """Drawn by the simulation, measured by the finder: the picture on the page gives the same again."""
    raw, at, lines = (FOLDER / "img" / f"{side}-full.png").read_bytes(), 8, b""
    while at < len(raw):
        size, kind = struct.unpack(">I4s", raw[at:at + 8])
        if kind == b"IHDR":
            wide, high = struct.unpack(">II", raw[at + 8:at + 16])
        lines += raw[at + 8:at + 8 + size] if kind == b"IDAT" else b""
        at += size + 12
    image = np.frombuffer(zlib.decompress(lines), np.uint8).reshape(high, wide + 1)[:, 1:]
    start = finder.Settings()
    model = start.p4_model if side == "left" else (-start.p4_model[0], *start.p4_model[1:])
    found = finder.find(np.ascontiguousarray(image), 30.0, replace(start, p4_model=model))
    drawn = [tuple(map(float, m)) for m in re.findall(r'data-x="([\d.]+)" data-y="([\d.]+)"', (FOLDER / "always.html").read_text(encoding="utf-8"))]
    assert min(math.dist(found.p4, one) for one in drawn) < 0.05
    assert all((FOLDER / link).is_file() for name in PAGES for link in re.findall(r'href="(img/[^"]+)"', (FOLDER / name).read_text(encoding="utf-8")))
