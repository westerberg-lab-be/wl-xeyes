"""Our samples, said the way today's wl-xcon reads an eye tracker. **A test tool.**

wl-xcon asks OpenIris for its newest data and reads a JSON answer. Until it reads our own message
(`docs/asks/wl-xcon.md`), this stands between: it takes our messages and answers that question. It exists so
that whole simulated sessions can be tried, and no session with an animal runs through it.

**What it says was read in wl-xcon's `eye.py` alone** (CLEANROOM.md), in both its forms: today's, which reads each
eye's `"Validity"` and loses that eye alone, and the one before its calibration block, which lost the whole sample
when one eye was lost."""

from __future__ import annotations

import json
import math
import select
import socket
import threading

from wl_xgaze import live
from wl_xgaze.live import EyeSample, Mark, Message, Sample

REQUEST = b"WAITFORDATA"

#: Our marks in the words of wl-xcon's `eye.WHY` (`docs/asks/wl-xcon.md`, part 1).
REASON = {
    Mark.GOOD: "",
    Mark.BLINK: "blink",
    Mark.P1_LOST: "no P1",
    Mark.P4_LOST: "P4 lost",
    Mark.PUPIL_LOST: "no pupil",
    Mark.LATE: "other loss",
    Mark.NOT_BELIEVABLE: "other loss",
    Mark.NO_IMAGE: "missing",
}
_NAN2 = (math.nan, math.nan)


def answer(sample: Sample, um_per_px: tuple[float, float]) -> bytes:
    """One sample as the answer wl-xcon's `eye.parse` reads: positions in image px, P1 first of the four
    reflections and P4 last."""
    eyes = {"Left": (sample.left, um_per_px[0]), "Right": (sample.right, um_per_px[1])}
    return json.dumps({name: _eye(sample.pulse, eye, um) for name, (eye, um) in eyes.items()}).encode()


def _eye(pulse: int, eye: EyeSample, um_per_px: float) -> dict:
    """An eye is valid when its fine signal is, the one wl-xcon's map reads. A lost eye has no number at all."""
    valid = eye.fine_mark is Mark.GOOD
    p1 = eye.p1 if valid else _NAN2
    p4 = (p1[0] - eye.fine[0], p1[1] - eye.fine[1])
    pupil = (p1[0] + eye.coarse[0], p1[1] + eye.coarse[1])
    width = eye.pupil_mm * 1000 / um_per_px if valid else math.nan
    return {
        "FrameNumber": pulse,
        "Pupil": {"Center": _point(pupil), "Size": {"Width": width, "Height": width}},
        "CRs": [_point(p1), _point(_NAN2), _point(_NAN2), _point(p4)],
        "Validity": {"Valid": valid, "Reason": REASON[eye.fine_mark], "Method": "dpi"},
    }


def _point(at: tuple[float, float]) -> dict:
    return {"X": at[0], "Y": at[1]}


class Bridge:
    """Takes our messages at `listen` and answers wl-xcon's at `answer`, each a (host, port); port 0 asks
    the system for one, and the attributes say which it gave.

    **A sample is given once.** Asked again before the next one, it says nothing, as a tracker with no new data
    would, so one that has stopped is lost signal to wl-xcon and not an eye that holds still."""

    def __init__(self, listen: tuple[str, int] = ("127.0.0.1", 0), answer: tuple[str, int] = ("127.0.0.1", 0)) -> None:
        self.samples = 0  #: taken from our messages
        self.refused = 0  #: messages the format does not allow
        self.answered = 0
        self._reader = live.Reader()
        self._newest: tuple[Sample, Message] | None = None
        self._given = True
        self._news = threading.Condition()
        self._in = self._bound(listen)
        # Room for a burst: this reads between Python's other work.
        self._in.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        self._asked = self._bound(answer)
        self.listen: tuple[str, int] = self._in.getsockname()
        self.answer: tuple[str, int] = self._asked.getsockname()
        self._ends = socket.socketpair()
        self._thread = threading.Thread(target=self._run, name="bridge", daemon=True)
        self._thread.start()

    @staticmethod
    def _bound(address: tuple[str, int]) -> socket.socket:
        made = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        made.setblocking(False)
        made.bind(address)
        return made

    def close(self) -> None:
        self._ends[0].close()
        self._thread.join()
        for each in (self._in, self._asked, self._ends[1]):
            each.close()

    def __enter__(self) -> Bridge:
        return self

    def __exit__(self, *_: object) -> None:
        self.close()

    @property
    def lost(self) -> int:
        """Pulses for which no sample came."""
        return self._reader.lost

    @property
    def newest(self) -> tuple[Sample, Message] | None:
        """The newest sample that came, and its message."""
        with self._news:
            return self._newest

    def wait_for(self, pulse: int, timeout: float) -> Sample | None:
        """The newest sample, once it is of `pulse` or later; nothing if none is within `timeout` seconds."""
        with self._news:
            there = self._news.wait_for(lambda: self._newest is not None and self._newest[0].pulse >= pulse, timeout)
            return self._newest[0] if there else None

    def _run(self) -> None:
        while True:
            ready, _, _ = select.select([self._in, self._asked, self._ends[1]], [], [])
            if self._ends[1] in ready:
                return
            # What has come is taken before a question is answered, so the answer is the newest.
            while (data := self._read(self._in)) is not None:
                self._take(data[0])
            if self._asked in ready:
                while (data := self._read(self._asked)) is not None:
                    self._reply(*data)

    @staticmethod
    def _read(end: socket.socket) -> tuple[bytes, tuple] | None:
        try:
            return end.recvfrom(65535)
        except BlockingIOError:
            return None

    def _take(self, data: bytes) -> None:
        try:
            samples = self._reader.accept(data)
            message = live.unpack(data)
        except live.FormatError:
            self.refused += 1
            return
        if samples:
            with self._news:
                self.samples += len(samples)
                self._newest, self._given = (samples[-1], message), False
                self._news.notify_all()

    def _reply(self, request: bytes, to: tuple) -> None:
        if request != REQUEST or self._given or self._newest is None:
            return
        sample, message = self._newest
        self._asked.sendto(answer(sample, message.um_per_px), to)
        self._given = True
        self.answered += 1
