"""One time for two PCs, through the program itself: the rig's stand-in on this machine, behind a clock of its own.

How the offset and its error are worked out is tried in C++ on a simulated cable (`tests/cpp/clock_test.cpp`). Here the two ends
speak to each other. Nothing asserts how long anything takes: only that what is promised holds, however slow the machine."""

from __future__ import annotations

import random
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import replace
from pathlib import Path

import live_before
import pytest
from pictures import ROOT, program

from wl_xgaze import cameras, live, rawvideo, timepeer
from wl_xgaze.live import Flag
from wl_xgaze.rawvideo import Eye, Record

ONE = live.unpack((ROOT / "tests" / "golden" / "live-v1" / "one_good.bin").read_bytes())
CONTRACT = (ROOT / "docs" / "contracts" / "time-messages.md").read_text(encoding="utf-8")
SECOND = 1_000_000_000
PATIENCE_S = 60.0


def ours() -> int:
    """The clock the C++ side reads: `std::chrono::steady_clock`'s."""
    if sys.platform == "darwin":
        return time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW)
    return time.monotonic_ns()


# ---------------------------------------------------------------------------------------------- the answers


def test_an_answer_is_the_question_with_two_times_filled_in():
    """By the contract's own table and example."""
    rows = re.findall(r"^\| (\d+) \| (u32|i64|4 bytes) \| `?(\w+)`? \|", CONTRACT, re.M)
    assert rows == [("0", "4 bytes", "XETM"), ("4", "u32", "sequence"), ("8", "i64", "sent"), ("16", "i64", "received"),
                    ("24", "i64", "answered")]
    example = dict(re.findall(r"^    (question|answer) +((?:[0-9a-f]{2} ?)+)$", CONTRACT, re.M))
    question, answer = (bytes.fromhex(example[name]) for name in ("question", "answer"))
    assert len(question) == timepeer.MESSAGE.size == 32
    assert timepeer.MESSAGE.unpack(question) == (b"XETM", 7, 1_000_000_000, 0, 0)
    assert timepeer.answer(question, 4_700_000_100, lambda: 4_700_000_150) == answer


@pytest.mark.parametrize("data", [
    b"", b"XETM" + bytes(27), b"XETM" + bytes(29), b"XETN" + bytes(28),
    timepeer.MESSAGE.pack(b"XETM", 1, 5, 6, 7), timepeer.MESSAGE.pack(b"XETM", 1, 5, 6, 0), timepeer.MESSAGE.pack(b"XETM", 1, 5, 0, 7),
], ids=["nothing", "short", "long", "other magic", "an answer", "received only", "answered only"])
def test_what_is_no_question_has_no_answer(data):
    assert timepeer.answer(data, 1, lambda: 2) is None


def test_closed_it_answers_no_more_and_gives_its_port_back():
    peer = timepeer.TimePeer()
    peer.close()
    assert not peer._thread.is_alive()
    timepeer.TimePeer(peer.listen).close()  # refused while the first still holds the port


def test_the_stand_in_runs_by_itself():
    run = subprocess.Popen([sys.executable, "-m", "wl_xgaze.timepeer", "--listen", "127.0.0.1:0"], stdout=subprocess.PIPE, text=True,
                           cwd=ROOT)
    try:
        port = int(run.stdout.readline().rsplit(":", 1)[1])
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as end:
            end.settimeout(PATIENCE_S)
            end.connect(("127.0.0.1", port))
            before = time.monotonic_ns()
            end.send(timepeer.MESSAGE.pack(b"XETM", 3, 4, 0, 0))
            _, sequence, sent, received, answered = timepeer.MESSAGE.unpack(end.recv(64))
        assert (sequence, sent) == (3, 4) and before <= received <= answered <= time.monotonic_ns()
    finally:
        run.terminate()
        run.wait(PATIENCE_S)


# ------------------------------------------------------------------------------------------- the whole way


class Cameras:
    """Two cameras' images, pushed to the program. Each exposure is at a time we know, which is what is judged. They are triggered, one
    exposure each `PERIOD` and none missed, since the program places each image at its trigger by its camera's clock (xeyes-files.md)."""

    EXPOSURE, DELAY, AHEAD = 950_000, 1_000_000, 77 * SECOND  # the cameras' clock is ahead of ours by the last
    PERIOD = 5_000_000  # slow enough that every image is given before the next trigger

    def __init__(self, ends: list[socket.socket], width: int, height: int) -> None:
        self._ends, self._size = ends, (width, height)
        self.middle: dict[int, int] = {}  # ours, by pulse
        self.stopping = False
        self.thread = threading.Thread(target=self._push)
        self.thread.start()

    def _push(self) -> None:
        pixels, pulse, rng = bytes(self._size[0] * self._size[1]), 0, random.Random(1)
        first = ours()
        while not self.stopping:
            pulse += 1
            start = first + pulse * self.PERIOD
            self.middle[pulse] = start + self.EXPOSURE // 2
            came = start + self.EXPOSURE + self.DELAY + rng.choice([0, 0, 40_000, 900_000])
            time.sleep(max(came - ours(), 0) / 1e9)  # the program is not told of an image before it came
            for eye, end in enumerate(self._ends):
                end.sendall(rawvideo.pack(Record(Eye(eye), live.Barcode.UNKNOWN, pulse, pulse, start + self.AHEAD, self.EXPOSURE, *self._size, came,
                                                 pixels)))
            for end in self._ends:
                end.recv(8, socket.MSG_WAITALL)
        for end in self._ends:
            end.close()


class Tracked:
    """`xgaze-track` asking `peer` the time, its cameras, and every sample it sends."""

    def __init__(self, folder, peer: timepeer.TimePeer) -> None:
        camera = cameras.load(ROOT / "cameras" / "example.toml")
        text = (ROOT / "cameras" / "example.toml").read_text(encoding="utf-8")
        for size, small in (("width_px = 800", "width_px = 300"), ("height_px = 620", "height_px = 260"),
                            ("rate_hz = 1000.0", f"rate_hz = {1e9 / Cameras.PERIOD}")):
            assert size in text
            text = text.replace(size, small)
        assert camera.image_delay_ms is None, "an example has no bench"
        (folder / "camera.toml").write_text(text + "\nimage_delay_ms = [0.95, 1.05]\n", encoding="utf-8")
        (folder / "settings.toml").write_text('camera = "camera.toml"\n', encoding="utf-8")
        self.peer = peer
        self._end = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._end.bind(("127.0.0.1", 0))
        self._end.settimeout(PATIENCE_S)
        self.log = open(folder / "log", "w+", encoding="utf-8")
        self.run = subprocess.Popen(
            [program("xgaze-track"), "--left", f"push:{folder / 'l'}", "--right", f"push:{folder / 'r'}", "--settings", folder / "settings.toml",
             "--to", "{}:{}".format(*self._end.getsockname()), "--time", "{}:{}".format(*peer.listen)], stderr=self.log)
        self.cameras = Cameras([self._connected(folder / name) for name in "lr"], 300, 260)
        self._last: live.Message | None = None

    def _connected(self, path) -> socket.socket:
        until = time.monotonic() + PATIENCE_S
        while True:
            end = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            try:
                end.connect(str(path))
                return end
            except OSError:
                end.close()
                assert self.run.poll() is None and time.monotonic() < until, "xgaze-track takes no images"
                time.sleep(0.01)

    def next(self) -> live.Sample:
        """The next sample, held to what is true of every one."""
        data = self._end.recv(2048)
        # No eye box: every byte is what the tracker wrote before `pulse_mark`, with the clock trusted too.
        assert live_before.pack(live_before.unpack(data)) == data
        message = live.unpack(data)
        sample, flags = message.samples[0], message.samples[0].flags
        assert not (flags & Flag.CLOCK_TRUSTED and flags & Flag.ARRIVAL_TIME)
        assert bool(flags & Flag.ARRIVAL_TIME) == (sample.error_ns == live.ERROR_UNKNOWN)
        assert message.sent_ns >= sample.mid_ns
        if self._last is not None and self._last.run == message.run:
            assert sample.mid_ns > self._last.samples[0].mid_ns and message.sent_ns >= self._last.sent_ns
        self._last = message
        return sample

    def until(self, wanted) -> live.Sample:
        """Samples until one is `wanted`. That one."""
        until = time.monotonic() + PATIENCE_S
        while not wanted(sample := self.next()):
            assert time.monotonic() < until, self.said()
        return sample

    @property
    def message(self) -> live.Message:
        return self._last

    def said(self) -> str:
        self.log.seek(0)
        return self.log.read()

    def close(self) -> str:
        self.cameras.stopping = True
        self.cameras.thread.join(PATIENCE_S)
        try:
            assert self.run.wait(PATIENCE_S) == 0, self.said()
        finally:
            self.run.kill()  # does nothing to one that has ended
        self._end.close()
        said = self.said()
        self.log.close()
        return said


def trusted(sample: live.Sample) -> bool:
    return bool(sample.flags & Flag.CLOCK_TRUSTED)


@pytest.fixture
def short():
    """A folder whose name leaves room for a socket's: pytest's own can be too long."""
    with tempfile.TemporaryDirectory(prefix="xgaze-") as folder:
        yield Path(folder)


def test_every_promised_time_holds_through_silence_and_a_rig_started_again(short):
    began = ours()
    # The rig's clock: 3.7 s ahead and 40 parts per million faster.
    first = lambda: ours() + 3_700_000_000 + (ours() - began) // 25_000  # noqa: E731
    peer = timepeer.TimePeer(clock=first)
    tracked = Tracked(short, peer)

    def holds(sample: live.Sample, ahead: int, fast: bool) -> None:
        middle = tracked.cameras.middle[sample.pulse]
        true = middle + ahead + ((middle - began) // 25_000 if fast else 0)
        assert abs(sample.mid_ns - true) <= sample.error_ns, f"off by {sample.mid_ns - true} ns and {sample.error_ns} said"

    try:
        assert not trusted(tracked.next())
        tracked.until(trusted)
        for _ in range(200):
            sample = tracked.next()
            assert sample.error_ns >= 50_000, "what the camera's own file leaves open"
            holds(sample, 3_700_000_000, True)
        run = tracked.message.run

        peer.clock = None  # silence
        sample = tracked.until(lambda s: not trusted(s))
        said = sample.error_ns
        for _ in range(50):
            sample = tracked.next()
            assert not trusted(sample) and not sample.flags & Flag.ARRIVAL_TIME
            holds(sample, 3_700_000_000, True)
        assert sample.error_ns > said
        assert tracked.message.run == run

        # The rig's PC started again: its clock is an hour off, and only its answers show it.
        back = -3_600 * SECOND if began > 3_700 * SECOND else 3_600 * SECOND  # or this PC has only just started
        peer.clock = lambda: ours() + back
        tracked.until(trusted)
        assert tracked.message.run != run
        for _ in range(100):
            holds(tracked.next(), back, False)
    finally:
        said = tracked.close()
        peer.close()
    assert "the rig's time is trusted;" in said and "the rig's time is NOT trusted;" in said
    assert "apart 0" in said


def test_asking_the_time_in_step_is_refused(tmp_path):
    (tmp_path / "settings.toml").write_text(f'camera = "{ROOT / "cameras" / "example.toml"}"\n', encoding="utf-8")
    run = subprocess.run([program("xgaze-track"), "--left", "push:a", "--right", "push:b", "--settings", tmp_path / "settings.toml", "--to",
                          "127.0.0.1:9", "--time", "127.0.0.1:9", "--clock", "stepped"], capture_output=True, text=True, timeout=60)
    assert run.returncode == 1 and "--time needs --clock real" in run.stderr


# ---------------------------------------------------------------------------------------- the samples' cable


def test_lost_and_swapped_messages():
    """A tenth lost and one in twenty out of order: `Reader` gives each sample once, in order."""
    rng, reader = random.Random(11), live.Reader()
    newest = ONE.samples[0]
    sample = [replace(newest, pulse=1000 + k, mid_ns=k * 1_000_000) for k in range(10_000)]
    messages = [live.pack(replace(ONE, samples=tuple(sample[max(k - 4, 0):k + 1][::-1]))) for k in range(len(sample))]
    cable = [data for data in messages if rng.random() >= 0.10]
    swapped = 0
    for k in range(len(cable) - 1):
        if rng.random() < 0.05:
            cable[k], cable[k + 1] = cable[k + 1], cable[k]
            swapped += 1
    assert 8_800 < len(cable) < 9_200 and swapped > 400
    given = [s for data in cable for s in reader.accept(data)]
    assert [s.pulse for s in given] == [s.pulse for s in sample]
    assert reader.lost == 0
    assert all(s.mid_ns == (s.pulse - 1000) * 1_000_000 for s in given)
