"""Ours against OpenIris: the four tests of the design's §8, and what keeps one from passing by accident.

Simulated pairs of traces, with each limit met and missed by a hair: three sessions at 500/s. The limits are the design's own but for
the length of a session, which is 4 minutes here to keep the suite short, and the design's 30 where that is what is tested.
Nothing here is a file of OpenIris's: what its operator hands over is our table."""

from __future__ import annotations

import json
import math
import re
from dataclasses import fields, replace
from pathlib import Path

import numpy as np
import pytest
import sessions
from test_mockups import FAULTS, MAGENTA, browser, open_page  # noqa: F401 (browser is a fixture)

from wl_xgaze import compare, comparepage, improved, join, rawvideo
from wl_xgaze.compare import Dot, Labels, Limits, Span, TableError, Trace, Track
from wl_xgaze.live import Barcode
from wl_xgaze.rawvideo import Eye

RATE = 500.0
SESSIONS = ("a", "b", "c")
LENGTH, WHOLE = int(4 * 60 * RATE), int(30 * 60 * RATE)
PX = np.array([[3.1, 0.2], [0.1, -3.3]])  #: px for a degree to the right and up: an eye that looks up moves things up, y down
NOISE = 0.39 / 60  #: degrees, each axis
DOTS = [(0, 0), (-5, 0), (5, 0), (0, -5), (0, 5), (-8, 0), (8, 0), (0, -8), (0, 8)]
VISIT = 1000  #: images at one dot
BLINKS = {"a": 67, "b": 67, "c": 66}
OPEN = 1560  #: images open before each blink: 200 of them are 10.4 minutes


class Pair:
    """Both programs' traces, the two people's labels, and the dots. `eyes` is one eye where one will do."""

    def __init__(self, eyes=("left",), sessions=SESSIONS, length=LENGTH):
        rng = np.random.default_rng(13)  # with 12, the luck of the draw is 1.01 times in so short a session, and "too close to tell"
        self.ours, self.theirs, self.closed, self.open, self.dots, spans = {}, {}, {}, {}, {}, [{}, {}]
        for name in sessions:
            at = np.arange(length) // VISIT
            places = np.array(DOTS)[at % len(DOTS)]
            self.dots[name] = [Dot(x, y, first, min(first + VISIT, length) - 1) for first, (x, y) in
                               zip(range(0, length, VISIT), np.array(DOTS)[np.arange(math.ceil(length / VISIT)) % len(DOTS)].tolist(), strict=True)]
            gaze = places + np.cumsum(rng.normal(0, 0.002, (length, 2)), 0) * 0.02 + rng.normal(0, 0.2, (at[-1] + 1, 2))[at]
            for eye in eyes:
                # Each blink: the lid comes down in 15 images, covers the pupil for 60, and goes up in 25.
                state, a, b = np.full(length, 1), [], []
                labeled = BLINKS[name] * (OPEN + 100)
                for start in range(OPEN, labeled, OPEN + 100):
                    state[start:start + 15], state[start + 15:start + 75], state[start + 75:start + 100] = 2, 3, 2
                    for side, off in ((a, 0), (b, 1 + start % 3)):
                        side += [Span(start - OPEN, start - 1 + off, "open"), Span(start + off, start + 14, "moving"),
                                 Span(start + 15, start + 74, "closed"), Span(start + 75, start + 99, "moving")]
                spans[0][name, eye], spans[1][name, eye] = a, b
                self.closed[name, eye] = np.flatnonzero(state == 3)
                self.open[name, eye] = np.flatnonzero((state == 1) & (np.arange(length) < labeled))
                for side, program in ((self.ours, 0), (self.theirs, 1)):
                    good = (state == 1) & (np.arange(length) % 2000 // 20 != (35, 65)[program])  # 1 of 100 lost, in each its own
                    seen = gaze + rng.normal(0, NOISE, (length, 2))
                    side[name, eye] = Track(np.arange(length), (seen @ PX.T).astype(np.float32), good, (gaze @ PX.T * -1.5).astype(np.float32), state != 3,
                                            state != 1)
        for key, one in self.ours.items():  # as many usable in both, to the image
            at = self.open[key]
            more = int(self.theirs[key].fine_usable[at].sum() - one.fine_usable[at].sum())
            at = at[one.fine_usable[at] == (more < 0)]
            one.fine_usable[at[: abs(more)]] = more > 0
        self.labels = [Labels(f"person {n}", False, s) for n, s in enumerate(spans, 1)]

    def with_ours(self, **how) -> Trace:
        """Ours, with every track changed by `how[name](track's value, its key)`."""
        return trace({key: replace(track, **{name: change(getattr(track, name).copy(), key) for name, change in how.items()})
                      for key, track in self.ours.items()})

    def report(self, ours=None, **more) -> compare.Report:
        return compare.report(ours or trace(self.ours), more.pop("theirs", None) or trace(self.theirs, "OpenIris"), more.pop("labels", self.labels),
                              more.pop("dots", self.dots), **({"limits": Limits(session_minutes=4)} | more))


def trace(tracks, program="wl-xeyes", **header) -> Trace:
    return Trace(program, RATE, {"filter": "none", "usable": "as the program says", **header}, tracks)


def without(track: Track, images: np.ndarray) -> Track:
    keep = ~np.isin(track.image, images)
    return Track(*(getattr(track, name)[keep] for name in ("image", "fine", "fine_usable", "coarse", "coarse_usable", "blink")))


@pytest.fixture(scope="module")
def pair() -> Pair:
    return Pair()


@pytest.fixture(scope="module")
def whole() -> compare.Report:
    """Both eyes, at the design's own limits."""
    return Pair(eyes=("left", "right"), length=WHOLE).report(limits=None)


@pytest.fixture(scope="module")
def both(pair) -> compare.Report:
    return pair.report()


def spoil(good: np.ndarray, at: np.ndarray, to=False) -> np.ndarray:
    good[at] = to
    return good


# Pass and fail ----------------------------------------------------------------------------------------------


def changed(pair: Pair, test: str, case: str) -> compare.Report:
    """The pair with one thing just within or just past one limit."""
    first = ("a", "left")
    if test == "noise":
        if case == "passes":
            return pair.report()
        rng = np.random.default_rng(5)  # 5% more in all: the squares add
        more = NOISE * math.sqrt(1.05**2 - 1)
        return pair.report(pair.with_ours(fine=lambda fine, key: (fine + rng.normal(0, more, fine.shape) @ PX.T).astype(np.float32)))
    if test == "place":
        arcmin = 0.9 if case == "passes" else 1.1
        return pair.report(pair.with_ours(fine=lambda fine, key: (fine + PX @ [0.6 * arcmin / 60, 0.8 * arcmin / 60]).astype(np.float32)))
    if test == "scale":
        part = 1.009 if case == "passes" else 1.011
        return pair.report(pair.with_ours(fine=lambda fine, key: fine * part))
    if test == "usable":
        images = sum(len(at) for at in pair.open.values())
        fewer = 0 if case == "passes" else math.ceil(images / 1000)
        return pair.report(pair.with_ours(fine_usable=lambda good, key: spoil(good, pair.open[key][good[pair.open[key]]][:fewer] if key == first else [])))
    if test == "missed":
        shown = 200 - (198 if case == "passes" else 197)

        def miss(blink, key):
            if key == first:
                for start in range(OPEN, shown * (OPEN + 100), OPEN + 100):
                    blink[start:start + 100] = False
            return blink
        return pair.report(pair.with_ours(blink=miss))
    if test == "called good":
        wrong = 120 if case == "passes" else 132
        return pair.report(pair.with_ours(fine_usable=lambda good, key: spoil(good, pair.closed[key][:wrong] if key == first else [], True)))
    if test == "false":
        false = [2000, 5500][:1 if case == "passes" else 2]

        def blinks(blink, key):
            for start in false if key == first else []:
                blink[start:start + 40] = True
            return blink
        return pair.report(pair.with_ours(blink=blinks))
    raise AssertionError(test)


@pytest.mark.parametrize("case", ["passes", "fails"])
@pytest.mark.parametrize("test, judged", [("noise", "noise"), ("place", "place"), ("scale", "place"), ("usable", "usable"), ("missed", "blinks"),
                                          ("called good", "blinks"), ("false", "blinks")])
def test_each_of_the_four_passes_and_fails(pair, both, test, judged, case):
    """Equal noise and 5% more; offsets of 0.9 and 1.1 arcmin; 0.9% and 1.1% off in scale; 0.1 points fewer usable; 198 and 197 of 200
    blinks; 1.0% and 1.1% of the closed images called good; 1 and 2 false blinks in 10 minutes. The other three stay as they were."""
    report = both if (test, case) in (("noise", "passes"), ("usable", "passes")) else changed(pair, test, case)
    assert report.verdict(judged, "left") == ("pass" if case == "passes" else "fail"), report.why(judged, "left")
    for other in {"noise", "place", "usable", "blinks"} - {judged}:
        assert report.verdict(other, "left") == "pass", (other, report.why(other, "left"))
    numbers = report.about["tests"][judged]["eyes"]["left"]["numbers"]
    said = {"noise": lambda: max(numbers["ratio"]) < (1.005 if case == "passes" else 1.06), "place": lambda: abs(numbers["worst_offset_arcmin"] -
            (0.9 if case == "passes" else 1.1)) < 0.06, "scale": lambda: abs(abs(numbers["scale_percent"][0]) - (0.9 if case == "passes" else 1.1)) < 0.02,
            "usable": lambda: abs(numbers["difference_points"] - (0 if case == "passes" else -0.1)) < 0.02,
            "missed": lambda: numbers["caught"] == (198 if case == "passes" else 197) and numbers["blinks"] == 200,
            "called good": lambda: abs(numbers["called_good_percent"] - (1.0 if case == "passes" else 1.1)) < 1e-9,
            "false": lambda: numbers["false_blinks"] == (1 if case == "passes" else 2)}
    assert said[test](), numbers


def test_both_eyes_and_every_test_must_pass(pair, both, whole):
    """Two equal programs pass at the design's own limits, with nothing changed. With one eye there is no answer, however good it is."""
    assert whole.about["verdict"] == "pass" and whole.about["changed_limits"] == []
    assert {v: next(one["value"] for one in whole.about["limits"] if one["name"] == v) for v in ("session_minutes", "sessions", "blinks")} == {
        "session_minutes": 30, "sessions": 3, "blinks": 200}
    assert both.verdict("noise", "right") == "not enough" and "no images" in " ".join(both.why("noise", "right"))
    assert both.about["verdict"] == "not enough"


# Noise ----------------------------------------------------------------------------------------------------------


def test_noise_is_compared_at_the_same_bandwidth():
    """The same trace at 1000 and 500/s gives figures within 3%: white noise with the pairs averaged, as a longer exposure does it, and
    noise that stops below 250 Hz, every second image taken. A plain every-second image of white noise is another trace, with more in the band."""
    rng = np.random.default_rng(3)
    white = rng.normal(0, 0.5, 600_000)
    fine, coarse = compare.frame_noise(white, 1000), compare.frame_noise(white.reshape(-1, 2).mean(1), 500)
    assert abs(coarse / fine - 1) < 0.03 and abs(fine - 0.5 / math.sqrt(2)) < 0.01
    spectrum = np.fft.rfft(white)
    spectrum[np.fft.rfftfreq(len(white), 0.001) > 245] = 0
    quiet = np.fft.irfft(spectrum)
    assert abs(compare.frame_noise(quiet[::2], 500) / compare.frame_noise(quiet, 1000) - 1) < 0.03
    assert compare.frame_noise(white[::2], 500) / fine > 1.3
    # What an eye does, slow drift and a tremor at 90 Hz, is not counted as noise.
    moving = white.reshape(-1, 2).mean(1) + np.cumsum(rng.normal(0, 0.05, 300_000)) + 2 * np.sin(2 * np.pi * 90 * np.arange(300_000) / 500)
    assert abs(compare.frame_noise(moving, 500) / coarse - 1) < 0.03
    with pytest.raises(ValueError, match="500"):
        compare.frame_noise(white, 250)


def test_a_filtered_trace_is_not_compared_for_noise(pair):
    """A smoothed trace is quieter for nothing."""
    for header in ({"filter": "median of 3"}, {"filter": ""}):
        report = pair.report(theirs=trace(pair.theirs, "OpenIris", **header))
        assert report.verdict("noise", "left") == "not enough" and "filter" in " ".join(report.why("noise", "left"))
        assert report.verdict("blinks", "left") == "pass"


def test_numbers_that_are_too_small_are_not_less_noise(pair):
    """Ours with 10% more noise and everything 10% smaller has the jitter of theirs in pixels, and none of its quiet."""
    rng = np.random.default_rng(6)
    more = NOISE * math.sqrt(1.1**2 - 1)
    report = pair.report(pair.with_ours(fine=lambda fine, key: ((fine + rng.normal(0, more, fine.shape) @ PX.T) / 1.1).astype(np.float32)))
    assert report.verdict("noise", "left") == "fail" and min(report.about["tests"]["noise"]["eyes"]["left"]["numbers"]["ratio"]) > 1.08


def test_two_that_are_both_bad_do_not_pass(pair):
    """Equal noise of 2 arcmin, and images that both lose."""
    rng = np.random.default_rng(8)
    noisy = [trace({key: replace(t, fine=(t.fine + rng.normal(0, 2 / 60, t.fine.shape) @ PX.T).astype(np.float32)) for key, t in side.items()}, name)
             for side, name in ((pair.ours, "wl-xeyes"), (pair.theirs, "OpenIris"))]
    report = pair.report(noisy[0], theirs=noisy[1])
    assert report.verdict("noise", "left") == "not enough" and "both" in " ".join(report.why("noise", "left"))
    lost = [trace({key: replace(t, fine_usable=spoil(t.fine_usable.copy(), pair.open[key][: len(pair.open[key]) // 4])) for key, t in side.items()}, name)
            for side, name in ((pair.ours, "wl-xeyes"), (pair.theirs, "OpenIris"))]
    report = pair.report(lost[0], theirs=lost[1])
    assert report.verdict("usable", "left") == "not enough" and "both" in " ".join(report.why("usable", "left"))


# Too little -----------------------------------------------------------------------------------------------------


def test_too_little_data_is_said_not_passed(pair):
    """199 blinks, 2 sessions, 3 short ones, 4 dots, labels of one person: never a pass, and the reason in words."""
    fewer = [replace(one, spans={key: [s for s in spans if key != ("c", "left") or s.last < 65 * (OPEN + 100) + OPEN] for key, spans in one.spans.items()})
             for one in pair.labels]
    report = pair.report(labels=fewer)
    assert report.verdict("blinks", "left") == "not enough" and "199 blinks" in " ".join(report.why("blinks", "left"))
    assert report.verdict("noise", "left") == "pass"

    two = [trace({key: t for key, t in side.items() if key[0] != "c"}, name) for side, name in ((pair.ours, "wl-xeyes"), (pair.theirs, "OpenIris"))]
    report = pair.report(two[0], theirs=two[1])
    for test in compare.TESTS:
        assert report.verdict(test, "left") == "not enough" and "2 sessions" in " ".join(report.why(test, "left")), test
    assert report.about["verdict"] == "not enough"

    # A little steady gaze: one look at each dot in each session is all there is.
    report = pair.report(dots={name: dots[:9] for name, dots in pair.dots.items()})
    assert report.verdict("noise", "left") == "not enough" and "s of steady gaze, and 60 are needed" in " ".join(report.why("noise", "left"))
    assert report.verdict("place", "left") == "not enough" and "in 1 looks" in " ".join(report.why("place", "left"))

    few = {name: [d for d in dots if (d.x_deg, d.y_deg) in DOTS[:4]] for name, dots in pair.dots.items()}
    report = pair.report(dots=few)
    assert report.verdict("place", "left") == "not enough" and "4 dots" in " ".join(report.why("place", "left"))

    for labels, said in (([pair.labels[0], replace(pair.labels[1], spans={k: v for k, v in pair.labels[1].spans.items() if k[0] != "b"})], "session b: not labeled"),
                         ([pair.labels[0]], "one person"), ([pair.labels[0], replace(pair.labels[0], labeler="x")], "the same"),
                         ([replace(one, spans={key: [replace(s, state="unclear") if s.state == "open" and n % 15 == 0 else s for n, s in enumerate(spans)]
                                               for key, spans in one.spans.items()}) if one is pair.labels[0] else one for one in pair.labels], "unclear"),
                         ([pair.labels[0], replace(pair.labels[1], saw_programs=True)], "saw")):
        report = pair.report(labels=labels)
        for test in ("usable", "blinks"):
            assert report.verdict(test, "left") == "not enough" and said in " ".join(report.why(test, "left")), said


def test_short_sessions_are_not_enough(pair):
    report = pair.report(limits=Limits())
    for test in compare.TESTS:
        assert report.verdict(test, "left") == "not enough" and "4.0 minutes" in " ".join(report.why(test, "left"))
    # A person may ask for less, and the page then says so before anything else.
    report = pair.report()
    assert report.verdict("noise", "left") == "pass"
    assert [one["name"] for one in report.about["changed_limits"]] == ["session_minutes"]
    page = report.page()
    assert 0 < page.index("Not the design’s limits") < page.index("<table")


# Unlike things ---------------------------------------------------------------------------------------------------


def test_only_the_same_images_are_compared(pair):
    """Images that one program has not are counted and shown, and more than a few of them end it."""
    missing = {key: without(t, np.arange(5000, 5400)) for key, t in pair.ours.items()}
    report = pair.report(trace(missing))
    matching = report.about["matching"]["left"]
    assert matching["only_theirs"] == 1200 and matching["only_ours"] == 0 and matching["both"] == 3 * LENGTH - 1200
    assert report.verdict("usable", "left") == "fail", "an image we have not is one we could not use"
    assert "1,200" in report.page()
    many = {key: without(t, np.arange(50_000, 53_000)) for key, t in pair.theirs.items()}
    report = pair.report(theirs=trace(many, "OpenIris"))
    for test in compare.TESTS:
        assert report.verdict(test, "left") == "not enough" and "only one of the two" in " ".join(report.why(test, "left"))


def test_traces_that_are_a_few_images_apart_are_caught(pair):
    """Also when they slip in the middle of one session."""
    def slipped(track, after):
        moved = np.arange(LENGTH) - 2 * (np.arange(LENGTH) >= after)
        return replace(track, fine=track.fine[moved], fine_usable=track.fine_usable[moved])

    for after in (0, 85_000):
        report = pair.report(theirs=trace({key: slipped(t, after) if key[0] == "b" else t for key, t in pair.theirs.items()}, "OpenIris"))
        for test in compare.TESTS:
            assert report.verdict(test, "left") == "not enough" and "2 images apart" in " ".join(report.why(test, "left")), after


def test_a_program_is_not_compared_with_itself(pair):
    with pytest.raises(TableError, match="itself"):
        pair.report(theirs=trace(pair.theirs))
    report = pair.report(trace(pair.theirs), theirs=trace(pair.theirs, "OpenIris"))
    assert report.verdict("noise", "left") == "not enough" and "the very same numbers" in " ".join(report.why("noise", "left"))
    with pytest.raises(TableError, match="no labels"):
        pair.report(labels=[])
    with pytest.raises(TableError, match="500.0 and 1000.0"):
        pair.report(theirs=replace(trace(pair.theirs, "OpenIris"), rate_hz=1000.0))


def test_a_mirrored_trace_is_named(pair):
    report = pair.report(theirs=trace({key: replace(t, fine=-t.fine) for key, t in pair.theirs.items()}, "OpenIris"))
    assert report.verdict("place", "left") != "pass" and "mirrored" in " ".join(report.why("place", "left"))


def test_the_reason_gives_the_difference_in_scale_with_its_sign(pair):
    """1.1% too large is said with a plus, 1.1% too small with a minus, each as the number it was judged by; a difference that rounds to
    nothing has no sign."""
    for part, sign in ((1.011, "+"), (0.989, "-")):
        report = pair.report(pair.with_ours(fine=lambda fine, key: fine * part))  # noqa: B023
        why = " ".join(report.why("place", "left"))
        off = re.findall(r"session (\w): (sideways|up and down), our scale is (\S+)% off", why)
        scales = {(s["session"], s["axis"]): s["percent"] for s in report.about["tests"]["place"]["eyes"]["left"]["numbers"]["scales"]}
        assert off, why
        for session, axis, said in off:
            assert re.fullmatch(r"[+-]\d\.\d\d", said) and said[0] == sign, why
            assert float(said) == pytest.approx(scales[session, axis], abs=0.0051)
    # A hair smaller than theirs: -0.001%, which is said as nothing.
    report = pair.report(pair.with_ours(fine=lambda fine, key: pair.theirs[key].fine * 0.99999))
    numbers = report.about["tests"]["place"]["eyes"]["left"]["numbers"]["scale_percent"]
    assert all(-0.005 < one < 0 for one in numbers), numbers
    assert "our scale differs by 0.00% sideways and 0.00% up and down" in " ".join(report.why("place", "left"))


# The hard moments ---------------------------------------------------------------------------------------------------


def test_the_labels_decide_when_an_eye_is_open(pair, both):
    """Neither program's blink mark has a say: with every mark of theirs and ours gone, the images that count are the same."""
    none = pair.with_ours(blink=lambda blink, key: blink & False)
    report = pair.report(none)
    was, now = (r.about["tests"]["usable"]["eyes"]["left"]["numbers"] for r in (both, report))
    assert was == now and report.verdict("blinks", "left") == "fail"
    # Unusable images in a labeled-open eye count against us whatever we call them.
    lost = pair.with_ours(fine_usable=lambda good, key: spoil(good, pair.open[key][:2000]), blink=lambda blink, key: spoil(blink, pair.open[key][:2000], True))
    report = pair.report(lost)
    assert report.verdict("usable", "left") == "fail" and report.about["tests"]["usable"]["eyes"]["left"]["numbers"]["open_images"] == was["open_images"]


def test_where_the_two_people_disagree_it_is_said_and_no_pass_rests_on_one_of_them(pair):
    """The second person saw no blink where the first saw 10, and calls our misses open."""
    first, second = pair.labels
    starts = [OPEN + n * (OPEN + 100) for n in range(10)]
    merged = [Span(s.first, s.last, "open") if s.state != "open" and any(b <= s.first < b + 100 for b in starts) else s for s in second.spans["a", "left"]]
    labels = [first, replace(second, spans=second.spans | {("a", "left"): merged})]
    report = pair.report(labels=labels)
    agreement = report.about["labels"]["left"]
    assert agreement["blinks_of_one_only"] == 10 and agreement["disputed_images"] >= 1000
    assert report.verdict("blinks", "left") == "not enough"
    why = " ".join(report.why("blinks", "left"))
    assert "190 blinks" in why
    assert "10 blinks" in report.page()
    # With fewer blinks asked for, what both agree on would pass; by the second person alone, the 10 that we saw are false.
    report = pair.report(labels=labels, limits=Limits(session_minutes=4, blinks=150))
    ways = [one["verdict"] for one in report.about["tests"]["blinks"]["eyes"]["left"]["ways"]]
    assert ways == ["pass", "pass", "fail"] and report.verdict("blinks", "left") == "not enough" and "which of them one believes" in report.why("blinks", "left")[0]


def test_losing_the_hard_fixations_does_not_make_it_quieter(pair):
    """Noise is taken where both are usable, and how much of the fixation time that leaves is shown, with the reasons."""
    hard = pair.with_ours(fine_usable=lambda good, key: spoil(good, np.arange(LENGTH) % (2 * VISIT) < VISIT * 1.2))
    report = pair.report(hard)
    assert report.verdict("noise", "left") == "not enough" and "of the fixation time" in " ".join(report.why("noise", "left"))
    left_out = report.about["tests"]["noise"]["eyes"]["left"]["left_out"]
    assert any("ours" in one["why"] and one["seconds"] > 300 for one in left_out)


def test_a_place_is_judged_for_every_dot(pair):
    """One dot of nine 1.5 arcmin off in one session fails it, and is named; one that we hardly ever see is not left out in silence."""
    at = np.arange(LENGTH) // VISIT % len(DOTS) == 6
    off = pair.with_ours(fine=lambda fine, key: np.where(at[:, None] & (key[0] == "b"), fine + (PX @ [1.5 / 60, 0]).astype(np.float32), fine))
    report = pair.report(off)
    assert report.verdict("place", "left") == "fail" and "8, 0" in " ".join(report.why("place", "left"))
    blind = pair.with_ours(fine_usable=lambda good, key: spoil(good, at & (np.arange(LENGTH) % 10 > 0)))
    report = pair.report(blind)
    assert report.verdict("place", "left") == "not enough" and "at the dot at 8, 0° ours is usable in 10% of" in " ".join(report.why("place", "left"))


def test_dots_that_are_not_where_the_eye_looked_give_no_degrees(pair):
    """The wrong session's dots: nothing in degrees is worked out from them."""
    wrong = {name: [replace(dot, x_deg=DOTS[(n * 5 + 2) % 9][0], y_deg=DOTS[(n * 5 + 2) % 9][1]) for n, dot in enumerate(dots)] for name, dots in pair.dots.items()}
    report = pair.report(dots=wrong)
    for test in ("noise", "place", "usable"):
        assert report.verdict(test, "left") == "not enough" and "do not fit the dots" in " ".join(report.why(test, "left")), test


def test_images_theirs_has_not_could_have_been_good(pair):
    """Where a pass would come only from what OpenIris was never given, there is none."""
    fewer = {key: without(t, np.arange(5000, 5400)) for key, t in pair.theirs.items()}
    report = pair.report(theirs=trace(fewer, "OpenIris"))
    assert report.verdict("usable", "left") == "not enough" and "has not 1200" in " ".join(report.why("usable", "left"))


def test_a_mark_that_flickers_is_one_false_blink_and_one_that_touches_a_blink_is_none(pair):
    def blinks(blink, key):
        if key == ("a", "left"):
            blink[2000:2100:10] = True
            blink[OPEN - 20:OPEN - 5] = True  # ends 10 ms before a person sees the lid
        return blink

    report = pair.report(pair.with_ours(blink=blinks))
    assert report.about["tests"]["blinks"]["eyes"]["left"]["numbers"]["false_blinks"] == 1 and report.verdict("blinks", "left") == "pass"


def test_one_person_cannot_make_both_files(pair):
    report = pair.report(labels=[pair.labels[0], replace(pair.labels[1], labeler=pair.labels[0].labeler)])
    assert report.verdict("blinks", "left") == "not enough" and "same person" in " ".join(report.why("blinks", "left"))


def test_too_close_to_tell_is_no_pass(pair):
    """2% more noise, seen in 4 minutes a session: a fail or no answer, never a pass; and offsets that scatter across the limit."""
    rng = np.random.default_rng(7)
    report = pair.report(pair.with_ours(fine=lambda fine, key: (fine + rng.normal(0, NOISE * 0.2, fine.shape) @ PX.T).astype(np.float32)))
    assert report.verdict("noise", "left") != "pass"
    look = np.arange(LENGTH) // VISIT
    scatter = np.where(look % 9 == 6, np.where(look // 9 % 2, 1.6, 0.2), 0.0) / 60
    report = pair.report(pair.with_ours(fine=lambda fine, key: (fine + (scatter[:, None] * np.array([1.0, 0])) @ PX.T).astype(np.float32)))
    assert report.verdict("place", "left") == "not enough" and "too close to tell" in " ".join(report.why("place", "left"))


# The share on coarse (P17) -------------------------------------------------------------------------------------------


@pytest.mark.parametrize("rate", [500, 1000])
def test_the_share_on_coarse_is_what_wl_xcon_would_use(rate):
    """The contract's own reference, sample by sample, beside ours in one go."""
    rng = np.random.default_rng(rate)
    for trial in range(30):
        length = 3000
        fine, coarse = (np.repeat(rng.random(length) > p, rng.integers(1, (3, 40, 120)[trial % 3], length))[:length] for p in (0.4 if trial % 2 else 0.05, 0.3))
        joiner = join.Joiner()
        slow = [joiner.step(n / rate, (0.0, 0.0) if f else None, (1.0, 1.0) if c else None)[2] for n, (f, c) in enumerate(zip(fine, coarse, strict=True))]
        assert [(None, "fine", "coarse")[k] for k in compare.joined_from(fine, coarse, rate)] == slow


def test_the_report_shows_the_share_on_coarse(pair, both):
    """Every 20th image lost keeps the eye on coarse all the time, though it is usable 94 times in 100."""
    share = both.about["coarse_share"]["left"]["ours"]
    assert 1 < share["percent_coarse"] < 10
    rare = pair.with_ours(fine_usable=lambda good, key: spoil(good, np.arange(7, LENGTH, 20)))
    report = pair.report(rare)
    assert report.about["coarse_share"]["left"]["ours"]["percent_coarse"] > 95
    assert "coarse" in report.page()


# The tables -------------------------------------------------------------------------------------------------------------


def small(folder) -> Trace:
    out = trace({("a", "left"): Track(np.array([3, 4, 6]), np.array([[1.25, -2], [np.nan, np.nan], [3, 4]], np.float32), np.array([True, False, False]),
                                      np.array([[1, 2], [3, 4], [np.nan, np.nan]], np.float32), np.array([True, True, False]), np.array([False, False, True]))})
    compare.write_table(out, folder / "one.csv")
    return out


def test_a_table_is_read_as_it_was_written(tmp_path):
    was = small(tmp_path)
    now = compare.read_table(tmp_path / "one.csv")
    assert (now.program, now.rate_hz, now.header) == (was.program, was.rate_hz, was.header | {"file": "one.csv", "sha256": now.header["sha256"]})
    for name in ("image", "fine", "fine_usable", "coarse", "coarse_usable", "blink"):
        assert np.array_equal(getattr(now.tracks["a", "left"], name), getattr(was.tracks["a", "left"], name), equal_nan=name in ("fine", "coarse")), name


@pytest.mark.parametrize("was, now, said", [
    ("a,left,4,", "a,left,3,", "image 3"), ("a,left,6,", "a,left,2,", "image 2"), ("a,left,4,nan,nan,0", "a,left,4,nan,nan,1", "usable"),
    ("a,left,4,", "a,middle,4,", "middle"), ("# program: wl-xeyes\n", "", "program"), ("# rate_hz: 500.0\n", "# rate_hz: fast\n", "rate_hz"),
    ("# usable: as the program says\n", "", "usable"), ("session,eye,image", "eye,session,image", "columns"), ("a,left,4,nan", "a,left,4,", "line"),
    ("1.25", "inf", "inf"),
])
def test_a_wrong_table_is_refused_with_its_reason(tmp_path, was, now, said):
    small(tmp_path)
    path = tmp_path / "one.csv"
    text = path.read_text()
    assert was in text
    path.write_text(text.replace(was, now, 1))
    with pytest.raises(TableError, match=said):
        compare.read_table(path)


def test_labels_and_dots_are_read_and_wrong_ones_refused(tmp_path):
    path = tmp_path / "p.csv"
    head = "# labeler: A\n# saw_programs: no\nsession,eye,first,last,state\n"
    path.write_text(head + "a,left,0,99,open\na,left,100,120,closed\n")
    labels = compare.read_labels(path)
    assert (labels.labeler, labels.saw_programs) == ("A", False) and labels.spans == {("a", "left"): [Span(0, 99, "open"), Span(100, 120, "closed")]}
    for rows, said in (("a,left,0,99,open\na,left,99,120,closed\n", "99"), ("a,left,9,5,open\n", "ends before"), ("a,left,0,9,shut\n", "shut"), ("a,up,0,9,open\n", "up")):
        path.write_text(head + rows)
        with pytest.raises(TableError, match=said):
            compare.read_labels(path)
    path.write_text(head.replace("no", "a bit") + "a,left,0,9,open\n")
    with pytest.raises(TableError, match="saw_programs"):
        compare.read_labels(path)
    path.write_text("session,x_deg,y_deg,first,last\na,-5,0,0,99\na,5.5,0,100,200\n")
    assert compare.read_dots(path) == {"a": [Dot(-5, 0, 0, 99), Dot(5.5, 0, 100, 200)]}


def test_our_table_comes_from_a_re_read_of_the_video(tmp_path):
    """Image numbers count the recording's pulses, so a dropped image leaves a hole, and images read from patches are not in it."""
    import subprocess

    from pictures import program

    sessions.two_eyes(tmp_path, 240)
    sessions.settings_file(tmp_path, sessions.camera_file(tmp_path))
    sessions.record(tmp_path, "one")
    storage, xeyes, out = tmp_path / "storage" / "one" / "1", tmp_path / "one" / "xeyes" / "1", tmp_path / "ours.csv"
    (storage / "video" / "right-0001.ximg").unlink()
    subprocess.run([program("xgaze-retrack"), xeyes, storage], check=True, capture_output=True)
    compare.main(["table", "--out", str(out), "--recording", "s1", str(xeyes), str(storage)])
    trace_, rows = compare.read_table(out), improved.open(storage).rows
    assert set(trace_.tracks) == {("s1", "left")} and trace_.program.startswith("wl-xeyes") and trace_.header["filter"] == "none"
    track = trace_.tracks["s1", "left"]
    assert track.image.tolist() == [n for n in range(240) if n != 150]
    read = rows[rows.left_source == improved.Source.VIDEO]
    assert np.array_equal(track.fine_usable, read.left_fine_mark == 0) and np.array_equal(track.blink, read.left_fine_mark == 1) and track.blink.any()
    good = track.fine_usable
    assert np.array_equal(track.fine[good, 0], read.left_fine_x[good]) and np.array_equal(track.coarse[track.coarse_usable, 1], read.left_coarse_y[track.coarse_usable])
    # What whoever runs the other program needs: which image of the video has which number.
    compare.main(["images", "--out", str(tmp_path / "images.csv"), "--recording", "s1", str(xeyes), str(storage)])
    lines = (tmp_path / "images.csv").read_text().splitlines()
    assert lines[0] == "session,eye,place,image,file" and lines[1] == "s1,left,0,0,left-0001.ximg" and lines[152] == "s1,left,151,152,left-0001.ximg"


def test_images_of_two_counts_have_their_own_numbers_without_a_time_of_the_cameras(tmp_path):
    """The left camera gives no time, and the pulse count starts over after 20 images: each image still has the number of its own row.
    The right camera drops one, whose number is then in no line of that eye."""
    came = {"left": [*range(40)], "right": [k for k in range(40) if k != 5]}
    for name, eye in (("left", Eye.LEFT), ("right", Eye.RIGHT)):
        rawvideo.write(tmp_path / f"{name}.ximg", (
            rawvideo.Record(eye, Barcode.LOW, k, k % 20, rawvideo.CAMERA_TIME_UNKNOWN if eye == Eye.LEFT else 1 + k * sessions.MS, 950_000, 64, 64,
                            sessions.START_NS + k * sessions.MS, bytes(4096)) for k in came[name]))
    sessions.settings_file(tmp_path, sessions.camera_file(tmp_path, 64, 64))
    sessions.record(tmp_path, "one")
    lines = compare.image_numbers([("s1", str(tmp_path / "one" / "xeyes" / "1"), str(tmp_path / "storage" / "one" / "1"))])
    assert lines[1:] == [f"s1,{side},{n},{k},{side}-000{1 + k // 20}.ximg" for side in came for n, k in enumerate(came[side])]


# What comes out ------------------------------------------------------------------------------------------------------------


def test_the_whole_way_from_files_to_a_page(tmp_path):
    short = Pair(eyes=("left", "right"), length=20_000)
    for name, side in (("ours", trace(short.ours)), ("theirs", trace(short.theirs, "OpenIris"))):
        compare.write_table(side, tmp_path / f"{name}.csv")
    for n, one in enumerate(short.labels, 1):
        rows = "".join(f"{s},{e},{p.first},{p.last},{p.state}\n" for (s, e), spans in one.spans.items() for p in spans)
        (tmp_path / f"p{n}.csv").write_text(f"# labeler: {one.labeler}\n# saw_programs: no\nsession,eye,first,last,state\n{rows}")
    (tmp_path / "dots.csv").write_text("session,x_deg,y_deg,first,last\n" + "".join(
        f"{s},{d.x_deg},{d.y_deg},{d.first},{d.last}\n" for s, dots in short.dots.items() for d in dots))
    files = {n: str(tmp_path / f"{n}.csv") for n in ("ours", "theirs", "p1", "p2", "dots")}
    args = ["report", "--ours", files["ours"], "--theirs", files["theirs"], "--labels", files["p1"], files["p2"], "--dots", files["dots"], "--out", str(tmp_path / "out")]
    assert compare.main(args) == 1, "not a pass, and the shell can tell"
    about = json.loads((tmp_path / "out" / "compare.json").read_text(encoding="utf-8"))
    page = (tmp_path / "out" / "compare.html").read_text(encoding="utf-8")
    assert about["verdict"] == "not enough" and {one["file"] for one in about["inputs"]} == {"ours.csv", "theirs.csv", "p1.csv", "p2.csv", "dots.csv"}
    assert all(len(one["sha256"]) == 64 for one in about["inputs"]) and str(tmp_path) not in page + json.dumps(about)
    assert page.startswith('<!doctype html>\n<html lang="en">\n<head>\n<meta charset="utf-8">\n')
    assert compare.main([*args, "--set", "nonsense=3"]) == 2


@pytest.fixture(scope="module")
def pages(pair, whole, tmp_path_factory) -> dict[str, str]:
    """One where all is well, and one with every kind of trouble: where a file lies, by name."""
    bad = pair.with_ours(
        fine=lambda fine, key: fine * 1.02 + (PX @ [1.5 / 60 * (key[0] == "b"), 0]).astype(np.float32) * (np.arange(LENGTH) // VISIT % 9 == 6)[:, None],
        fine_usable=lambda good, key: spoil(good, np.arange(7, LENGTH, 20)), blink=lambda blink, key: spoil(blink, np.arange(0, LENGTH, 3000), True))
    out = {}
    for name, report in (("good", whole), ("bad", pair.report(bad)), ("little", pair.report(limits=Limits(), labels=pair.labels[:1], dots={}))):
        report.write(tmp_path_factory.mktemp(name))
        out[name] = (tmp_path_factory.getbasetemp() / f"{name}0" / "compare.html").as_uri()
    return out


@pytest.mark.parametrize("width", [1280, 1920])
@pytest.mark.parametrize("name, title", [("good", "Passed"), ("bad", "Not passed"), ("little", "Not enough to say")])
def test_the_page_is_whole_in_a_browser(browser, pages, name, title, width):  # noqa: F811
    page, asked = open_page(browser, pages[name], width)
    assert page.evaluate("document.querySelector('h1').textContent") == title and page.evaluate("document.characterSet") == "UTF-8"
    page.evaluate("document.querySelectorAll('details').forEach((d) => { d.open = true; })")
    page.evaluate("document.querySelectorAll('svg title').forEach((t) => t.remove())")  # what shows on pointing at a mark, and is never laid out
    assert page.evaluate(FAULTS) == []
    assert [url for url in asked if not url.startswith("data:")] == [pages[name]], "one file that needs no other"
    assert page.evaluate("document.documentElement.scrollWidth <= document.documentElement.clientWidth")
    assert page.evaluate("document.fonts.check('700 54px Newsreader') && document.fonts.check('600 16px Plex')") and page.evaluate(MAGENTA) == 1
    page.close()


def test_the_page_has_only_the_labs_colors_and_says_when_the_limits_were_others(pair):
    source = Path(comparepage.__file__).read_text(encoding="utf-8")
    assert set(re.findall(r"#[0-9A-Fa-f]{6}\b", source)) <= {"#030711", "#C9187B", "#12A5A1", "#0A6E6B", "#FAF8F3", "#16202E", "#55606F", "#8894A6", "#67B2EA", "#6F809A"}
    assert not re.search(r"opacity|rgba?\(|: navy\b", source)
    both = trace({(s, e): t for (s, _), t in pair.ours.items() for e in ("left", "right")}), trace({(s, e): t for (s, _), t in pair.theirs.items() for e in ("left", "right")}, "OpenIris")
    report = pair.report(both[0], theirs=both[1], labels=[replace(one, spans={(s, e): v for (s, _), v in one.spans.items() for e in ("left", "right")}) for one in pair.labels])
    assert report.about["verdict"] == "pass" and "<h1>Passed, by other limits</h1>" in report.page() and "This decides nothing" in report.page()
    assert all(field.name in report.page() for field in fields(Limits))


def test_the_contract_says_what_the_program_takes():
    text = (Path(__file__).parents[1] / "docs" / "contracts" / "comparing.md").read_text(encoding="utf-8")
    assert f"\n{','.join(compare.COLUMNS)}\n" in text and "session,eye,first,last,state" in text and "session,x_deg,y_deg,first,last" in text and "session,eye,place,image,file" in text
    assert all(f"| `{state}` |" in text for state in compare.STATES[1:])
    example = text.split("# program: OpenIris <its version>")[1].split("```")[0].splitlines()
    assert [line.split(":")[0] for line in example[1:4]] == ["# rate_hz", "# filter", "# usable"]
