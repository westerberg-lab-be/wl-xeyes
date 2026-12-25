"""wl-xcon's simulated sessions, seen through pictures, our program and the cable.

wl-xcon plays a task with a simulated animal, `simeye.Eye`, which tells it where it looks as a number. An
`ImagedEye` looks where that eye looks, and has our tracker find out: it draws both eyes' pictures, pushes
them to `xgaze-track`, and gives wl-xcon what its own `UdpSource` then reads from our bridge.

**Simulation only**, and no session with an animal uses it. It imports wl-xcon, which is no dependency of this
package: put a checkout on the path first (`tests/conftest.py`). wl-xcon's files are read and never changed.

**What is left out.** One picture for each frame of the display, not for each millisecond, with the pulse
count moved on as far as a camera's would have: a judge of speeds sees true ones. Nothing here takes time, so a late
image never happens, and P4 does not tremble."""

from __future__ import annotations

import functools
import math
import os
import re
import signal
import socket
import struct
import subprocess
import tempfile
import time
from collections.abc import Callable, Iterator
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
from dataclasses import dataclass, field, replace
from pathlib import Path

import numpy as np

from wl_xcon import calibration, run, simeye, simulate
from wl_xcon import eye as xcon_eye
from wl_xgaze import cameras, live, rawvideo, simeyes, simmotion
from wl_xgaze.bridge import Bridge
from wl_xgaze.cameras import Camera
from wl_xgaze.live import Barcode
from wl_xgaze.rawvideo import Record
from wl_xgaze.simeyes import State

#: The calibration's dots, degrees: right and up of straight ahead.
DOTS = tuple((x, y) for y in (8.0, 0.0, -8.0) for x in (-8.0, 0.0, 8.0))
POLLS_A_DOT = 12
#: wl-xcon's frame, 240 a second, until a trial says otherwise.
FRAME_S = 1 / 240
#: Between trials, and before the first: the pulse counts on, and no time is 0.
REST_S = 1.0
PATIENCE_S = 30.0
_ANSWER = struct.Struct("<Q")


def two_eyes() -> tuple[simeyes.Eye, simeyes.Eye]:
    """The left and the right. The right moves a tenth less for each degree and has its own iris, so two eyes taken
    for each other would be seen."""
    left = simeyes.Eye()
    return left, replace(left, gain_mm_per_deg=0.9 * left.gain_mm_per_deg, p4_mm_per_deg=0.9 * left.p4_mm_per_deg,
                         pupil_mm_per_deg=0.9 * left.pupil_mm_per_deg, texture_seed=7)


class _Noise:
    """Stands in for a generator in `simeyes.expose`: each picture's noise is cut from one large sheet, at a
    place drawn anew. Drawing it afresh would be most of a session's work."""

    def __init__(self, camera: Camera, seed: int) -> None:
        self._rng = np.random.default_rng(seed)
        self._room = 256
        self._sheet = self._rng.standard_normal(
            (camera.height_px + self._room, camera.width_px + self._room), dtype=np.float32)

    def standard_normal(self, shape: tuple[int, int], dtype: object = None) -> np.ndarray:
        down, along = self._rng.integers(0, self._room, 2)
        return self._sheet[down:down + shape[0], along:along + shape[1]]


class _Program:
    """`xgaze-track` in step, taking pictures from two sockets and answering wl-xcon through a bridge."""

    def __init__(self, camera: Path, program: Path, settings: str, restarter: Path | None) -> None:
        self._folder = tempfile.TemporaryDirectory(prefix="xgaze-")
        folder = Path(self._folder.name)
        self._log = folder / "log"
        wanted = folder / "settings.toml"
        wanted.write_text(f'camera = "{Path(camera).resolve()}"\n{settings}', encoding="utf-8")
        self.bridge = Bridge()
        self._ends = [folder / side for side in ("left", "right")]
        command = [program, "--left", f"push:{self._ends[0]}", "--right", f"push:{self._ends[1]}", "--settings", wanted,
                   "--to", "{}:{}".format(*self.bridge.listen), "--clock", "stepped"]
        if restarter is not None:  # in simulated time a second without a sample is nothing
            command = [restarter, "--still", "3600", "--again-after", "0", "--program", program, "--", *command[1:], "--control", "127.0.0.1:0"]
        with open(self._log, "wb") as log:
            self._process = subprocess.Popen(command, stderr=log, stdout=log)
        self._restarted = restarter is not None
        self._pushed = []
        self.connect()

    def connect(self) -> None:
        try:
            for end in self._ends:
                self._pushed.append(self._connected(end))
        except BaseException:
            self.close()
            raise

    def kill(self) -> None:
        """`xgaze-track`, at once. `xgaze-run` starts another, which `connect` waits for."""
        assert self._restarted, "nothing would start it again"
        os.kill(int(re.findall(r"xgaze-track, process (\d+)", self.said())[-1]), signal.SIGKILL)
        for end in self._pushed:
            end.close()
        self._pushed = []

    def _connected(self, path: Path) -> socket.socket:
        until = time.monotonic() + PATIENCE_S
        while True:
            end = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            try:
                end.connect(str(path))
                end.settimeout(PATIENCE_S)
                return end
            except OSError:
                end.close()
                if self._process.poll() is not None or time.monotonic() > until:
                    raise RuntimeError(f"xgaze-track takes no pictures:\n{self.said()}") from None
                time.sleep(0.01)

    def said(self) -> str:
        return self._log.read_text(encoding="utf-8", errors="replace")

    def show(self, records: tuple[Record, Record]) -> live.Sample:
        """Push one pulse's two pictures, and wait until their sample is at the bridge. That sample."""
        pulse = records[0].pulse
        try:
            for end, record in zip(self._pushed, records):
                end.sendall(rawvideo.pack(record))
            sample = self.bridge.wait_for(pulse, PATIENCE_S)
            if sample is None:
                raise RuntimeError(f"no sample came for pulse {pulse}")
            for end, record in zip(self._pushed, records):  # each is answered once its sample is sent
                if _ANSWER.unpack(_exactly(end, _ANSWER.size))[0] != record.frame:
                    raise RuntimeError(f"pulse {pulse}: another picture's answer")
            return sample
        except (OSError, RuntimeError) as e:
            raise RuntimeError(f"{e}; xgaze-track said:\n{self.said()}") from e

    def close(self) -> str:
        """End the program. What it said, its counts last."""
        for end in self._pushed:
            end.close()
        if not self._pushed or self._restarted:
            self._process.terminate()  # it waits for a sender that will not come
        try:
            self._process.wait(PATIENCE_S)
        except subprocess.TimeoutExpired:
            self._process.kill()
            self._process.wait()
        self.bridge.close()
        said = self.said()
        self._folder.cleanup()
        return said


def _exactly(end: socket.socket, size: int) -> bytes:
    data = b""
    while len(data) < size:
        more = end.recv(size - len(data))
        if not more:
            raise OSError("the program closed its end")
        data += more
    return data


class ImagedEye(simeye.Eye):
    """**wl-xcon's simulated animal, whose gaze our tracker measures.** It decides as `simeye.Eye` does with the same seed
    and settings; only what a sample says of it comes from pictures. Use it as a context, or `close` it.

    `camera` is a camera's file. `change(side, state)`, if set, may return another state for an eye
    ("left" or "right") than the one its gaze gives: a closed lid, a P4 that is out. With `restarter`, `xgaze-run`, the
    tracker can be killed."""

    def __init__(self, camera: str | Path, seed: int, *, program: str | Path, settings: str = "",
                 restarter: str | Path | None = None, **simeye_settings: float) -> None:
        self.camera = cameras.load(camera)
        self.eyes = two_eyes()
        self.change: Callable[[str, State], State] | None = None
        self.pulse = 0  #: of the last pictures
        self.newest: live.Sample | None = None  #: what our tracker said of them
        self.said = ""  #: what the program said, once closed
        self._time_s = REST_S
        self._noises = (_Noise(self.camera, 2 * seed), _Noise(self.camera, 2 * seed + 1))
        # Fixations last many frames, so most pictures differ from the last by their noise alone.
        self._light = functools.lru_cache(maxsize=8)(
            lambda side, state: simeyes.light(self.camera, self.eyes[side], state).astype(np.float32))
        super().__init__(seed=seed, **simeye_settings)
        self._drawers = ThreadPoolExecutor(2)
        self._program = _Program(Path(camera), Path(program), settings, Path(restarter) if restarter else None)
        self._no_tracker = False
        host, port = self._program.bridge.answer
        # Not the rig's 2 ms: here the sample is there before it is asked for, and this machine may be slow.
        self._source = xcon_eye.UdpSource(host, port, PATIENCE_S)
        self._source.open()
        self._in_vain = xcon_eye.UdpSource(host, port, 0.005)  # for while no tracker is there
        self._in_vain.open()

    def kill(self) -> None:
        """The tracker is gone at once, and every poll finds none, until `wait` has found the next."""
        self._program.kill()
        self._no_tracker = True

    def wait(self) -> None:
        """Until another tracker is there, if this one was killed. It has the pictures from then on."""
        if self._no_tracker:
            self._program.connect()
            self._no_tracker = False

    @property
    def newest_run(self) -> int | None:
        """The run number of the last sample that came."""
        newest = self._program.bridge.newest
        return newest and newest[1].run

    def __enter__(self) -> ImagedEye:
        return self

    def __exit__(self, *_: object) -> None:
        self.close()

    def close(self) -> None:
        self._source.close()
        self._in_vain.close()
        self._drawers.shutdown()
        self.said = self._program.close()

    def new_trial(self, trial, values, frame_period) -> None:
        self._time_s += REST_S
        super().new_trial(trial, values, frame_period)

    def look_at(self, x: float, y: float) -> None:
        """Look there, degrees, between trials: a rest goes by, so no judge of speeds sees the jump. No picture comes in it, so the first value
        after it waits for the next to agree, and that first poll has both eyes lost (weakness A8)."""
        self._x, self._y = x, y
        self._time_s += REST_S

    def poll(self, at: float) -> xcon_eye.Sample | None:
        self._samples += 1
        self._time_s += self._frame_period
        self.pulse = math.floor(self._time_s * self.camera.rate_hz)
        if self._no_tracker:
            self.newest = None
            return self._in_vain.poll(at)
        states = []
        for side in ("left", "right"):
            state = State(self._x, self._y, simmotion.PUPIL_MM, simmotion.LID_UPPER_MM, simmotion.LID_LOWER_MM)
            states.append(self.change(side, state) if self.change else state)
        self.newest = self._program.show(tuple(self._drawers.map(self._picture, (0, 1), states)))
        return self._source.poll(at)

    def _picture(self, side: int, state: State) -> Record:
        pixels = simeyes.expose(self.camera, self._light(side, state), self._noises[side])
        at_ns = round(self.pulse * 1e9 / self.camera.rate_hz)
        return Record(rawvideo.Eye(side), Barcode.UNKNOWN, self.pulse, self.pulse, at_ns,
                      round(self.camera.exposure_ms * 1e6), self.camera.width_px, self.camera.height_px, at_ns,
                      pixels.tobytes())


# ----------------------------------------------------------------------------------------- calibration


def calibrate(eye: ImagedEye) -> calibration.Mapping:
    """Nine dots, looked at one after the other, and wl-xcon's own fit to what it read of each eye. Between
    trials. The eye is then as it was: what it decides next is what it would have without this."""
    was = (eye._x, eye._y, eye._samples)
    raw = {"left": [], "right": []}
    for dot in DOTS:
        eye.look_at(*dot)
        samples = [sample for _ in range(POLLS_A_DOT) if (sample := eye.poll(0.0)) is not None]
        for side, fixations in raw.items():
            seen = [getattr(sample, side).dpi() for sample in samples]
            seen = [one for one in seen if math.isfinite(one[0])]
            if not seen:
                raise RuntimeError(f"the {side} eye was never found at the dot {dot}")
            x, y = (sum(axis) / len(seen) for axis in zip(*seen))
            fixations.append(calibration.Fixation(raw=(x, y), target=dot))
    (eye._x, eye._y, eye._samples) = was
    maps = {}
    for side, fixations in raw.items():
        maps[side], findings = calibration.fit_eye(tuple(fixations))
        if maps[side] is None:
            raise RuntimeError(f"no map for the {side} eye: {findings}")
    return calibration.Mapping(version=1, targets=DOTS, why="nine dots, through pictures", **maps)


@contextmanager
def through(mapping: calibration.Mapping) -> Iterator[None]:
    """wl-xcon's simulated worlds read gaze through `mapping` in here, and through their own map after."""
    own = simeye.MAPPING
    simeye.MAPPING = mapping
    try:
        yield
    finally:
        simeye.MAPPING = own


# -------------------------------------------------------------------------------------------- sessions


@dataclass
class Played:
    """One session: each trial's outcome, and on each frame what wl-xcon read of the gaze and the truth."""

    outcomes: list[str] = field(default_factory=list)
    read: list[tuple[float, float]] = field(default_factory=list)  #: degrees; NaN on a frame with none
    true: list[tuple[float, float]] = field(default_factory=list)
    still: list[bool] = field(default_factory=list)  #: frames with no saccade under way

    def trial(self, *, outcome: str, **_: object) -> None:
        """What `simulate.simulate` calls on a session's record."""
        self.outcomes.append(outcome)

    def errors(self) -> np.ndarray:
        """How far what was read is from the truth, degrees, a frame each; NaN where nothing was read."""
        return np.hypot(*(np.array(self.read) - np.array(self.true)).T)


class _Animal:
    """`simulate.simulate`'s subject: `eye` in a new world each trial, with what it read of it kept."""

    def __init__(self, eye: simeye.Eye, trial, values: dict, played: Played) -> None:
        self._eye, self._trial, self._values, self._played = eye, trial, values, played
        self._frame_period = FRAME_S
        self._world = None

    def new_trial(self) -> None:
        self._world = self._eye.world(self._trial, self._values, self._frame_period)

    def display(self, visible, frame: int) -> None:
        self._world.display(visible, frame)
        self._played.read.append(self._world.gaze_cyclopean(frame) or (math.nan, math.nan))
        self._played.true.append((self._eye._x, self._eye._y))
        self._played.still.append(not self._eye._flying)

    def __getattr__(self, name: str):
        if name.startswith("_"):
            raise AttributeError(name)
        return getattr(self._world, name)


def play(eye: simeye.Eye, trial, values: dict, trials: int, played: Played | None = None) -> Played:
    """`trials` trials of wl-xcon's task `trial`, by its own simulated session. Into `played`, if given."""
    played = played or Played()
    simulate.simulate(trial, _Animal(eye, trial, values, played), trials, FRAME_S, values, played, run.Recorded())
    return played


def compared(own: Played, seen: Played) -> str:
    """Two sessions of the same animal, its gaze as wl-xcon's own simulation states it and as we measured it."""
    same = sum(a == b for a, b in zip(own.outcomes, seen.outcomes, strict=True))
    lines = [f"the same outcome in {same} of {len(own.outcomes)} trials"]
    for k, (a, b) in enumerate(zip(own.outcomes, seen.outcomes)):
        lines.append(f"  trial {k + 1}: {a}" + ("" if a == b else f", but through pictures {b}"))
    for name, played in (("wl-xcon's own", own), ("through pictures", seen)):
        errors = played.errors()
        lines.append(
            f"{name}: gaze off by {np.nanmedian(errors):.4f} degrees (median), {np.nanpercentile(errors, 99):.4f} (99%), "
            f"{np.nanmax(errors):.4f} (most); no gaze on {np.isnan(errors).sum()} of {len(errors)} frames")
    return "\n".join(lines)
