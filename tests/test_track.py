"""`xgaze-track` from its command line: its cameras, its settings file, its clock and how it ends."""

from __future__ import annotations

import select
import signal
import socket
import subprocess

import live_before
import numpy as np
import pytest
from pictures import ROOT, camera, program

from wl_xgaze import live, rawvideo, simeyes, simmotion
from wl_xgaze.live import Flag, Mark
from wl_xgaze.rawvideo import Eye, Record

CAMERA = camera(420, 360)
IMAGES = 40


@pytest.fixture(scope="module")
def folder(tmp_path_factory):
    """Both eyes' videos of 40 images, the left's of another gaze than the right's, and a settings file."""
    folder = tmp_path_factory.mktemp("track")
    text = (ROOT / "cameras" / "example.toml").read_text(encoding="utf-8")
    text = text.replace("width_px = 800", "width_px = 420").replace("height_px = 620", "height_px = 360")
    (folder / "small.toml").write_text(text, encoding="utf-8")
    (folder / "settings.toml").write_text('camera = "small.toml"\nsetup = 3\nnumber = 14\n', encoding="utf-8")
    rng = np.random.default_rng(1)
    for eye, az in ((Eye.LEFT, 0.0), (Eye.RIGHT, 2.0)):
        state = simeyes.State(az, 0.0, simmotion.PUPIL_MM, simmotion.LID_UPPER_MM, simmotion.LID_LOWER_MM)
        light = simeyes.light(CAMERA, simeyes.Eye(), state)
        records = [Record(eye, live.Barcode.HIGH, k, 100 + k, 5_000_000 + 1_000_000 * k, 950_000, 420, 360, 0,
                          simeyes.expose(CAMERA, light, rng).tobytes()) for k in range(IMAGES)]
        rawvideo.write(folder / f"{eye.name.lower()}.ximg", records)
    return folder


class Listener:
    def __init__(self) -> None:
        self.end = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.end.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        self.end.bind(("127.0.0.1", 0))
        self.to = "{}:{}".format(*self.end.getsockname())

    def messages(self, wait_s: float = 0.0) -> list[live.Message]:
        got = []
        while select.select([self.end], [], [], wait_s)[0]:
            data = self.end.recv(65535)
            # No eye box: every byte is what the tracker wrote before `pulse_mark`, a 0 for each eye's.
            assert live_before.pack(live_before.unpack(data)) == data
            got.append(live.unpack(data))
            wait_s = 0.0
        return got


@pytest.fixture
def listener():
    made = Listener()
    yield made
    made.end.close()


def command(folder, listens, kind="file", **other) -> list:
    asked = {"left": f"{kind}:{folder / 'left.ximg'}", "right": f"{kind}:{folder / 'right.ximg'}",
             "settings": folder / "settings.toml", "to": listens, "clock": "stepped", **other}
    return [program("xgaze-track"), *(part for name, value in asked.items() for part in (f"--{name}", value))]


def ran(args: list, says: int = 0) -> str:
    run = subprocess.run(args, capture_output=True, text=True, timeout=60)
    assert run.returncode == says, run.stderr
    return run.stderr


def test_two_videos_give_a_sample_a_pulse(folder, listener):
    said = ran(command(folder, listener.to))
    messages = listener.messages()
    assert [m.samples[0].pulse for m in messages] == list(range(100, 100 + IMAGES))
    assert len(messages[-1].samples) == 5
    first = messages[0]
    assert (first.tracker, first.setup, first.settings, first.rate_hz) == (live.Tracker.WL_XGAZE, 3, 14, 1000)
    assert first.um_per_px == (30.0, 30.0) and first.run != 0
    assert ".".join(map(str, first.version)) in said and f"run {first.run}," in said
    for m in messages:
        s = m.samples[0]
        # Stepped: time starts at 1 s, and is then only what the images say.
        assert s.mid_ns == 1_000_000_000 + 1_000_000 * (s.pulse - 100) == m.sent_ns
        assert (s.flags, s.error_ns, s.gap) == (Flag.IN_STEP | Flag.ARRIVAL_TIME, live.ERROR_UNKNOWN, 0)
        assert s.barcode is live.Barcode.HIGH
        assert s.left.fine_mark is s.right.fine_mark is s.left.coarse_mark is Mark.GOOD
        # 2 degrees further right, at 0.144 mm a degree; and which eye is which is the command's to say.
        assert s.right.fine[0] - s.left.fine[0] == pytest.approx(2 * 0.144 / 0.030, abs=0.3)
        assert s.left.pupil_mm == pytest.approx(5.0, abs=0.1)
    assert f"images {IMAGES} left, {IMAGES} right; late 0, 0; same pulse twice 0, 0; incomplete 0, 0; samples sent" in said
    assert f"samples sent {IMAGES}, refused 0, socket full 0, failed 0; new runs 0" in said
    assert "left eye: end of file" in said and "right eye: end of file" in said


def test_the_same_images_give_the_same_samples(folder, listener):
    runs = []
    for _ in range(2):
        ran(command(folder, listener.to))
        runs.append([m.samples for m in listener.messages()])
    assert repr(runs[0]) == repr(runs[1]) and len(runs[0]) == IMAGES  # repr, for a NaN is not equal to itself


def test_the_left_is_the_one_named_left(folder, listener):
    """Whatever the video says, and the settings of each follow it."""
    (folder / "each.toml").write_text('camera = "small.toml"\n[right]\np4_min_snr = 1e6\n', encoding="utf-8")
    ran(command(folder, listener.to, left=f"file:{folder / 'right.ximg'}", right=f"file:{folder / 'left.ximg'}",
                settings=folder / "each.toml"))
    sample = listener.messages()[0].samples[0]
    assert sample.left.fine_mark is Mark.GOOD and sample.left.p1[0] < 210 - 5
    assert sample.right.fine_mark in (Mark.P4_LOST, Mark.NOT_BELIEVABLE)


def test_on_the_real_clock_a_sample_says_when_its_image_came(folder, listener):
    said = ran(command(folder, listener.to, clock="real"))
    messages = listener.messages()
    assert messages and messages[-1].samples[0].pulse <= 100 + IMAGES - 1
    newest = [m.samples[0] for m in messages]
    assert all(a.pulse < b.pulse and a.mid_ns < b.mid_ns for a, b in zip(newest, newest[1:]))
    assert all(m.sent_ns >= m.samples[0].mid_ns for m in messages)
    assert all(s.flags & Flag.ARRIVAL_TIME and not s.flags & Flag.CLOCK_TRUSTED for s in newest)
    assert f"images {IMAGES} left, {IMAGES} right;" in said and "refused 0" in said


@pytest.mark.parametrize("stop", [signal.SIGINT, signal.SIGTERM])
def test_simulated_cameras_run_until_told_to_stop(folder, listener, stop):
    run = subprocess.Popen(command(folder, listener.to, "sim", clock="real"), stderr=subprocess.PIPE, text=True)
    try:
        pulse = -1
        while pulse <= 2 * IMAGES:  # past the end of the video: it goes round
            messages = listener.messages(wait_s=30)
            assert messages, "it stopped by itself"
            pulse = messages[-1].samples[0].pulse
        run.send_signal(stop)
        _, said = run.communicate(timeout=30)
    finally:  # simulated cameras never end by themselves: a test that fails before this would leave it running
        run.kill()
        run.wait()
    assert run.returncode == 0 and "left eye: stopped" in said


def test_nobody_listening_is_counted_and_does_not_stop_it(folder, listener):
    listener.end.close()
    said = ran(command(folder, listener.to))
    assert f"images {IMAGES} left, {IMAGES} right; late 0, 0;" in said


def test_one_eyes_video_cut_short_leaves_the_other(folder, listener):
    whole = (folder / "right.ximg").read_bytes()
    (folder / "cut.ximg").write_bytes(whole[: len(whole) // 2 + 100])
    said = ran(command(folder, listener.to, right=f"file:{folder / 'cut.ximg'}"))
    marks = [m.samples[0].right.fine_mark for m in listener.messages()]
    assert len(marks) == IMAGES
    good = marks.index(Mark.NO_IMAGE)
    assert 0 < good < IMAGES and set(marks[:good]) == {Mark.GOOD} and set(marks[good:]) == {Mark.NO_IMAGE}
    assert "right eye: cut short" in said and "left eye: end of file" in said


@pytest.mark.parametrize("change, says", [
    ({"left": "file:nowhere.ximg"}, "nowhere.ximg"),
    ({"left": "usb:1"}, "usb: not in this build"),
    ({"left": "sim:"}, "sim:: not sim:FILE"),
    ({"right": "sim"}, "sim: not sim:FILE"),
    ({"settings": "nowhere.toml"}, "nowhere.toml"),
    ({"to": "127.0.0.1"}, "127.0.0.1: not HOST:PORT"),
])
def test_what_it_cannot_use_it_names(folder, listener, change, says):
    said = ran(command(folder, listener.to, **change), says=1)
    assert said.startswith("xgaze-track: ") and says in said
    assert not listener.messages()


def test_a_wrong_command_is_told_how(folder, listener):
    good = command(folder, listener.to)
    for wrong in ([], good[1:-2] + ["--clock", "fast"], good[1:-3], good[3:], good[1:] + ["--speed", "9"]):
        said = ran([program("xgaze-track"), *wrong], says=2)
        assert said.startswith("xgaze-track --left CAM")


def test_two_rates_are_refused(folder, listener):
    """The two cameras share one pulse."""
    text = (folder / "small.toml").read_text(encoding="utf-8").replace("rate_hz = 1000.0", "rate_hz = 500.0")
    (folder / "slow.toml").write_text(text, encoding="utf-8")
    (folder / "rates.toml").write_text('camera = "small.toml"\n[right]\ncamera = "slow.toml"\n', encoding="utf-8")
    assert "different rates" in ran(command(folder, listener.to, settings=folder / "rates.toml"), says=1)
