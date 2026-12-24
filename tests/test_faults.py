"""What happens when something fails, each on the running program, with `xgaze-run` in front of it (`docs/contracts/faults.md`).

When one is started again, and when not, is tried case by case on a stepped clock in tests/cpp/restarter_test.cpp."""

from __future__ import annotations

import importlib
import json
import math
import os
import re
import runpy
import signal
import subprocess
import time
from dataclasses import replace
from pathlib import Path

import numpy as np
import pytest
from consoles import CAMERA, WHO, Console, Hand, videos, wait_for
from pictures import ROOT, program
from sessions import Listener

from wl_xgaze import files, simeyes, simmotion
from wl_xgaze.live import Mark, Message
from wl_xgaze.rawvideo import Record

IN_STEP, CLOCK_TRUSTED, ARRIVAL_TIME = 1, 2, 4
#: A test gives the images itself, so that no second without any is a fault.
BY_HAND = ("--still", "3600")


@pytest.fixture(scope="module")
def folder(tmp_path_factory):
    folder = tmp_path_factory.mktemp("faults")
    videos(folder)
    return folder


def process(console: Console) -> int:
    """The tracker that runs now."""
    return [int(found[1]) for line in console.said if (found := re.search(r"xgaze-track, process (\d+)", line))][-1]


def back(console: Console, restarts: int = 1) -> dict:
    """`state`, once so many restarts are over. Whatever it said until then was no "running" of a tracker that is not there."""

    def there():
        state = console.state()
        if state["running"] == "running" and state["restarts"] == restarts and state["newest_age_ms"] is not None:
            return state
        assert state["running"] != "stopped", state["reason"]
        if state["restarts"] < restarts and state["running"] == "running":
            return None  # it has not been found out yet
        assert state["running"] == "restarting" and state["warnings"]
        return None

    return wait_for(there)


def said(console: Console, text: str) -> dict:
    """`state`, once a warning says this."""
    return wait_for(lambda: (s := console.state()) and any(text in w for w in s["warnings"]) and s)


def samples_are_the_rows(messages: list[Message], session: files.Whole) -> None:
    """**No position was made up**: every sample that went out is one that was measured, number for number; but for those from
    before it was recorded, and those that a killed recording had not written yet, all of them at its end."""
    rows = session.rows
    at = {(int(r["run"]), int(r["pulse"])): k for k, r in enumerate(rows) if r["sent"]}
    last = {int(run): int(rows["pulse"][rows["run"] == run].max()) for run in np.unique(rows["run"])}
    checked = 0
    for message in messages:
        for sample in message.samples:
            key = (message.run, sample.pulse)
            if key not in at:
                assert message.run in last and sample.pulse > last[message.run] or sample.pulse < int(rows["pulse"][rows["run"] == message.run].min())
                continue
            row = rows[at[key]]
            for eye, name in ((sample.left, "left"), (sample.right, "right")):
                assert eye.fine == pytest.approx((row[f"{name}_fine_x"], row[f"{name}_fine_y"]), nan_ok=True, abs=0)
            checked += 1
    assert checked > 20


# ------------------------------------------------------------------------------------------ one fault each


def killed(folder: Path) -> None:
    """Nothing is sent until another is there; it has the settings, the lamp's level and the session, in files of its own."""
    with Console(folder, "--lamp", "simulated", run=()) as console:
        console.do("lamp", who=WHO, level_w_m2=30)
        console.opened("killed", viewing="left", video="full")  # the default is condensed; this one is told otherwise
        console.do("set", who=WHO, eye="left", settings={"p4_min_snr": 9})
        console.do("apply")
        console.do("set", who="b", eye="right", settings={"p4_min_snr": 10})
        console.do("automatic", who=WHO, on=True)
        console.do("warn", who=WHO, lamp_dim_band=0.1)
        before = wait_for(lambda: (s := console.state())["recording"]["rows"] > 200 and s)
        pictures = console.do("facts")["pictures"]["port"]
        os.kill(process(console), signal.SIGKILL)
        back(console)
        state = wait_for(lambda: (s := console.state())["recording"] and s)  # as soon as the drive answers
        assert state["reason"] == "it was killed (signal 9)"
        assert state["run"] != before["run"]
        assert state["settings"] == before["settings"] and state["settings"]["number"] == 15
        assert [(w["setting"], w["eye"], w["is"], w["who"]) for w in state["waiting"]] == [("p4_min_snr", "right", 10, "b")]
        assert state["automatic"] is True and state["lamp_w_m2"] == 30 and state["warn"] == {"lamp_dim_band": 0.1}
        assert (state["recording"]["session"], state["recording"]["recording"], state["recording"]["video"]) == ("killed", 2, "full")
        assert console.do("facts")["pictures"]["port"] == pictures, "whoever watches goes on watching"
        wait_for(lambda: console.state()["recording"]["rows"] > 100)
        last = console.closed()
        assert last["whole"]
        messages = console.messages()
    session = files.whole(folder / "killed" / "xeyes", folder / "storage", session="killed")
    assert [one.about["closed"] is None for one in session.recordings] == [True, False]
    assert len(session.gaps) == 1 and not session.gaps[0].closed
    again = [e for e in session.recordings[1].events if e["event"] == "restarted"]
    assert [(e["why"], e["value"]) for e in again] == [("it was killed (signal 9)", 1)]
    assert [e["value"] for e in session.recordings[1].events if e["event"] == "lamp_level"] == [30]
    assert [one.about["viewing"] for one in session.recordings] == ["left", "left"], "the eyes that see go on with the session"
    assert len({m.run for m in messages}) == 2
    first = next(m for m in messages if m.run == state["run"])
    assert first.samples[0].gap == 0 and first.settings == 15, "a new run, and no word on the time between"
    samples_are_the_rows(messages, session)


def frozen(folder: Path) -> None:
    """It lives, and does nothing: no sample, and no answer. The console is answered all the same."""
    with Console(folder, run=("--end-within", "0.2")) as console:
        wait_for(lambda: console.state()["newest_age_ms"] is not None)
        before = process(console)
        os.kill(before, signal.SIGSTOP)
        state = back(console)
        assert state["reason"] == "it stood still: no sample for 1 s"
        assert process(console) != before
        with pytest.raises(ProcessLookupError):
            os.kill(before, 0)  # gone before the next one was there: never two on the cameras


def one_camera_dead(folder: Path) -> None:
    """The other eye goes on. The lost one comes back with a restart that wl-xcon asks for between two trials."""
    with Hand(folder) as hand, Console(folder, "--lost-over", "1", run=BY_HAND, rate_hz=1000, clock="stepped", **hand.sources) as console:
        hand.connect()
        hand.to(100)
        console.opened("one")
        hand.to(200)
        hand.ends[1].close()
        hand.only(0, range(201, 501))
        state = said(console, "the right eye's camera gives no more images: the sender closed")
        assert state["running"] == "running" and state["restarts"] == 0
        before = process(console)
        console.do("restart", who="wl-xcon")
        wait_for(lambda: process(console) != before)
        hand.close_ends()
        hand.connect()
        wait_for(lambda: console.state()["recording"])  # as soon as the drive answers, which may take a busy machine a while
        hand.to(600)
        state = back(console)
        assert state["reason"] == "asked for by wl-xcon"
        assert state["eyes"]["right"]["camera"] == "running"
        console.do("close", who=WHO)
        hand.to(610)
        wait_for(lambda: console.state()["last_recording"])
        messages = console.messages()
    alone = [s for m in messages for s in m.samples if 201 <= s.pulse <= 500]
    assert len(alone) >= 299
    for s in alone:
        assert s.left.fine_mark is Mark.GOOD and s.right.fine_mark is Mark.NO_IMAGE
        assert not s.flags & IN_STEP and all(math.isnan(x) for x in (*s.right.fine, *s.right.coarse, *s.right.p1))
    after = [s for m in messages for s in m.samples if s.pulse > 502]
    assert all(s.flags & IN_STEP and s.right.fine_mark is Mark.GOOD for s in after) and len(after) > 90
    session = files.whole(folder / "one" / "xeyes", folder / "storage")
    assert session.recordings[0].about["closed"], "asked for, so its files were closed first"
    assert [(e["event"], e["eye"]) for e in session.recordings[0].events if e["event"] == "camera_lost"] == [("camera_lost", "right")]
    assert [(e["event"], e["who"]) for e in session.recordings[1].events if e["event"] == "restarted"] == [("restarted", "wl-xcon")]
    samples_are_the_rows(messages, session)


def both_cameras_dead(folder: Path) -> None:
    """Nothing more to send, and the program is there: started again, it finds both cameras, or goes on with the one there is."""
    with Hand(folder) as hand, Console(folder, run=("--still", "1"), rate_hz=1000, clock="stepped", **hand.sources) as console:
        hand.connect()
        hand.to(20)
        hand.close_ends()
        state = wait_for(lambda: (s := console.state())["restarts"] == 1 and s)
        assert state["running"] == "restarting" and state["reason"] == "it stood still: no sample for 1 s"
        # No second one is started while no camera gives anything: that is no program standing still.
        time.sleep(1.5)
        state = console.state()
        assert state["running"] == "restarting" and state["restarts"] == 1
        assert "no sample has come yet" in state["warnings"]
        hand.connect()
        hand.to(40)
        assert back(console)["restarts"] == 1


def link_cut_and_back(folder: Path) -> None:
    """Nobody takes the samples for a while. The program cares for nothing of it, and the recording is whole."""
    with Console(folder, run=()) as console:
        console.opened("cut")
        wait_for(lambda: console.state()["recording"]["rows"] > 100)
        there = console.messages()
        at = console.samples.address
        console.samples.close()
        cut = console.state()["newest_pulse"]
        wait_for(lambda: console.state()["newest_pulse"] > cut + 300)
        console.samples = Listener(at)
        wait_for(lambda: console.state()["newest_pulse"] > cut + 600)
        state = console.state()
        assert state["running"] == "running" and state["restarts"] == 0
        assert console.closed()["whole"]
        again = console.messages()
    assert there[-1].run == again[0].run, "the same run: the count says how many pulses nobody got"
    assert again[0].samples[0].pulse > there[-1].samples[0].pulse + 200
    session = files.open(folder / "cut" / "xeyes" / "1", folder / "storage")
    assert (np.diff(session.rows["pulse"].astype(np.int64)) == 1).all()
    # A machine too busy to write every image of the video may say so here. Nothing else may be wrong.
    assert [what for what in session.check() if "images" not in what] == []


def disk_full(folder: Path) -> None:
    """Video goes first, then patches, measurements never; and no sample is missed. Each step is named."""
    with Console(folder, settings="space_patches_hours = 1e6\nspace_rows_hours = 1e6\n", run=()) as console:
        console.opened("full", video="full")  # a burst of full video, as the console can ask for
        state = said(console, "only measurements are kept any more")
        assert state["running"] == "running" and state["recording"]["video"] == "stopped"
        wait_for(lambda: console.state()["recording"]["rows"] > 1000)
        assert console.closed()["whole"]
    session = files.open(folder / "full" / "xeyes" / "1", folder / "storage")
    names = [e["event"] for e in session.events]
    assert names.index("condensed") < names.index("video_stopped") < names.index("patches_stopped")
    assert (np.diff(session.rows["pulse"].astype(np.int64)) == 1).all() and len(session.rows) > 1000


def a_bad_setting(folder: Path) -> None:
    """Refused by name, and nothing is changed. One that loses samples is offered back: tests/test_control.py."""
    with Console(folder, run=()) as console:
        before = console.state()["settings"]
        assert console.no("set", who=WHO, eye="both", settings={"p4_min_snr": 99}) == "p4_min_snr (Dimmest fine reflection) is 5 to 40 x noise, not 99"
        state = console.state()
        assert state["settings"] == before and state["waiting"] == [] and state["restarts"] == 0


def images_dropped(folder: Path) -> None:
    """Marked, counted, never filled in; and above 1 in 100, said."""
    gone = set(range(150, 4000, 20))
    with Hand(folder) as hand, Console(folder, "--lost-over", "1", run=BY_HAND, rate_hz=1000, clock="stepped", **hand.sources) as console:
        hand.connect()
        hand.to(100)
        console.opened("dropped")
        state = None
        for until in range(200, 3000, 50):
            hand.to(until, without=gone)
            state = console.state()
            if any("the right eye: " in w and "of its images did not come" in w for w in state["warnings"]):
                break
        assert state["eyes"]["right"]["dropped_percent"] > 1 and state["eyes"]["left"]["dropped_percent"] == 0
        last = hand.at
        console.do("close", who=WHO)
        hand.to(last + 10)
        wait_for(lambda: console.state()["last_recording"])
        messages = console.messages()
    by_pulse = {s.pulse: s for m in messages for s in m.samples}
    for pulse in range(101, last + 1):
        s = by_pulse[pulse]
        assert s.left.fine_mark is Mark.GOOD
        assert s.right.fine_mark is (Mark.NO_IMAGE if pulse in gone else Mark.GOOD)
        assert bool(s.flags & IN_STEP) == (pulse not in gone) and (pulse not in gone or all(math.isnan(x) for x in s.right.fine))
    session = files.open(folder / "dropped" / "xeyes" / "1", folder / "storage")
    assert ("images_dropped", "right") in [(e["event"], e.get("eye")) for e in session.events]


def half_as_bright(one: Record) -> Record:
    """The same eye, with half the light from everything in it."""
    state = simeyes.State(0.0, 0.0, simmotion.PUPIL_MM, simmotion.LID_UPPER_MM, simmotion.LID_LOWER_MM)
    return replace(one, pixels=simeyes.expose(CAMERA, 0.5 * simeyes.light(CAMERA, simeyes.Eye(), state), np.random.default_rng(5)).tobytes())


def lamp_dim(folder: Path) -> None:
    """P1 at half its brightness is said, and nothing turns the lamp up."""
    with Hand(folder) as hand, Console(folder, "--lost-over", "1", "--lamp", "simulated", run=BY_HAND, rate_hz=1000, clock="stepped",
                                       **hand.sources) as console:
        hand.connect()
        hand.to(50)
        console.do("lamp", who=WHO, level_w_m2=40)
        console.opened("dim")

        def percent() -> float | None:
            hand.to(hand.at + 20)
            return console.state()["eyes"]["left"]["p1_percent"]

        assert wait_for(percent) == pytest.approx(100, abs=3)
        assert not [w for w in console.state()["warnings"] if "lamp" in w]
        bright = list(hand.images)
        hand.images = [half_as_bright(one) for one in bright]

        def warned():
            hand.to(hand.at + 20)
            state = console.state()
            return any("the left eye's bright reflection is at" in w and "Nothing here turns it up" in w for w in state["warnings"]) and state

        def recorded(event: str, why: str = "") -> bool:
            """Whether the recording has that line for the left eye yet, of its whole lines."""
            hand.to(hand.at + 20)
            lines = (folder / "dim" / "xeyes" / "1" / "events.jsonl").read_bytes().split(b"\n")[:-1]
            return any((e := json.loads(line))["event"] == event and e.get("eye") == "left" and e.get("why", "").startswith(why) for line in lines)

        state = wait_for(warned)
        assert state["lamp_w_m2"] == 40 and state["running"] == "running"
        # The console judges the window whenever it is asked; the recording, once a second. The light stays as it is until the recording
        # has the change too: a slow machine (the sanitizers' build) shows a warning between two of the recording's looks, and a test that
        # turned the light back at once left the recording nothing to see.
        wait_for(lambda: recorded("lamp_dim", "the left eye's bright reflection is at"))
        # And it is over once the light is back.
        hand.images = bright
        wait_for(lambda: not warned())
        wait_for(lambda: recorded("fault_over", "lamp_dim"))
        hand.to(hand.at + 20)
        console.do("close", who=WHO)
        hand.to(hand.at + 10)
        wait_for(lambda: console.state()["last_recording"])
        assert console.state()["lamp_w_m2"] == 40
        messages = console.messages()
    assert all(not math.isnan(s.left.p1[0]) for s in messages[-1].samples)
    events = files.open(folder / "dim" / "xeyes" / "1", folder / "storage").events
    assert [(e["event"], e["why"] if e["event"] == "fault_over" else "") for e in events if e["event"] in ("lamp_dim", "fault_over") and e.get("eye") == "left"] == [
        ("lamp_dim", ""), ("fault_over", "lamp_dim")]
    assert [e["value"] for e in events if e["event"] == "lamp_level"] == [40], "asked for once, by a person"


def p1_fills_no_pixel(folder: Path) -> None:
    """P1 no longer saturates and is still measured: said in words, before it is lost, and no event is made of it: version 1 has none."""
    with Hand(folder) as hand, Console(folder, "--lost-over", "1", run=BY_HAND, rate_hz=1000, clock="stepped", **hand.sources) as console:
        hand.connect()
        console.opened("unfilled")

        def warned():
            hand.to(hand.at + 20)
            return [w for w in console.state()["warnings"] if "no longer fills the camera's range" in w]

        assert not warned()
        state = simeyes.State(0.0, 0.0, simmotion.PUPIL_MM, simmotion.LID_UPPER_MM, simmotion.LID_LOWER_MM)
        for times in (28, 16, 9, 5, 3, 2):  # P4's brightness: P1 dims by less than half at each step, as a lamp does that fails slowly
            dim = simeyes.expose(CAMERA, simeyes.light(CAMERA, simeyes.Eye(p1_over_p4=float(times)), state), np.random.default_rng(6)).tobytes()
            hand.images[0] = replace(hand.images[0], pixels=dim)
            hand.to(hand.at + 5)
        [words] = wait_for(warned)
        assert words.startswith("the left eye's bright reflection") and "It is still measured there" in words
        hand.to(hand.at + 20)
        messages = console.messages()
        console.do("close", who=WHO)
        hand.to(hand.at + 10)
        wait_for(lambda: console.state()["last_recording"])
    assert messages[-1].samples[-1].left.fine_mark == messages[-1].samples[-1].left.coarse_mark == Mark.GOOD
    whole = files.open(folder / "unfilled" / "xeyes" / "1", folder / "storage")
    assert all(e["event"] for e in whole.events)
    assert whole.rows["left_found_p1_height"][-1] < 250, "the rows have it"


def p1_is_held_too_dim(folder: Path) -> None:
    """P1 dims to a small part at once while P4 does not. No signal, for good (XY-124): the console says why, and `restart` ends it."""
    with Hand(folder) as hand, Console(folder, "--lost-over", "1", run=BY_HAND, rate_hz=1000, clock="stepped", **hand.sources) as console:
        hand.connect()
        console.opened("too-dim")

        def warned():
            hand.to(hand.at + 20)
            return [w for w in console.state()["warnings"] if "less than half as bright as the one last followed" in w]

        def good() -> bool:
            hand.to(hand.at + 20)
            return console.messages()[-1].samples[-1].left.fine_mark == Mark.GOOD

        assert good() and not warned()
        hand.images[0] = replace(hand.images[0], pixels=another_eye(p1_over_p4=2.0))
        [words] = wait_for(warned)
        assert words.startswith("the left eye's bright reflection is not taken in") and "press restart, between two trials" in words
        assert not good()
        before = process(console)
        console.do("restart", who=WHO)
        wait_for(lambda: process(console) != before)
        hand.close_ends()
        hand.connect()
        wait_for(good)
        wait_for(lambda: not warned())


def another_eye(az_deg: float = 0.0, down_px: int = 0, **changed) -> bytes:
    """The usual image of an eye that looks elsewhere, is otherwise made, or lies so many pixels lower in the image."""
    state = simeyes.State(az_deg, 0.0, simmotion.PUPIL_MM, simmotion.LID_UPPER_MM, simmotion.LID_LOWER_MM)
    image = simeyes.expose(CAMERA, simeyes.light(CAMERA, simeyes.Eye(**changed), state), np.random.default_rng(8))
    return np.roll(image, down_px, 0).tobytes()


def the_image_softens_and_the_head_slips(folder: Path) -> None:
    """Weaknesses A4 and A5: each is said in words while both signals are still good, and held across a restart, with what the session
    began with. No event is made of either: version 1 has none."""
    with Hand(folder) as hand, Console(folder, "--lost-over", "1", run=BY_HAND, rate_hz=1000, clock="stepped", **hand.sources) as console:
        hand.connect()
        console.opened("softer")
        usual = hand.images[0]

        def warned() -> str:
            hand.to(hand.at + 20)
            return " | ".join(w for w in console.state()["warnings"] if "getting softer" in w or "place in the image" in w)

        def goes_on(seconds: float) -> list[str]:
            until, out = time.monotonic() + seconds, []
            while time.monotonic() < until:
                out.append(warned())
            return out

        assert not any(goes_on(4)), "nothing has changed"  # and what is usual has been learned
        hand.images[0] = replace(usual, pixels=another_eye(az_deg=7.0))
        assert not any(goes_on(2.5)), "the eye only looks elsewhere"
        hand.images[0] = replace(usual, pixels=another_eye(p1_sigma_um=46.0, p4_sigma_um=39.0))
        words = wait_for(warned)
        assert words.startswith("the left eye's image is getting softer: the bright reflection is 0.04"), words
        hand.images[0] = replace(usual, pixels=another_eye(down_px=20))
        wait_for(lambda: "0.6 mm down" in (w := warned()) and "softer" not in w)
        good = console.messages()[-1].samples[-1].left
        before = process(console)
        os.kill(before, signal.SIGKILL)
        wait_for(lambda: process(console) != before)
        hand.close_ends()
        hand.connect()
        hand.to(hand.at + 50)
        back(console)
        assert "0.6 mm down" in wait_for(warned)
        hand.images[0] = usual
        wait_for(lambda: not warned())
        console.do("close", who=WHO)
        hand.to(hand.at + 10)
        wait_for(lambda: console.state()["last_recording"])
    assert good.fine_mark == good.coarse_mark == Mark.GOOD
    whole = files.open(folder / "softer" / "xeyes" / "1", folder / "storage")
    assert whole.rows["left_found_p1_sigma_px"].max() * CAMERA.um_per_px > 44, "the rows have it"


def in_light(one: Record, part: float) -> Record:
    """The same eye, with so much of the light from everything in it."""
    state = simeyes.State(0.0, 0.0, simmotion.PUPIL_MM, simmotion.LID_UPPER_MM, simmotion.LID_LOWER_MM)
    return replace(one, pixels=simeyes.expose(CAMERA, part * simeyes.light(CAMERA, simeyes.Eye(), state), np.random.default_rng(5)).tobytes())


def lamp_dim_held_across_a_restart(folder: Path) -> None:
    """XY-072, welfare item 2, the lamp's warning only. P1 dips below the threshold and comes back inside the band, and the tracker is
    killed: the next one holds the warning that was on. The first recording has its `lamp_dim` and no end; the second its own `lamp_dim`
    once, and its `fault_over` only once P1 is past the band. Nothing turns the lamp up."""
    with Hand(folder) as hand, Console(folder, "--lost-over", "1", "--lamp", "simulated", run=BY_HAND, rate_hz=1000, clock="stepped",
                                       **hand.sources) as console:
        hand.connect()
        hand.to(50)
        console.do("lamp", who=WHO, level_w_m2=40)
        console.opened("held")
        bright = list(hand.images)

        def state() -> dict:
            hand.to(hand.at + 20)
            return console.state()

        def warned(s: dict) -> bool:
            return any("the left eye's bright reflection" in w for w in s["warnings"])

        def lines(number: int) -> list[str]:
            path = folder / "held" / "xeyes" / str(number) / "events.jsonl"
            return [e["event"] for line in path.read_bytes().split(b"\n")[:-1]
                    if (e := json.loads(line))["event"] in ("lamp_dim", "fault_over") and e.get("eye") == "left"] if path.exists() else []

        wait_for(lambda: state()["eyes"]["left"]["p1_percent"])
        hand.images = [in_light(one, 0.62) for one in bright]  # about 63% of the usual
        wait_for(lambda: warned(state()) and lines(1) == ["lamp_dim"])
        hand.images = [in_light(one, 0.70) for one in bright]  # about 71%: inside the band
        inside = wait_for(lambda: (s := state()) and 70.3 < (s["eyes"]["left"]["p1_percent"] or 0) < 74.5 and s)
        assert warned(inside), inside["warnings"]
        time.sleep(1.2)  # a look of the recording's own, inside the band
        assert warned(state()) and lines(1) == ["lamp_dim"]
        before = process(console)
        os.kill(before, signal.SIGKILL)
        wait_for(lambda: process(console) != before)
        hand.close_ends()
        hand.connect()
        hand.to(hand.at + 50)
        after = back(console)
        assert after["lamp_w_m2"] == 40
        wait_for(lambda: console.state()["recording"])
        again = wait_for(lambda: (s := state()) and 70.3 < (s["eyes"]["left"]["p1_percent"] or 0) < 74.5 and s)
        assert warned(again), ("held across the restart", again["warnings"])
        wait_for(lambda: lines(2) == ["lamp_dim"])
        time.sleep(1.2)
        assert warned(state()) and lines(2) == ["lamp_dim"], "not said again, and not ended"
        hand.images = bright
        wait_for(lambda: not warned(state()) and lines(2) == ["lamp_dim", "fault_over"])
        console.do("close", who=WHO)
        hand.to(hand.at + 10)
        wait_for(lambda: console.state()["last_recording"])
        assert console.state()["lamp_w_m2"] == 40
    session = files.whole(folder / "held" / "xeyes", folder / "storage", session="held")
    left = [[e["event"] for e in one.events if e["event"] in ("lamp_dim", "fault_over") and e.get("eye") == "left"] for one in session.recordings]
    assert left == [["lamp_dim"], ["lamp_dim", "fault_over"]]
    assert [e["value"] for one in session.recordings for e in one.events if e["event"] == "lamp_level"] == [40, 40], "a person's, then the restart's"


def cameras_out_of_step(folder: Path) -> None:
    """One pulse's number, and two moments: the two eyes together are not to be used, and each by itself is as good as before."""
    with Hand(folder) as hand, Console(folder, "--lost-over", "1", run=BY_HAND, rate_hz=1000, clock="stepped", delay_ms=(0.5, 0.52),
                                       **hand.sources) as console:
        hand.connect()
        hand.to(600)  # a camera's clock is placed by its quickest image of half a second
        console.opened("apart")
        hand.to(700)
        hand.late_ms = (0.0, 0.3)  # the right camera exposes that much after the left one, from here on
        # Seen once both cameras' clocks are known better than that.
        said_so = wait_for(lambda: hand.to(hand.at + 20) or [w for w in console.state()["warnings"] if "put one exposure at two times" in w])
        assert "Each eye by itself is good" in said_so[0]
        seen = hand.at
        hand.to(seen + 100)
        hand.late_ms = (0.0, 0.0)
        hand.to(seen + 300)
        console.do("close", who=WHO)
        hand.to(seen + 310)
        wait_for(lambda: console.state()["last_recording"])
        messages = console.messages()
    samples = {s.pulse: s for m in messages for s in m.samples}
    assert all(samples[k].flags & IN_STEP for k in range(610, 701))
    for k in range(seen, seen + 100):
        assert not samples[k].flags & IN_STEP
        assert samples[k].left.fine_mark is Mark.GOOD and samples[k].right.fine_mark is Mark.GOOD
    assert samples[seen + 300].flags & IN_STEP, "and together again"
    events = files.open(folder / "apart" / "xeyes" / "1", folder / "storage").events
    assert "cameras_apart" in [e["event"] for e in events]


@pytest.mark.parametrize("fault", [killed, frozen, one_camera_dead, both_cameras_dead, link_cut_and_back, disk_full, a_bad_setting, images_dropped,
                                   lamp_dim, p1_fills_no_pixel, p1_is_held_too_dim, the_image_softens_and_the_head_slips, lamp_dim_held_across_a_restart, cameras_out_of_step], ids=lambda fault: fault.__name__)
def test_one_fault_each(folder, fault):
    fault(folder)


# ------------------------------------------------------------------------------------------ the restarter


def test_a_frozen_program_is_restarted(folder):
    """One that answers its console and sends nothing is frozen too: here its samples' thread stands still by itself, because
    its cameras do. What counts is the samples, and nothing that it says."""
    with Hand(folder) as hand, Console(folder, run=("--still", "1"), rate_hz=1000, clock="stepped", **hand.sources) as console:
        hand.connect()
        hand.to(10)
        before = process(console)
        wait_for(lambda: console.state()["newest_age_ms"] is not None)
        assert console.state()["running"] == "running", "it answers"
        wait_for(lambda: process(console) != before)
        assert console.state()["reason"] == "it stood still: no sample for 1 s"


def test_the_fourth_stop_in_ten_minutes_stays_down(folder):
    with Console(folder, "--lamp", "simulated", run=("--again-after", "0")) as console:
        console.do("lamp", who=WHO, level_w_m2=20)
        console.opened("fourth")
        for k in range(4):
            wait_for(lambda: (s := console.state())["running"] == "running" and s["restarts"] == k and s["newest_age_ms"] is not None and s["recording"])
            os.kill(process(console), signal.SIGKILL)
        state = wait_for(lambda: (s := console.state())["running"] == "stopped" and s)
        assert state["reason"] == ("it stopped 4 times in 10 minutes, and is not started again until a person says so. The last time: "
                                   "it was killed (signal 9)")
        assert state["restarts"] == 3 and state["recording"] is None
        assert any("Session fourth goes on" in w for w in state["warnings"])
        console.messages()
        time.sleep(0.5)
        assert console.messages() == [], "nothing is sent"
        assert "there is no tracker to ask: it is stopped" in console.no("apply")
        with pytest.raises(ProcessLookupError):
            os.kill(process(console), 0)
        # A person starts it, and the session goes on.
        assert console.no("restart") == "who is missing"
        console.do("restart", who=WHO)
        back(console, 4)
        state = wait_for(lambda: (s := console.state())["recording"] and s)
        assert state["recording"]["recording"] == 5 and state["lamp_w_m2"] == 20
        wait_for(lambda: console.state()["recording"]["rows"] > 10)
        assert console.closed()["whole"]
    last = files.recordings(folder / "fourth" / "xeyes", folder / "storage")[-1]
    assert [(e["who"], e["value"]) for e in last.events if e["event"] == "restarted"] == [(WHO, 4)]


def test_a_session_can_be_closed_while_the_tracker_is_down(folder):
    with Console(folder, run=("--restarts", "0")) as console:
        console.opened("shut")
        wait_for(lambda: console.state()["recording"]["rows"] > 10)
        os.kill(process(console), signal.SIGKILL)
        wait_for(lambda: console.state()["running"] == "stopped")
        assert console.do("close", who=WHO)["recording"] is None
        assert console.no("close", who=WHO) == "no session is open"
        console.do("restart", who=WHO)
        assert back(console)["recording"] is None
    assert os.listdir(folder / "shut" / "xeyes") == ["1"]


def copied_with_done(folder: Path, name: str) -> subprocess.CompletedProcess:
    """`xgaze-copy` of that session, its storage to a lab's storage of its own, with its DONE."""
    lab = folder / f"lab-{name}"
    lab.mkdir()
    subprocess.run([program("xgaze-copy"), "--mark", lab], check=True, capture_output=True)
    run = subprocess.run([program("xgaze-copy"), "--from", folder / "storage" / name, "--to", lab / name, "--session", folder / name / "xeyes"],
                         capture_output=True, text=True, timeout=120)
    assert run.returncode == 0 and "DONE written" in run.stdout, run.stdout + run.stderr
    assert files.check_done(folder / name / "xeyes", lab) == []
    return run


def test_a_session_said_over_while_the_tracker_is_down_gets_its_done(folder):
    """wl-xcon's last close comes while no tracker runs: its word that the session is over is written all the same, by a process of its
    own, and the copy writes DONE. Written where it cannot be, the close says so, and asked again it is written."""
    with Console(folder, run=("--restarts", "0")) as console:
        console.opened("down")
        wait_for(lambda: console.state()["recording"]["rows"] > 10)
        os.kill(process(console), signal.SIGKILL)
        wait_for(lambda: console.state()["running"] == "stopped")
        assert console.no("close", who=WHO, over=1) == "over is not true or false"
        session = folder / "down" / "xeyes"
        session.chmod(0o500)
        try:
            assert "wl-xcon's word that the session is over could not be written" in console.no("close", who=WHO, over=True)
        finally:
            session.chmod(0o755)
        assert not (session / "session_over.json").exists()
        assert console.do("close", who=WHO, over=True)["recording"] is None, "asked again"
        assert console.no("close", who=WHO) == "no session is open"
    over = json.loads((session / "session_over.json").read_text(encoding="utf-8"))
    assert (over["format"], over["event"], over["who"], over["after"]) == ("xeyes-session-over", "session_over", WHO, 1)
    assert "no tracker" in over["by"]
    copied_with_done(folder, "down")


def test_a_session_said_over_before_a_restart_has_recorded_it_again_gets_its_done(folder):
    """Killed, and the next tracker cannot record the session again: it is owed. wl-xcon's last close is written into the session's
    folder, where the copy finds it, and nothing goes on with the session."""
    storage = folder / "storage" / "owed"
    with Console(folder, run=("--again-after", "0")) as console:
        console.opened("owed")
        wait_for(lambda: console.state()["recording"]["rows"] > 10)
        storage.chmod(0o500)
        try:
            os.kill(process(console), signal.SIGKILL)
            back(console)
            said(console, "session owed IS NOT RECORDED since the restart")
            assert console.do("close", who=WHO, over=True)["recording"] is None
        finally:
            storage.chmod(0o755)
        time.sleep(0.5)
        state = console.state()
        assert state["recording"] is None and not any("IS NOT RECORDED" in w for w in state["warnings"]), state
    over = json.loads((folder / "owed" / "xeyes" / "session_over.json").read_text(encoding="utf-8"))
    assert (over["event"], over["who"]) == ("session_over", WHO) and over["after"] >= 1
    assert "since a restart" in over["by"]
    recordings = files.recordings(folder / "owed" / "xeyes", folder / "storage")
    assert [one.about["closed"] is None for one in recordings] == [True], "the killed one, and no other"
    assert not any(e["event"] == "session_over" for e in recordings[0].events)
    copied_with_done(folder, "owed")


def test_a_band_set_while_the_session_is_not_recorded_comes_with_its_next_recording(folder):
    """XY-072: the `warn`s while the session is open and not recorded since a restart are recorded when the session goes on, after
    `restarted`: the last band, who asked it, and how many asks it stands for between which times."""
    storage = folder / "storage" / "owedwarn"
    with Console(folder, run=("--again-after", "0")) as console:
        console.opened("owedwarn")
        wait_for(lambda: console.state()["recording"]["rows"] > 10)
        storage.chmod(0o500)
        try:
            os.kill(process(console), signal.SIGKILL)
            back(console)
            said(console, "session owedwarn IS NOT RECORDED since the restart")
            console.do("warn", who=WHO, lamp_dim_band=0.15)
            assert console.do("warn", who="b", lamp_dim_band=0.1)["lamp_dim_band"] == 0.1
        finally:
            storage.chmod(0o755)
        wait_for(lambda: console.state()["recording"])
        console.closed()
    recordings = files.recordings(folder / "owedwarn" / "xeyes", folder / "storage")
    second = [e["event"] for e in recordings[1].events]
    assert second.index("restarted") < second.index("lamp_dim_band")
    [band] = [e for e in recordings[1].events if e["event"] == "lamp_dim_band"]
    assert (band["value"], band["who"]) == (0.1, "b") and "not recorded since a restart: the last of 2, asked from lab_ns " in band["why"]
    assert not list((folder / "owedwarn" / "xeyes").glob("lamp_dim_band.*.json")), "taken by the recording"


def test_a_band_set_while_the_session_is_not_recorded_is_kept_when_it_is_closed_so(folder):
    """XY-072: closed before it is recorded again, the session's last `warn` is written beside its recordings, where `session_over.json`
    goes, with how many it stands for, and the copy takes it with its DONE."""
    storage = folder / "storage" / "owedshut"
    with Console(folder, run=("--again-after", "0")) as console:
        console.opened("owedshut")
        wait_for(lambda: console.state()["recording"]["rows"] > 10)
        storage.chmod(0o500)
        try:
            os.kill(process(console), signal.SIGKILL)
            back(console)
            said(console, "session owedshut IS NOT RECORDED since the restart")
            console.do("warn", who="b", lamp_dim_band=0)
            console.do("warn", who=WHO, lamp_dim_band=0.15)
            assert console.do("close", who=WHO, over=True)["recording"] is None
        finally:
            storage.chmod(0o755)
    [written] = (folder / "owedshut" / "xeyes").glob("lamp_dim_band.*.json")
    kept = json.loads(written.read_text(encoding="utf-8"))
    assert (kept["format"], kept["version"], kept["event"], kept["after"]) == ("xeyes-lamp-dim-band", 1, "lamp_dim_band", 1)
    assert (kept["value"], kept["who"], kept["asks"]) == (0.15, WHO, 2)
    assert 0 < kept["first_lab_ns"] <= kept["last_lab_ns"] <= kept["lab_ns"]
    copied_with_done(folder, "owedshut")


def test_a_restart_never_reopens_a_closed_file(folder):
    """Whether a recording was closed or its program killed: not a byte of it is touched again."""

    def there() -> dict:
        return {p: (p.stat().st_mtime_ns, p.read_bytes()) for root in ("kept/xeyes", "storage/kept") for p in (folder / root).rglob("*") if p.is_file()}

    with Console(folder, run=("--again-after", "0")) as console:
        console.opened("kept")
        before = {}
        for k, stop in enumerate((lambda: os.kill(process(console), signal.SIGKILL), lambda: console.do("restart", who=WHO)), start=1):
            wait_for(lambda: (s := console.state())["running"] == "running" and s["recording"] and s["recording"]["recording"] == k
                     and s["recording"]["rows"] > 100)
            stop()
            back(console, k)
            assert all(there()[path] == was for path, was in before.items())
            before = {p: was for p, was in there().items() if str(k + 1) not in (p.parent.name, p.parent.parent.name)}
            assert len(before) >= 5 * k
            waits = [p for p in (folder / "storage").rglob("*") if p.name == "patches.bin" or p.suffix == ".ximg"]
            others = sum(f"kept/{k + 1}/" not in str(p) for p in waits)
            wait_for(lambda: console.state()["storage"]["waiting_for_nas"] == others)  # this recording's own do not wait, and the ones before do
            assert others >= 3 * k
        assert console.closed()["whole"]
        assert all(there()[path] == was for path, was in before.items())
    assert [one.about["closed"] is not None for one in files.recordings(folder / "kept" / "xeyes", folder / "storage")] == [False, True, True]


def test_every_request_is_answered_whatever_happens_to_the_tracker(folder):
    import msgpack

    with Console(folder, run=("--end-within", "0.2", "--answer-within", "0.3")) as console:
        wait_for(lambda: console.state()["newest_age_ms"] is not None)
        os.kill(process(console), signal.SIGSTOP)
        for k, do in enumerate(("facts", "state", "apply"), start=1000):
            console.socket.send(msgpack.packb({"v": 1, "id": k, "do": do}))
        answers = [msgpack.unpackb(console.reply()) for _ in range(3)]
        assert [a["id"] for a in answers] == [1000, 1001, 1002] and [a["ok"] for a in answers] == [False, True, False]
        assert "may still do what was asked" in answers[0]["why"] and "has not answered" in answers[1]["warnings"][0]
        assert "Its samples come all the same" in answers[1]["warnings"][0] or "no sample has come for a while" in answers[1]["warnings"][0]
        assert ("come all the same" in answers[1]["warnings"][0]) == (answers[1]["newest_age_ms"] < 250), answers[1]
        back(console)
        os.kill(process(console), signal.SIGKILL)
        console.socket.send(msgpack.packb({"v": 1, "id": 2000, "do": "facts"}))
        assert msgpack.unpackb(console.reply())["id"] == 2000
        assert console.raw(b"\xc1") and console.raw(msgpack.packb({"v": 2, "id": 1, "do": "state"}))


def test_never_two_trackers_on_one_camera(folder):
    """Another xgaze-run on the same cameras ends at once, and says who has them. And one left behind ends by itself."""
    with Console(folder, run=()) as console:
        has = process(console)
        args = [program("xgaze-run"), "--", "--left", f"sim:{folder / 'left.ximg'}", "--right", f"sim:{folder / 'right.ximg'}", "--settings",
                console.settings, "--to", "127.0.0.1:9", "--control", "127.0.0.1:0"]
        second = subprocess.run(args, capture_output=True, text=True, timeout=60)
        assert second.returncode == 1 and f"another tracker has this camera, process {has}" in second.stderr
        console.run.send_signal(signal.SIGKILL)  # the restarter itself
        console.run.wait()

        def over():  # or a name that whoever it was left to has not cleared away yet
            said = subprocess.run(["ps", "-o", "stat=", "-p", str(has)], capture_output=True, text=True).stdout.strip()
            return not said or said.startswith("Z")

        wait_for(over)


def test_what_is_wrong_at_the_first_start_is_not_tried_again(folder):
    for args, code, says in ((["--", "--left", "x"], 2, "xgaze-run \\["), (["--nonsense", "1", "--"], 2, "xgaze-run \\["),
                             (["--", "--control", "127.0.0.1:0"], 2, "xgaze-track --left"),
                             (["--still", "x", "--", "--control", "127.0.0.1:0"], 1, "--still is a number"),
                             (["--program", "/nowhere/xgaze-track", "--", "--control", "127.0.0.1:0"], 1, "could not be started"),
                             (["--", "--left", "sim:/nowhere", "--right", "sim:/nowhere", "--settings", "/nowhere", "--to", "127.0.0.1:9", "--control",
                               "127.0.0.1:0"], 1, "nowhere")):
        done = subprocess.run([program("xgaze-run"), *args], capture_output=True, text=True, timeout=60)
        assert done.returncode == code and re.search(says, done.stderr), (args, done)
        assert done.stderr.count("xgaze-track, process") <= 1


def test_after_a_restart_one_camera_that_cannot_be_opened_leaves_the_other_eye(tmp_path):
    """And with neither it is another stop, until there are three."""
    videos(tmp_path)
    left, right = tmp_path / "left.ximg", tmp_path / "right.ximg"
    with Console(tmp_path, run=("--again-after", "0")) as console:
        wait_for(lambda: console.state()["newest_age_ms"] is not None)
        right.rename(tmp_path / "away")
        os.kill(process(console), signal.SIGKILL)
        state = back(console)
        assert "could not be opened" in state["eyes"]["right"]["camera"] and state["eyes"]["left"]["camera"] == "running"
        newest = state["newest_pulse"]
        wait_for(lambda: (pulse := console.state()["newest_pulse"]) is not None and pulse > newest + 50)
        left.rename(tmp_path / "away too")
        os.kill(process(console), signal.SIGKILL)
        state = wait_for(lambda: (s := console.state())["running"] == "stopped" and s)
        assert "it stopped 4 times in 10 minutes" in state["reason"] and "left.ximg" in state["reason"] and "right.ximg" in state["reason"]
        messages = console.messages()
    after = [s for m in messages if m.run == messages[-1].run for s in m.samples]
    assert all(s.right.fine_mark is Mark.NO_IMAGE and math.isnan(s.right.fine[0]) and not s.flags & IN_STEP for s in after)
    assert any(s.left.fine_mark is Mark.GOOD for s in after)


def test_a_lone_tracker_cannot_be_restarted(folder):
    with Console(folder) as console:
        assert "xgaze-run does that" in console.no("restart", who=WHO)
        state = console.state()
        assert (state["running"], state["reason"], state["restarts"]) == ("running", "", 0)


# ------------------------------------------------------------------------------------------ a whole session


def test_wl_xcon_loses_the_signal_and_gets_it_back(xcon):
    """Task 5's session, and the tracker is killed in its third trial: wl-xcon's own rule ends that trial, no position is read in
    the gap, and the trials after it are scored."""
    sim = importlib.import_module("wl_xgaze.xconsim")
    tries = runpy.run_path(str(ROOT / "tools" / "try_session.py"))
    trial, values = tries["search"](xcon)
    with sim.ImagedEye(ROOT / "cameras" / "example.toml", 7, program=program("xgaze-track"), restarter=program("xgaze-run"),
                       accuracy=1.0, rt_median_s=0.2, early_rate=0.0) as eye:
        mapping = sim.calibrate(eye)
        played = sim.Played()
        run, trials = eye.newest_run, 0
        new_trial = eye.new_trial

        def counted(*args):
            nonlocal trials
            trials += 1
            eye.wait()  # as wl-xcon's pause between trials will
            new_trial(*args)

        poll, polls, gap = eye.poll, 0, []

        def killed_in_the_third(at):
            nonlocal polls
            if trials == 3:
                polls += 1
                if polls == 100:
                    eye.kill()
                if polls >= 100:
                    gap.append(poll(at))
                    return gap[-1]
            return poll(at)

        eye.new_trial, eye.poll = counted, killed_in_the_third
        with sim.through(mapping):
            sim.play(eye, trial, values, 5, played)
        assert eye.newest_run != run
    assert gap and all(one is None for one in gap), "no position is given from the gap"
    assert played.outcomes[2] == "tracker_lost", played.outcomes
    assert played.outcomes[:2] + played.outcomes[3:] == ["correct"] * 4
    assert np.nanmedian(played.errors()) < 0.1, "the map of before still holds"
