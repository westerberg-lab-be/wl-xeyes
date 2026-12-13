"""A console for the tests: starts `xeyes-track`, sends it commands and reads its pictures, by `docs/contracts/control.md`.

Its images come from simulated cameras that go round a short video, or one by one from the test (`Hand`).
"""

from __future__ import annotations

import itertools
import re
import signal
import socket
import subprocess
import tempfile
import threading
import time
from collections.abc import Callable
from pathlib import Path

import msgpack
import zmq
from pictures import camera, program
from sessions import camera_file

from wl_xeyes import live, rawvideo, simeyes, simmotion
from wl_xeyes.rawvideo import Eye, Record

WIDE, HIGH = 420, 360
CAMERA = camera(WIDE, HIGH)
WHO = "a tester"
#: Nothing is given up as the drive fills: no test depends on this machine's room.
ROOMY = "".join(f"space_{name} = 0\n" for name in ("warn_hours", "condense_minutes", "patches_hours", "rows_hours"))


def wait_for(there: Callable[[], object], seconds: float = 30.0):
    """What `there` gives once it gives something. A limit to end a test that has gone wrong, and no claim about speed."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if got := there():
            return got
        time.sleep(0.01)
    raise AssertionError("it never came")


def videos(folder: Path, images: int = 24, eye: simeyes.Eye | None = None, snr: float = simeyes.USUAL_SNR) -> None:
    """Both eyes, looking still, each image with its own noise."""
    import numpy as np

    rng = np.random.default_rng(3)
    for side, az in ((Eye.LEFT, 0.0), (Eye.RIGHT, 2.0)):
        state = simeyes.State(az, 0.0, simmotion.PUPIL_MM, simmotion.LID_UPPER_MM, simmotion.LID_LOWER_MM, p4_snr=snr)
        light = simeyes.light(CAMERA, eye or simeyes.Eye(), state)
        rawvideo.write(folder / f"{side.name.lower()}.ximg", [
            Record(side, live.Barcode.HIGH, k, k, 1_000_000 * k, 950_000, WIDE, HIGH, 0,
                   simeyes.expose(CAMERA, light, rng).tobytes()) for k in range(images)])


class Console:
    """`xeyes-track` with a control port. `ask` gives the answer, whatever it is; `do` insists on a yes. With `run`, it is started by
    `xeyes-run` with those options. `delay_ms`: the cameras' `image_delay_ms`, if they have one."""

    def __init__(self, folder: Path, *more, settings: str = "", rate_hz: float = 500.0, kind: str = "sim",
                 clock: str = "real", storage: bool = True, left: str = "", right: str = "", run: tuple[str, ...] | None = None,
                 delay_ms: tuple[float, float] | None = None) -> None:
        self.folder = folder
        (folder / "storage").mkdir(exist_ok=True)
        self.settings = folder / "settings.toml"
        facts = camera_file(folder, WIDE, HIGH, rate_hz)
        if delay_ms:
            (folder / "delayed.toml").write_text(facts.read_text(encoding="utf-8") + f"\nimage_delay_ms = {list(delay_ms)}\n", encoding="utf-8")
            facts = folder / "delayed.toml"
        self.settings.write_text(
            f'camera = "{facts.name}"\nsetup = 3\nnumber = 14\n{settings}{"" if "space_" in settings else ROOMY}', encoding="utf-8")
        self.samples = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.samples.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 22)
        self.samples.bind(("127.0.0.1", 0))
        command = [
            program("xeyes-track"), "--left", left or f"{kind}:{folder / 'left.ximg'}", "--right", right or f"{kind}:{folder / 'right.ximg'}",
            "--settings", self.settings, "--to", "127.0.0.1:{}".format(self.samples.getsockname()[1]), "--clock", clock,
            "--control", "127.0.0.1:0", *more]
        if storage:
            command += ["--storage", f"eyes={folder / 'storage'}"]
        if run is not None:
            command = [program("xeyes-run"), *run, "--", *command[1:]]
        self.run = subprocess.Popen(command, stderr=subprocess.PIPE, text=True)
        self.said: list[str] = []
        self.address = ""
        for line in self.run.stderr:
            self.said.append(line)
            if found := re.search(r"answers at (\S+)", line):
                self.address = found[1]
                break
        assert self.address, "".join(self.said)
        self.reader = threading.Thread(target=lambda: self.said.extend(self.run.stderr), daemon=True)
        self.reader.start()
        self.context = zmq.Context()
        self.socket = self.context.socket(zmq.DEALER)
        self.socket.linger = 0
        self.socket.connect(self.address)
        self.ids = itertools.count(1)

    def __enter__(self) -> Console:
        return self

    def __exit__(self, *_) -> None:
        self.context.destroy(linger=0)
        self.samples.close()
        if self.run.poll() is None:
            self.run.send_signal(signal.SIGTERM)
        try:
            self.run.wait(60)
        except subprocess.TimeoutExpired:
            self.run.kill()
            raise
        self.reader.join(10)

    def raw(self, request: bytes) -> bytes:
        self.socket.send(request)
        return self.reply()

    def reply(self, seconds: float = 30.0) -> bytes:
        assert self.socket.poll(round(seconds * 1000)), "no answer: " + "".join(self.said)
        return self.socket.recv()

    def ask(self, do: str, **values) -> dict:
        number = next(self.ids)
        answer = msgpack.unpackb(self.raw(msgpack.packb({"v": 1, "id": number, "do": do, **values})))
        assert answer["v"] == 1 and answer["id"] == number and isinstance(answer["ok"], bool)
        assert answer["ok"] == (answer["why"] == ""), "a no has its reason, and only a no"
        return answer

    def do(self, do: str, **values) -> dict:
        answer = self.ask(do, **values)
        assert answer["ok"], answer["why"]
        return answer

    def no(self, do: str, **values) -> str:
        answer = self.ask(do, **values)
        assert not answer["ok"] and set(answer) == {"v", "id", "ok", "why"}, answer
        return answer["why"]

    def state(self) -> dict:
        return self.do("state")

    def opened(self, name: str = "one", **more) -> dict:
        session = self.folder / name
        session.mkdir(exist_ok=True)
        return self.do("open", **{"who": WHO, "session": name, "animal": "simulated", "folder": str(session / "xeyes"), **more})

    def closed(self) -> dict:
        """Closes, and waits for the files. What became of them."""
        self.do("close", who=WHO)
        return wait_for(lambda: (s := self.state())["recording"] is None and s["last_recording"])

    def messages(self) -> list[live.Message]:
        self.samples.setblocking(False)
        got = []
        while True:
            try:
                got.append(live.unpack(self.samples.recv(65535)))
            except BlockingIOError:
                return got

    def pictures(self, *topics: str, limit: int = 0) -> zmq.Socket:
        port = self.do("facts")["pictures"]["port"]
        reader = self.context.socket(zmq.SUB)
        reader.linger = 0
        if limit:
            reader.rcvhwm = limit
        reader.connect(f"tcp://127.0.0.1:{port}")
        for topic in topics:
            reader.subscribe(topic)
        return reader

    def ready(self, do: str = "suggest", **values) -> dict:
        """What a look at the eyes gives, once it is there."""
        values = {"again": True, **values}

        def there():
            answer = self.do(do, **values)
            values.pop("again", None)
            values.pop("seconds", None)
            return answer["stage"] == "ready" and answer

        return wait_for(there, 60)


class Hand:
    """Gives both cameras their images one by one: pulse `at` is the last given. For `--left push:` and `--clock stepped`."""

    def __init__(self, folder: Path) -> None:
        self.short = tempfile.TemporaryDirectory(prefix="xe")  # a socket's name has room for 100 letters
        self.paths = [f"{self.short.name}/{side}" for side in "lr"]
        self.images = [next(rawvideo.read(folder / f"{side}.ximg")) for side in ("left", "right")]
        self.ends: list[socket.socket] = []
        self.at = 0
        self.late_ms = (0.0, 0.0)  #: how long after its pulse each camera exposes

    @property
    def sources(self) -> dict:
        return {"left": f"push:{self.paths[0]}", "right": f"push:{self.paths[1]}"}

    def __enter__(self) -> Hand:
        return self

    def __exit__(self, *_) -> None:
        self.close()

    def connect(self) -> None:
        """Also to a program started again: waits until it listens."""
        for path in self.paths:
            def there(path=path):
                end = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                try:
                    end.connect(path)
                    return end
                except OSError:
                    end.close()

            self.ends.append(wait_for(there))
            self.ends[-1].settimeout(30)

    def _send(self, side: int, k: int, ms: float) -> None:
        image, at = self.images[side], round((k * ms + self.late_ms[side]) * 1e6)
        self.ends[side].sendall(rawvideo.pack(Record(image.eye, image.barcode, k, k, at, 950_000, WIDE, HIGH, 2_000_000_000 + at, image.pixels)))

    def _used(self, side: int) -> None:
        """The image has been used, and in step its sample sent."""
        assert len(self.ends[side].recv(8, socket.MSG_WAITALL)) == 8

    def to(self, pulse: int, ms: float = 1.0, without: frozenset[int] | set[int] = frozenset()) -> None:
        """Every image up to that pulse; but the right camera's for those in `without`, which are dropped, and not the last."""
        owed = False  # the left one's word: its sample waits until the right one's next image shows that none comes
        for k in range(self.at + 1, pulse + 1):
            if k in without:
                self._send(0, k, ms)
                owed = True
                continue
            self._send(1, k, ms)
            if owed:
                self._used(0)
                owed = False
            self._send(0, k, ms)
            for side in (0, 1):
                self._used(side)
        assert not owed
        self.at = pulse

    def only(self, side: int, pulses: range, ms: float = 1.0) -> None:
        """One camera's alone, the other one being gone."""
        for k in pulses:
            self._send(side, k, ms)
            self._used(side)
        self.at = pulses[-1]

    def close_ends(self) -> None:
        for end in self.ends:
            end.close()
        self.ends = []

    def close(self) -> None:
        for end in self.ends:
            end.close()
        self.short.cleanup()
