"""What a console can ask of `xgaze-track`, and what it can never make it do (`docs/contracts/control.md`)."""

from __future__ import annotations

import json
import math
import os
import random
import re
from itertools import pairwise
from pathlib import Path

import msgpack
import pytest
import zmq
import make_golden_control
from consoles import WHO, Console, Hand, videos, wait_for

from wl_xgaze import files
from wl_xgaze.live import Mark

LEVELS = [0, 2, 3, 4, 6, 8, 10, 12, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70]
COMMANDS = ["facts", "open", "close", "speed", "lamp", "video", "suggest", "accept", "set", "automatic", "apply", "check", "move", "state", "restart", "warn"]


@pytest.fixture(scope="module")
def folder(tmp_path_factory):
    folder = tmp_path_factory.mktemp("control")
    videos(folder)
    return folder


@pytest.fixture(scope="module")
def running(folder):
    """A program for the tests that leave it as they found it."""
    with Console(folder, "--lamp", "simulated") as console:
        yield console


# ------------------------------------------------------------------------------------- requests and answers


def test_the_console_learns_what_there_is(running):
    facts = running.do("facts")
    assert facts["commands"] == COMMANDS
    assert facts["speeds_hz"] == [500, 1000]
    assert facts["lamp"] == {"levels_w_m2": LEVELS, "first_w_m2": 2, "absent": ""}
    assert facts["motors"]["absent"] == "no motors"
    assert len(facts["settings"]) == 29
    for one in facts["settings"]:
        usual = one["usual"] if isinstance(one["usual"], list) else [one["usual"]]
        assert len(usual) == one["numbers"] and all(one["low"] <= value <= one["high"] for value in usual)
        assert one["label"] and one["means"].endswith((".", ",")) and one["step"] > 0
    [band] = facts["warn"]
    assert (band["setting"], band["usual"], band["low"], band["high"], band["numbers"], band["whole"]) == ("lamp_dim_band", 0.05, 0, 0.2, 1, False)
    assert band["label"] and band["means"].endswith(".") and band["step"] > 0
    state = running.state()
    assert state["running"] == "running" and state["rate_hz"] == 500 and state["settings"]["number"] == 14
    assert state["warn"] == {"lamp_dim_band": 0.05}
    assert state["settings"]["left"] == state["settings"]["right"] and len(state["settings"]["left"]) == 29
    assert state["clock"]["trusted"] is False and any("clock is not asked for" in w for w in state["warnings"])
    assert state["recording"] is None


@pytest.mark.parametrize("request_, says", [
    (b"", "not one whole msgpack value"),
    (b"hello", "not one whole msgpack value"),
    (msgpack.packb({"v": 1, "id": 1, "do": "facts"})[:-2], "not one whole msgpack value"),
    (msgpack.packb({"v": 1, "id": 1, "do": "facts"}) * 2, "not one whole msgpack value"),
    (b"\x91" * 60_000, "not one whole msgpack value"),
    (b"\xdd\xff\xff\xff\xff", "not one whole msgpack value"),
    (msgpack.packb({"v": 1, "id": 1, "do": "facts", "x": msgpack.Timestamp(1, 1)}), "not one whole msgpack value"),
    (msgpack.packb([1, 2]), "not a map with text for its names"),
    (msgpack.packb({1: 2}), "not a map with text for its names"),
    (msgpack.packb("facts"), "not a map with text for its names"),
    (msgpack.packb({"id": 1, "do": "facts"}), "v is not 1"),
    (msgpack.packb({"v": 2, "id": 1, "do": "facts"}), "v is not 1"),
    (msgpack.packb({"v": 1.0, "id": 1, "do": "facts"}), "v is not 1"),
    (msgpack.packb({"v": True, "id": 1, "do": "facts"}), "v is not 1"),
    (msgpack.packb({"v": 1, "do": "facts"}), "id is not a whole number"),
    (msgpack.packb({"v": 1, "id": "one", "do": "facts"}), "id is not a whole number"),
    (msgpack.packb({"v": 1, "id": 1}), "do is not text"),
    (msgpack.packb({"v": 1, "id": 1, "do": ["facts"]}), "do is not text"),
    (msgpack.packb({"v": 1, "id": 1, "do": "reboot"}), 'no command is called "reboot"'),
    (msgpack.packb({"v": 1, "id": 1, "do": "Facts"}), 'no command is called "Facts"'),
    (msgpack.packb({"v": 1, "id": 1, "do": "\x00\x1b\xff"}), 'no command is called "????"'),
    (msgpack.packb({"v": 1, "id": 1, "do": "a" * 60_000}), "..."),
    (msgpack.packb({"v": 1, "id": 1, "do": b"facts".decode(), "x": "a" * 70_000}), "longer than 65536 bytes"),
    (b"\x83\xa1v\x01\xa2id\x01\xa2do\xa2\xff\xfe", 'no command is called "??"'),
    (msgpack.packb({"v": 1, "id": 1, "do": "facts", "please": 1}), 'unknown: "please"'),
])
def test_an_unknown_or_bad_request_gets_a_reason_never_silence(running, request_, says):
    answer = msgpack.unpackb(running.raw(request_))
    assert set(answer) == {"v", "id", "ok", "why"} and answer["ok"] is False and answer["v"] == 1
    assert says in answer["why"] and len(answer["why"]) < 200
    assert running.state()["running"] == "running"


WRONG = [None, True, False, 0, -1, 1 << 63, -(1 << 63), (1 << 64) - 1, 0.5, math.nan, math.inf, "", "left", "\x00", "é" * 100, b"\xff",
         [], [1] * 50, {}, {"a": {"b": [1]}}]


def test_wrong_values_are_refused_and_change_nothing(running):
    """Every field of every command, with every kind of wrong value in it. The right ones would do something."""
    right = {
        "open": {"who": WHO, "session": "s", "animal": "a", "folder": "/not/there/xeyes", "under": "s", "video": "full", "viewing": "both"},
        "close": {"who": WHO, "over": True}, "speed": {"who": WHO, "rate_hz": 500}, "lamp": {"who": WHO, "level_w_m2": 40},
        "video": {"who": WHO, "video": "condensed"}, "accept": {"who": WHO, "suggestion": 1},
        "set": {"who": WHO, "eye": "left", "settings": {"shrink": 4}}, "automatic": {"who": WHO, "on": False}, "apply": {"pulse": 1},
        "check": {"what": "model eye", "again": False, "seconds": 1}, "move": {"who": WHO, "slide": "sideways", "um": 1, "person_at_rig": True},
        "suggest": {"seconds": 1, "again": False}, "facts": {}, "state": {}, "restart": {"who": WHO},
        "warn": {"who": WHO, "lamp_dim_band": 0},  # a whole 0, so that every number of another kind is one of the wrong ones
    }
    assert set(right) == set(COMMANDS)
    before = running.state()
    optional = {("open", "under"), ("open", "video"), ("open", "viewing"), ("close", "over"), ("apply", "pulse"), ("check", "again"), ("check", "seconds"), ("suggest", "seconds"), ("suggest", "again")}
    tried = 0
    for command, values in right.items():
        for name in values:
            for wrong in WRONG:
                if type(wrong) is type(values[name]) and not (isinstance(wrong, str) and (wrong == "" or "\x00" in wrong)):
                    continue  # of the right kind: what it comes to is for the other tests
                if wrong is None and (command, name) in optional:
                    continue
                if name == "person_at_rig" and wrong is None:
                    assert "person at the rig" in running.no(command, **{**values, name: wrong})
                    continue
                why = running.no(command, **{**values, name: wrong})
                assert name in why or (command, name) == ("set", "settings"), (command, name, wrong, why)
                tried += 1
        running.no(command, **values, **{"more\n": 1})
    after = running.state()
    for same in ("settings", "waiting", "automatic", "recording", "lamp_w_m2", "rate_hz", "run", "warn"):
        assert after[same] == before[same], same
    assert tried > 300


def test_a_thousand_at_once_are_all_answered(running):
    requests = [msgpack.packb({"v": 1, "id": k, "do": "state" if k % 2 else "lamp", "who": "x"}) for k in range(1000)]
    for request in requests:
        running.socket.send(request)
    ids = [msgpack.unpackb(running.reply())["id"] for _ in requests]
    assert ids == list(range(1000))


def test_noise_is_answered_and_the_program_goes_on(running):
    """Good requests with bytes turned, cut or doubled, and plain noise."""
    rng = random.Random(5)
    good = [msgpack.packb({"v": 1, "id": 1, "do": "set", "who": WHO, "eye": "both", "settings": {"p4_model": [0.1] * 6, "shrink": 99}}),
            msgpack.packb({"v": 1, "id": 1, "do": "lamp", "who": WHO, "level_w_m2": 999})]
    for k in range(3000):
        data = bytearray(rng.choice(good) if k % 4 else rng.randbytes(rng.randrange(60)))
        for _ in range(rng.randrange(4)):
            if data:
                data[rng.randrange(len(data))] = rng.randrange(256)
        if k % 5 == 0:
            data = data[: rng.randrange(len(data) + 1)]
        answer = msgpack.unpackb(running.raw(bytes(data)))
        assert set(answer) >= {"v", "id", "ok", "why"}
        if b"lamp" in data and answer["ok"] and "level_w_m2" in answer:
            assert answer["level_w_m2"] in LEVELS
    assert running.state()["running"] == "running"


def test_odd_senders_do_not_stop_it(running):
    """One that goes away without its answer, one that never reads, one that sends many parts, and another kind of socket."""
    ask = msgpack.packb({"v": 1, "id": 7, "do": "state"})
    for _ in range(20):
        gone = running.context.socket(zmq.DEALER)
        gone.connect(running.address)
        gone.send(ask)
        gone.close(linger=100)
    silent = running.context.socket(zmq.DEALER)
    silent.linger = 0
    silent.connect(running.address)
    for _ in range(500):
        silent.send(ask)
    many = running.context.socket(zmq.DEALER)
    many.linger = 0
    many.connect(running.address)
    many.send_multipart([b"x"] * 50)
    assert many.poll(30_000)
    assert msgpack.unpackb(many.recv_multipart()[-1])["ok"] is False
    plain = running.context.socket(zmq.REQ)  # the simplest client there is
    plain.linger = 0
    plain.connect(running.address)
    plain.send(ask)
    assert plain.poll(30_000) and msgpack.unpackb(plain.recv())["id"] == 7
    assert running.state()["running"] == "running"


# ------------------------------------------------------------------------------------- the lamp and the motors


def test_a_lamp_level_above_the_cap_does_not_exist(running):
    assert max(running.do("facts")["lamp"]["levels_w_m2"]) == 70
    running.do("lamp", who=WHO, level_w_m2=40)
    for level in [*range(-5, 200), 1 << 8 | 40, 1 << 16 | 40, 1 << 32 | 40, (1 << 63) - 1]:
        if level in LEVELS:
            continue
        assert "not one of the lamp's levels: 0, 2, 3, 4, 6" in running.no("lamp", who=WHO, level_w_m2=level)
    for level in (40.0, 69.9, 1e9, "40", [40], True):
        assert "whole number" in running.no("lamp", who=WHO, level_w_m2=level)
    for other in ({"levels_w_m2": [200]}, {"cap": 200}, {"percent": 100}):
        assert "unknown" in running.no("lamp", who=WHO, level_w_m2=40, **other)
    assert "no setting is called" in running.no("set", who=WHO, eye="both", settings={"lamp_w_m2": 70})
    assert running.state()["lamp_w_m2"] == 40
    for level in LEVELS:
        assert running.do("lamp", who=WHO, level_w_m2=level)["level_w_m2"] == level == running.state()["lamp_w_m2"]


def test_without_a_lamp_or_motors_there_is_nothing_to_ask(folder):
    with Console(folder) as console:
        assert console.do("facts")["lamp"]["absent"] == "no lamp"
        assert console.state()["lamp_w_m2"] is None
        assert console.no("lamp", who=WHO, level_w_m2=0) == "no lamp"
        assert "not one of" in console.no("lamp", who=WHO, level_w_m2=100)
        move = {"who": WHO, "slide": "sideways", "um": 100}
        assert "person at the rig" in console.no("move", **move)
        assert "person at the rig" in console.no("move", **move, person_at_rig=False)
        assert console.no("move", **move, person_at_rig=True) == "no motors"
        assert "5000 um" in console.no("move", **{**move, "um": 1 << 40}, person_at_rig=True)
        assert "no slide is called" in console.no("move", **{**move, "slide": "upwards"}, person_at_rig=True)
        console.opened("moves")
        assert "recorded" in console.no("move", **move, person_at_rig=True)
        console.closed()


def test_the_lamps_warning_band_changes_when_it_ends_and_nothing_of_the_lamp(folder):
    """XY-072, welfare item 2, the lamp's warning only: `warn` is taken at once, in a session too, and recorded there with who asked. It
    changes no setting of the samples and nothing of the lamp, and it is refused outside its limits, or where the warning could not end."""
    with Console(folder, "--lamp", "simulated") as console:
        console.do("lamp", who=WHO, level_w_m2=40)
        before = console.state()
        for band, says in [(0.25, "lamp_dim_band (Lamp warning: dead band) is 0 to 0.2, not 0.25"), (-0.01, "is 0 to 0.2, not -0.01"),
                           (math.nan, "lamp_dim_band is not a finite number"), ("0.1", "lamp_dim_band is not a number")]:
            assert says in console.no("warn", who=WHO, lamp_dim_band=band)
        assert "automatic" in console.no("warn", who="automatic", lamp_dim_band=0.1)
        assert console.do("warn", who=WHO, lamp_dim_band=0.1)["lamp_dim_band"] == 0.1
        after = console.state()
        assert after["warn"] == {"lamp_dim_band": 0.1}
        assert (after["lamp_w_m2"], after["settings"], after["waiting"]) == (40, before["settings"], before["waiting"]), "nothing else changed"
        console.opened("band")
        assert console.do("warn", who="b", lamp_dim_band=0)["lamp_dim_band"] == 0
        console.do("warn", who="b", lamp_dim_band=0)  # the same again: nothing to record
        assert console.do("warn", who=WHO, lamp_dim_band=0.05)["lamp_dim_band"] == 0.05
        assert console.state()["lamp_w_m2"] == 40
        console.closed()
    events = [e for e in files.open(folder / "band" / "xeyes" / "1").events if e["event"] == "lamp_dim_band"]
    assert [(e["value"], e["who"]) for e in events] == [(0, "b"), (0.05, WHO)]
    with Console(folder, settings="lamp_dim_part = 0.9\n") as console:
        assert console.state()["warn"] == {"lamp_dim_band": 0.05}
        assert "more than all of it" in console.no("warn", who=WHO, lamp_dim_band=0.2)
        assert console.do("warn", who=WHO, lamp_dim_band=0.1)["lamp_dim_band"] == 0.1
    with Console(folder, settings="lamp_dim_part = 0.97\n") as console:  # the usual band would keep the warning: narrowed, and said
        state = console.state()
        assert state["warn"]["lamp_dim_band"] == pytest.approx(0.03, abs=1e-12)
        assert any("lamp_dim_part 0.97 and lamp_dim_band 0.05, more than all of it together" in w for w in state["warnings"]), state["warnings"]


# ------------------------------------------------------------------------------------- settings


def test_a_setting_outside_its_limits_is_refused_and_named(running):
    for settings, says in [
        ({"p4_min_snr": 4.9}, "p4_min_snr (Dimmest fine reflection) is 5 to 40 x noise, not 4.9"),
        ({"p4_min_snr": 41}, "p4_min_snr"), ({"shrink": 4.5}, "shrink (Shrink before looking) is a whole number"),
        ({"p4_model": [0.1] * 5}, "p4_model takes 6 numbers, not 5"), ({"p4_search_mm": [0.3, 0.3]}, "p4_search_mm takes 1 number, not 2"),
        ({"pupil_mm": [8, 2]}, "these settings do not go together in the left eye"), ({"size": 1}, 'no setting is called "size"'),
        ({"p4_min_snr": 9, "shrink": 1 << 60}, "shrink"), ({"p4_search_mm": math.nan}, "p4_search_mm"),
    ]:
        assert says in running.no("set", who=WHO, eye="both", settings=settings)
        assert running.state()["waiting"] == [], "all of them, or none"


def test_session_default_is_condensed(folder):
    """Real sessions record condensed video; full is for short bursts, chosen on the console (PI, 2026-12-13). An `open` that says nothing
    of video gets condensed, and so does a `xgaze-track` that is not told."""
    with Hand(folder) as hand, Console(folder, rate_hz=1000, clock="stepped", **hand.sources) as console:
        hand.connect()
        hand.to(100)
        console.opened("by-default")
        assert console.state()["recording"]["video"] == "condensed"
        console.do("close", who=WHO)
        hand.to(110)
        assert wait_for(lambda: console.state()["last_recording"])["video"] == "condensed"
        console.opened("by-asking", video="full")
        assert console.state()["recording"]["video"] == "full"
        console.do("close", who=WHO)
        hand.to(120)
        wait_for(lambda: console.state()["recording"] is None)


def test_a_setting_waits_for_the_trial_boundary(folder):
    """Set at pulse 500, and applied at 900, while the images go on."""
    with Hand(folder) as hand, Console(folder, rate_hz=1000, clock="stepped", **hand.sources) as console:
        hand.connect()
        hand.to(300)
        console.opened("boundary", video="condensed")
        hand.to(500)
        answer = console.do("set", who=WHO, eye="left", settings={"p4_min_snr": 40, "p4_edge_mm": 0.2})
        assert [(w["setting"], w["eye"], w["was"], w["is"], w["who"]) for w in answer["waiting"]] == [
            ("p4_edge_mm", "left", 0.15, 0.2, WHO), ("p4_min_snr", "left", 8, 40, WHO)]
        hand.to(700)
        assert console.state()["settings"]["number"] == 14, "not in the middle of a trial"
        applied = console.do("apply", pulse=900)
        assert applied["from"] == 901 and applied["number"] == 15 and len(applied["changed"]) == 2
        hand.to(1000)
        state = console.state()
        assert state["settings"]["number"] == 15 and state["settings"]["left"]["p4_min_snr"] == 40
        assert state["settings"]["right"]["p4_min_snr"] == 8
        console.do("close", who=WHO)
        hand.to(1010)
        wait_for(lambda: console.state()["last_recording"])
        messages = console.messages()
    by_pulse = {m.samples[0].pulse: m for m in messages}
    assert all(by_pulse[k].settings == 14 for k in range(1, 901)) and all(by_pulse[k].settings == 15 for k in range(901, 1011))
    confidence = {k: by_pulse[k].samples[0].left.fine_confidence for k in (900, 901)}
    assert confidence[900] > 0.7 > 0.3 > confidence[901], "the numbers were made with the settings the sample names"

    session = files.open(folder / "boundary" / "xeyes" / "1", folder / "storage", session="boundary")
    assert session.about["session"] == "boundary" and session.about["animal"] == "simulated"
    rows = session.rows
    assert set(rows.settings[(rows.pulse <= 900) & (rows.sent == 1)]) == {14} and set(rows.settings[rows.pulse > 900]) == {15}
    changes = session.settings
    assert [(c["setting"], c["was"], c["is"], c["who"], c["pulse"], c["number"], c["eye"]) for c in changes] == [
        ("p4_edge_mm", 0.15, 0.2, WHO, 901, 15, "left"), ("p4_min_snr", 8, 40, WHO, 901, 15, "left")]
    assert all(c["lab_ns"] > 0 for c in changes)


def test_one_change_at_a_time_and_none_too_far_ahead(folder):
    with Hand(folder) as hand, Console(folder, rate_hz=1000, clock="stepped", **hand.sources) as console:
        hand.connect()
        hand.to(100)
        assert console.do("apply") == {"v": 1, "id": 1, "ok": True, "why": "", "changed": [], "number": 14, "from": None}
        console.do("set", who=WHO, eye="both", settings={"p4_min_snr": 9})
        assert "more than 10 s away" in console.no("apply", pulse=20_000)
        assert console.do("apply", pulse=110)["from"] == 111
        console.do("set", who=WHO, eye="both", settings={"p4_min_snr": 10})
        assert "still waits for its pulse" in console.no("apply")
        (folder / "x").mkdir()
        assert "waits for its pulse" in console.no("open", who=WHO, session="x", animal="a", folder=str(folder / "x" / "xeyes"))
        hand.to(112)
        assert console.do("apply", pulse=50)["from"] == 113, "that one has gone by: from the next image on"
        # What is set back to what it is now waits no more.
        console.do("set", who=WHO, eye="left", settings={"shrink": 5})
        assert console.do("set", who="b", eye="left", settings={"shrink": 4})["waiting"] == []


# ------------------------------------------------------------------------------------- suggestions


#: The settings look for P4 half a millimeter from where it is.
ELSEWHERE = "p4_model = [0.0, -0.4, 0.0, 0.5, 0.0, -0.4]\n"


def lost(console: Console) -> float:
    return console.state()["eyes"]["left"]["precise_lost_percent"] or 0


def test_a_suggestion_is_taken_up_by_a_person_and_by_nobody_else(folder):
    with Console(folder, settings=ELSEWHERE) as console:
        assert "nothing has been suggested" in console.no("accept", who=WHO, suggestion=1)
        wait_for(lambda: lost(console) > 90)
        said = console.ready(seconds=4)["suggestion"]  # 100 images on a quick machine, and 20 are enough
        left = {one["setting"]: one for one in said["left"]["settings"]}
        assert "p4_model" in left and left["p4_model"]["was"] == [0, -0.4, 0, 0.5, 0, -0.4]
        assert said["left"]["good_percent_now"] == 0 and said["left"]["good_percent_then"] >= 98
        assert "looked for" in left["p4_model"]["why"]
        # Suggested is not accepted, whatever trial ends.
        assert console.do("apply")["changed"] == [] and console.state()["waiting"] == []
        assert "not the newest" in console.no("accept", who=WHO, suggestion=said["id"] + 1)
        assert "who is a person" in console.no("accept", who="automatic", suggestion=said["id"])
        assert len(console.do("accept", who=WHO, suggestion=said["id"])["waiting"]) == len(left) + len(said["right"]["settings"])
        console.do("apply")
        console.messages()
        # On a busy machine an image may come too late to be measured, or not be measured at all. The first one measured after 10 ms or more
        # without waits for the next to agree (weakness A8), as the first with the new settings does. All others are good.
        seen, marks = [], []

        def enough():
            seen.extend((m.samples[0].pulse, m.samples[0].left.fine_mark) for m in console.messages() if m.settings == 15)
            marks[:] = [(pulse, mark) for pulse, mark in seen if mark not in (Mark.LATE, Mark.NO_IMAGE)]
            return sum(mark is Mark.GOOD for _, mark in marks) >= 20

        wait_for(enough)
        gaps_ms = [math.inf] + [2 * (now - was) for (was, _), (now, _) in pairwise(marks)]
        assert [(gap, mark) for gap, (_, mark) in zip(gaps_ms, marks, strict=True)
                if mark is not Mark.GOOD and not (mark is Mark.NOT_BELIEVABLE and gap >= 10)] == []


def test_automatic_acts_only_at_a_boundary(folder):
    with Console(folder, settings=ELSEWHERE) as console:
        console.opened("automatic")
        console.do("automatic", who=WHO, on=True)
        wait_for(lambda: console.state()["look"]["stage"] == "ready")
        state = console.state()
        assert state["automatic"] is True and state["settings"]["number"] == 14 and state["waiting"] == []
        applied = console.do("apply")
        assert applied["number"] == 15 and {c["who"] for c in applied["changed"]} == {"automatic"}
        assert console.do("apply")["changed"] == [], "once"
        console.closed()
    session = files.open(folder / "automatic" / "xeyes" / "1")
    assert {c["who"] for c in session.settings} == {"automatic"} and all(c["pulse"] == applied["from"] for c in session.settings)
    switched = [e for e in session.events if e["event"] == "automatic"]
    assert [(e["who"], e["value"]) for e in switched] == [(WHO, 1)]


def test_a_change_that_loses_more_offers_the_way_back(folder):
    with Console(folder, "--lost-over", "5", clock="stepped") as console:  # in step, so that no slow machine loses some
        console.opened("worse")
        console.do("set", who=WHO, eye="left", settings={"p4_min_snr": 40, "p4_widest_mm": 0.03})
        console.do("apply")
        console.do("suggest", again=True, seconds=1)
        console.do("automatic", who=WHO, on=True)
        wait_for(lambda: console.state()["look"]["stage"] == "ready")  # to be taken up at the next boundary, but the offer takes its place
        state = wait_for(lambda: (s := console.state())["look"]["back"] and s)
        assert any("left eye loses 100% of its samples" in w and "offered" in w for w in state["warnings"])
        # A recording opened while the console shows the offer has it from its start: every warning shown is recorded (PI, 2026-12-13).
        console.closed()
        console.opened("worse_later")
        # Going back is for a person too, even with automatic on.
        assert console.do("apply")["changed"] == []
        offer = console.do("suggest")["suggestion"]
        assert offer["back"] and {(s["setting"], s["is"]) for s in offer["left"]["settings"]} == {("p4_min_snr", 8), ("p4_widest_mm", 0.06)}
        console.do("automatic", who=WHO, on=False)
        console.do("accept", who=WHO, suggestion=offer["id"])
        console.do("apply")
        assert console.state()["settings"]["left"]["p4_min_snr"] == 8
        console.closed()
    for name in ("worse", "worse_later"):
        assert "worse_since_change" in {e["event"] for e in files.open(folder / name / "xeyes" / "1").events}, name


def test_the_daily_check_gives_the_eyes_numbers(folder):
    with Console(folder, clock="stepped") as console:  # in step, so that no slow machine loses some
        said = console.ready("check", what="animal", seconds=2)
        assert "no motor turns a model eye" in console.no("check", what="model eye")
    for eye in ("left", "right"):
        assert said[eye]["p4_snr"] == pytest.approx(45, rel=0.25) and said[eye]["pupil_mm"] == pytest.approx(5, abs=0.15)
        assert said[eye]["noise_dn"] > 0 and said[eye]["precise_lost_percent"] < 50 and said[eye]["p4_width_um"] == pytest.approx(33, abs=6)


def test_the_room_on_the_drive_is_told(running):
    """The real drive's, whatever it has: its steps, and one that stands still, are tests/cpp/sessions_test.cpp's."""
    there = wait_for(lambda: None not in (s := running.state()["storage"]).values() and s)
    assert there["free_gb"] > 0 and there["step"] == "enough" and there["waiting_for_nas"] >= 0, "none is given up with these settings"
    assert 0 <= there["hours_left"]["full"] < there["hours_left"]["condensed"] + 1
    said = running.do("check", what="storage", hours=0.5)
    # `hours_left` is said to 0.01 h and `fits` is judged before that: a drive with room for 0.497 h says 0.5 and does not fit (a
    # container's did). Within the rounding either answer is right.
    full = said["hours_left"]["full"]
    assert said["stage"] == "ready" and (said["fits"]["full"] == (full >= 0.5) or abs(full - 0.5) <= 0.005), said
    # Sessions keep condensed video, so full video that does not fit is no warning: only video that fits neither way is. A drive
    # with room for less than half an hour of full video showed it (a CI machine's, or a container's).
    assert (said["warnings"] == []) == (said["fits"]["full"] or said["fits"]["condensed"]), said
    assert "hours is missing" in running.no("check", what="storage")
    assert "unknown" in running.no("check", what="storage", hours=1, seconds=2)


# ------------------------------------------------------------------------------------- sessions


def test_a_session_is_opened_and_closed_by_the_console(folder):
    with Console(folder, "--lamp", "simulated") as console:
        session = str(folder / "session" / "xeyes")
        good = {"who": WHO, "session": "2026-12-12-a1", "animal": "a1", "folder": session}
        assert "the session's id" in console.no("open", **{k: v for k, v in good.items() if k != "session"})
        assert "own folder is not there" in console.no("open", **good)
        (folder / "session").mkdir()
        assert "disk's root" in console.no("open", **{**good, "folder": "session/xeyes"})
        for bad in ("../out", "/abs", "a/../../b"):
            console.no("open", **good, under=bad)
        assert not (folder / "session" / "xeyes").exists(), "a refused one leaves nothing behind"
        console.do("lamp", who=WHO, level_w_m2=20)
        opened = console.do("open", **good)
        assert opened["recording"] == 1 and opened["from"] > 0
        assert "open already" in console.no("open", **good)
        assert "between sessions" in console.no("lamp", who=WHO, level_w_m2=10)
        assert "between sessions" in console.no("speed", who=WHO, rate_hz=1000)
        assert console.do("video", who="b", video="condensed")["video"] == "condensed"
        assert "does not become full again" in console.no("video", who="b", video="full")
        wait_for(lambda: console.state()["recording"]["rows"] > 100)
        last = console.closed()
        assert last["whole"] and last["could_not_write"] == 0 and last["session"] == "2026-12-12-a1"
        assert "no session is open" in console.no("close", who=WHO)
        again = console.do("open", **good)
        assert again["recording"] == 2 and console.state()["recording"]["recording"] == 2, "the next of the same session"
        assert console.closed()["recording"] == 2
        assert "are of session 2026-12-12-a1" in console.no("open", **good | {"session": "another"})
        console.opened("another")
        console.closed()
    both = files.whole(session, folder / "storage", session="2026-12-12-a1")
    assert both.check() == [] and [gap.closed for gap in both.gaps] == [True]
    made = both.recordings[0]
    assert made.rows.pulse[0] == opened["from"] and made.rows.size > 100
    events = {e["event"]: e for e in made.events}
    assert events["lamp_level"]["value"] == 20 and events["opened_by"]["who"] == events["closed_by"]["who"] == WHO
    with pytest.raises(files.FormatError, match="2026-12-12-a1"):
        files.recordings(session, session="another")


def test_each_recording_tells_of_the_drive_anew(folder):
    """Three in one program's life, on a drive that never has room enough for full video: each gives it up once, and says so."""
    with Console(folder, settings="space_condense_minutes = 1e6\nspace_patches_hours = 0\nspace_rows_hours = 0\n") as console:
        for name in ("full-1", "full-2", "full-3"):
            console.opened(name, video="full")
            wait_for(lambda: console.state()["recording"]["video"] == "condensed")
            assert "does not become full again" in console.no("video", who=WHO, video="full")
            wait_for(lambda: console.state()["recording"]["rows"] > 1000)  # two seconds: this program says it once a second
            last = console.closed()
            assert last["whole"] and last["video"] == "condensed"
            events = [e for e in files.open(folder / name / "xeyes" / "1", folder / "storage", session=name).events if e["event"] in ("space_low", "condensed")]
            assert events == last["given_up"]
            assert [(e["who"], e["why"]) for e in events] == [("automatic", "room for less than 1 h more of this"), ("automatic", "room for less than 1e+06 minutes more of full video")]
    assert sum("only condensed video is kept" in line for line in console.said) == 3


def test_without_a_storage_nothing_is_recorded(folder):
    with Console(folder, storage=False) as console:
        (folder / "nowhere").mkdir()
        assert "not told where video goes" in console.no(
            "open", who=WHO, session="n", animal="a", folder=str(folder / "nowhere" / "xeyes"))
        assert os.listdir(folder / "nowhere") == []


def test_the_speed_changes_between_sessions(folder):
    with Console(folder) as console:
        wait_for(lambda: console.state()["newest_pulse"] > 100)
        before = console.state()["run"]
        assert "500 or 1000" in console.no("speed", who=WHO, rate_hz=750)
        assert console.do("speed", who=WHO, rate_hz=1000)["rate_hz"] == 1000
        state = wait_for(lambda: (s := console.state())["newest_pulse"] > 100 and s)
        assert state["rate_hz"] == 1000 and state["run"] != before and state["settings"]["number"] == 14
        assert console.messages()[-1].rate_hz == 1000
    with Console(folder, kind="file") as console:
        assert "its own speed" in console.no("speed", who=WHO, rate_hz=1000)
        assert console.state()["rate_hz"] == 500


# ------------------------------------------------------------------------------------- pictures


def test_the_pictures_show_what_was_found(running):
    reader = running.pictures("left/small", "right/full")
    got = {}
    while len(got) < 2:
        assert reader.poll(30_000)
        topic, body = reader.recv_multipart()
        got[topic.decode()] = msgpack.unpackb(body)
    small, full = got["left/small"], got["right/full"]
    assert (small["width"], small["height"], len(small["pixels"])) == (105, 90, 105 * 90)
    assert (full["width"], full["height"], len(full["pixels"])) == (420, 360, 420 * 360)
    assert small["found"]["pupil"][0] == pytest.approx(209.5, abs=1) and full["found"]["pupil"][0] < 204
    assert small["fine_mark"] == small["coarse_mark"] == 0


def test_a_reader_that_stops_costs_no_sample(folder):
    """The whole program, with a reader of full pictures that reads one and no more: every pulse still has its sample. In step, so
    that a busy machine costs none either, and a path that waited for the reader would stand still."""
    with Console(folder, clock="stepped") as console:
        reader = console.pictures("left/full", "right/full", limit=1)
        assert reader.poll(30_000)
        first = console.state()
        reader.recv_multipart()
        # Long enough for the sanitizers' build on a slow machine (it missed 30 s once in a container); a path standing still never gets there.
        wait_for(lambda: console.state()["newest_pulse"] > first["newest_pulse"] + 2500, seconds=120)
        last = console.state()
        assert last["pulses_without_sample"] == first["pulses_without_sample"] == 0


# ------------------------------------------------------------------------------------- the golden pairs


GOLDEN = Path(__file__).parent / "golden" / "control-v1"


def shape(value):
    """What kind of thing it is, through and through. A null may stand for any; a whole number for one with a fraction."""
    if isinstance(value, dict):
        return {name: shape(one) for name, one in value.items()}
    if isinstance(value, list):
        return [shape(value[0])] if value else []
    return "number" if type(value) in (int, float) else type(value).__name__


def fits(one, other) -> bool:
    """Whether `other`, of today, has all that `one`, a golden, has. It may have more: a name may be added without a new version."""
    if "NoneType" in (one, other) or one == [] or other == []:
        return True
    if isinstance(one, dict) and isinstance(other, dict):
        return one.keys() <= other.keys() and all(fits(one[k], other[k]) for k in one)
    if isinstance(one, list) and isinstance(other, list):
        return fits(one[0], other[0])
    return one == other


def test_every_command_has_a_golden_pair(tmp_path):
    """And a program of today answers each request in the same shape, in the order they were made in."""
    pairs = make_golden_control.read(GOLDEN)
    assert {msgpack.unpackb(request)["do"] for _, request, _ in pairs} >= set(COMMANDS)
    for command in COMMANDS:
        answers = [msgpack.unpackb(reply)["ok"] for _, request, reply in pairs if msgpack.unpackb(request)["do"] == command]
        assert True in answers or command == "move", f"{command} is never answered with a yes"
    by_name = {name: msgpack.unpackb(reply) for name, _, reply in pairs}
    made = {name: msgpack.unpackb(reply) for name, _, reply in make_golden_control.run(tmp_path, [(n, r) for n, r, _ in pairs])}
    for name, golden in by_name.items():
        assert fits(shape(golden), shape(made[name])), name
        if not golden["ok"]:
            assert made[name]["why"] == golden["why"], name
    readable = json.loads((GOLDEN / "pairs.json").read_text(encoding="utf-8"))
    assert [(one["name"], one["reply"]) for one in readable] == list(by_name.items())


def test_the_contract_names_every_command_and_word(running):
    text = (Path(__file__).parent.parent / "docs" / "contracts" / "control.md").read_text(encoding="utf-8")
    table = text.split("## The commands")[1].split("###")[0]
    assert sorted(re.findall(r"^\| `(\w+)` \|", table, re.M)) == sorted(["do", *COMMANDS])
    said = text.split("## `state`")[1].split("## The pictures")[0]
    for name, value in running.state().items():
        if name not in ("v", "id", "ok", "why"):
            assert f"`{name}`" in said or f"`{name}." in said, name
        for inner in value if isinstance(value, dict) and name not in ("eyes", "settings") else ():
            assert f"`{inner}`" in text, f"{name}.{inner}"
    for inner in running.state()["eyes"]["left"]:
        assert f"`{inner}`" in said, inner
    reader = running.pictures("left/small")
    assert reader.poll(30_000)
    picture = msgpack.unpackb(reader.recv_multipart()[1])
    for name in (*picture, *picture["found"]):
        assert f"`{name}`" in text.split("## The pictures")[1], name
