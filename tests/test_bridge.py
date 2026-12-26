"""The bridge: our samples as today's wl-xcon reads a tracker's answer (`wl_xgaze/bridge.py`)."""

from __future__ import annotations

import importlib
import json
import math
import socket
import time
from dataclasses import replace
from pathlib import Path

import pytest

from wl_xgaze import live
from wl_xgaze.bridge import REASON, REQUEST, Bridge, answer
from wl_xgaze.live import Barcode, EyeSample, Flag, Mark, Message, SaidBy, Sample, Tracker

ROOT = Path(__file__).resolve().parent.parent
NAN = math.nan
UM = (30.0, 25.0)
LEFT = EyeSample(Mark.GOOD, Mark.GOOD, SaidBy.MEASURED, 1, (-24.25, 41.0), (5.5, -27.5), 0.9, 0.9, 4.5, 3.6, -4.0, NAN,
                 (400.5, 300.25))
RIGHT = replace(LEFT, fine=(10.0, 20.0), coarse=(1.0, 2.0), p1=(100.0, 200.0))
LOST = EyeSample(Mark.BLINK, Mark.BLINK, SaidBy.MEASURED, 1, (NAN, NAN), (NAN, NAN), 0.0, 0.0, NAN, 1.0, -4.0, NAN, (NAN, NAN))


def lost(mark: Mark) -> EyeSample:
    """An eye with this mark on its fine signal, as the format allows it."""
    if mark in (Mark.BLINK, Mark.P1_LOST, Mark.LATE, Mark.NO_IMAGE):
        return replace(LOST, fine_mark=mark, coarse_mark=mark)
    if mark is Mark.PUPIL_LOST:
        return replace(LEFT, fine_mark=mark, coarse_mark=mark, fine=(NAN, NAN), coarse=(NAN, NAN), fine_confidence=0.0,
                       coarse_confidence=0.0, pupil_mm=NAN)
    return replace(LEFT, fine_mark=mark, fine=(NAN, NAN), fine_confidence=0.0)


def sample(pulse: int, left: EyeSample = LEFT, right: EyeSample = RIGHT) -> Sample:
    return Sample(pulse, 1_000_000 * pulse, live.ERROR_UNKNOWN, 0, Barcode.UNKNOWN, Flag.ARRIVAL_TIME, left, right)


def message(*samples: Sample, run: int = 1) -> bytes:
    return live.pack(Message(Tracker.WL_XGAZE, (0, 0, 1), 0, 0, run, 1000, UM, 0, 1, samples))


class Asker:
    """wl-xcon's side: sends to both of a bridge's ends."""

    def __init__(self, bridge: Bridge) -> None:
        self.bridge = bridge
        self.end = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.end.settimeout(10)

    def tell(self, data: bytes) -> None:
        self.end.sendto(data, self.bridge.listen)

    def ask(self, request: bytes = REQUEST) -> dict:
        self.end.sendto(request, self.bridge.answer)
        return json.loads(self.end.recv(65535))


@pytest.fixture
def asker():
    with Bridge() as bridge:
        asking = Asker(bridge)
        yield asking
        asking.end.close()


def test_each_position_is_where_wl_xcon_looks_for_it():
    said = json.loads(answer(sample(9), UM))
    left, right = said["Left"], said["Right"]
    assert left["FrameNumber"] == right["FrameNumber"] == 9
    assert left["CRs"][0] == {"X": 400.5, "Y": 300.25}
    assert left["CRs"][3] == {"X": 424.75, "Y": 259.25}, "P4 = P1 - fine"
    assert left["Pupil"]["Center"] == {"X": 406.0, "Y": 272.75}, "the pupil = P1 + coarse"
    assert left["Pupil"]["Size"] == {"Width": 150.0, "Height": 150.0}, "4.5 mm at 30 um a pixel"
    assert right["CRs"][3] == {"X": 90.0, "Y": 180.0}
    assert right["Pupil"]["Size"]["Width"] == 180.0, "each eye at its own scale"
    assert left["Validity"] == right["Validity"] == {"Valid": True, "Reason": "", "Method": "dpi"}


@pytest.mark.parametrize("mark", [m for m in Mark if m is not Mark.GOOD])
def test_a_lost_eye_has_no_number(mark):
    said = json.loads(answer(sample(9, right=lost(mark)), UM))["Right"]
    assert said["Validity"] == {"Valid": False, "Reason": REASON[mark], "Method": "dpi"}
    numbers = [v for part in (said["Pupil"]["Center"], said["Pupil"]["Size"], *said["CRs"]) for v in part.values()]
    assert len(numbers) == 12 and all(math.isnan(v) for v in numbers)


def test_a_lost_pupil_leaves_the_gaze():
    """P1 - P4 is what wl-xcon's map reads."""
    eye = replace(LEFT, coarse_mark=Mark.PUPIL_LOST, coarse=(NAN, NAN), coarse_confidence=0.0, pupil_mm=NAN)
    said = json.loads(answer(sample(9, left=eye), UM))["Left"]
    assert said["Validity"]["Valid"] and said["CRs"][3] == {"X": 424.75, "Y": 259.25}
    assert math.isnan(said["Pupil"]["Center"]["X"]) and math.isnan(said["Pupil"]["Size"]["Width"])


def test_the_newest_is_answered_once(asker):
    asker.tell(message(sample(5)))
    asker.tell(message(sample(7), sample(6), sample(5)))
    newest = asker.bridge.wait_for(7, 10)
    assert newest.pulse == 7 and (asker.bridge.samples, asker.bridge.lost) == (3, 0)
    assert asker.ask()["Left"]["FrameNumber"] == 7
    asker.end.settimeout(0.1)
    with pytest.raises(TimeoutError):
        asker.ask()
    assert asker.bridge.answered == 1
    asker.tell(message(sample(9)))
    assert asker.bridge.wait_for(9, 10).pulse == 9 and asker.bridge.lost == 1
    asker.end.settimeout(10)
    assert asker.ask()["Left"]["FrameNumber"] == 9


def test_before_any_sample_and_to_any_other_question_it_says_nothing(asker):
    asker.end.settimeout(0.1)
    with pytest.raises(TimeoutError):
        asker.ask()
    asker.tell(message(sample(5)))
    assert asker.bridge.wait_for(5, 10)
    with pytest.raises(TimeoutError):
        asker.ask(b"SOMETHING")
    assert asker.bridge.wait_for(6, 0.01) is None


def test_what_is_no_message_of_ours_is_counted_and_changes_nothing(asker):
    asker.tell(message(sample(5)))
    asker.tell(b"XEYE")
    assert asker.bridge.wait_for(5, 10)
    asker.tell(message(sample(2), run=2))  # the pulse count started over
    until = time.monotonic() + 10
    while asker.bridge.samples < 2 and time.monotonic() < until:
        time.sleep(0.001)
    assert (asker.bridge.samples, asker.bridge.refused) == (2, 1)
    assert asker.ask()["Left"]["FrameNumber"] == 2


def test_the_reasons_are_wl_xcons(xcon):
    eye = importlib.import_module("wl_xcon.eye")
    if not hasattr(eye, "lost"):
        pytest.skip("this wl-xcon has no reasons yet: its calibration block brings them")
    assert set(REASON) == set(Mark) and set(REASON.values()) <= set(eye.WHY)


def test_wl_xcon_reads_what_was_sent(xcon):
    eye = importlib.import_module("wl_xcon.eye")
    read = eye.parse(answer(sample(9), UM), at=0.25)
    assert read.at == 0.25
    for reading, sent in ((read.left, LEFT), (read.right, RIGHT)):
        assert reading.frame == 9
        assert reading.dpi() == sent.fine and reading.p1 == sent.p1
        assert reading.pupil == (sent.p1[0] + sent.coarse[0], sent.p1[1] + sent.coarse[1])


@pytest.mark.parametrize("mark", [m for m in Mark if m is not Mark.GOOD])
def test_wl_xcon_loses_what_it_should(xcon, mark):
    """Today's loses the whole sample with one eye; the calibration block's loses that eye alone."""
    eye = importlib.import_module("wl_xcon.eye")
    read = eye.parse(answer(sample(9, right=lost(mark)), UM), at=0.25)
    if not hasattr(eye, "lost"):
        assert read is None
        return
    assert read.left.valid and read.left.dpi() == LEFT.fine
    assert (read.right.valid, read.right.why, read.right.said_by) == (False, REASON[mark], "tracker")


def let_go(bridge: Bridge) -> None:
    """Its thread has ended, its sockets are closed, and both its addresses are free to take."""
    assert not bridge._thread.is_alive()
    assert [end.fileno() for end in (bridge._in, bridge._asked, *bridge._ends)] == [-1] * 4
    for address in (bridge.listen, bridge.answer):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as another:
            another.bind(address)


def test_closing_lets_go_of_all_it_holds():
    bridge = Bridge()
    assert bridge._thread.is_alive()
    bridge.close()
    let_go(bridge)


def test_leaving_a_with_block_lets_go_of_all_it_holds():
    with Bridge() as bridge:
        assert bridge._thread.is_alive()
    let_go(bridge)


def test_the_bridge_is_a_test_tool():
    """Nothing that runs in a session knows of it, or of the message it speaks."""
    folders = [ROOT / name for name in ("src", "include", "xcore/src", "xcore/include")]
    assert all(folder.is_dir() for folder in folders)
    files = [p for folder in folders for p in folder.rglob("*") if p.is_file()]
    assert len(files) > 10
    for file in files:
        text = file.read_text(encoding="utf-8").lower()
        # The recorder writes its files as JSON, what copies them reads them, and the console's messages are packed by the same library.
        # The optical setup's id is the CRC of a JSON text, and the program names the JSON library's version.
        uses_it = file.name.startswith(("record", "copy", "control", "preview", "xgaze_copy", "xgaze_measure", "xgaze_run", "hardware", "version"))
        words = ("bridge", REQUEST.decode().lower()) + (() if uses_it else ("json",))
        for word in words:
            assert word not in text, f"{file} names {word}"
