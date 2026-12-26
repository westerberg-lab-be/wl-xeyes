"""What the files' tests share: both eyes' videos with a blink, a lost P4, a dropped frame and a late one."""

from __future__ import annotations

import json
import math
import select
import socket
import subprocess
import threading
from dataclasses import replace
from pathlib import Path

import numpy as np
from pictures import ROOT, camera, program

from wl_xgaze import live, rawvideo, simeyes, simmotion
from wl_xgaze.live import Barcode
from wl_xgaze.rawvideo import Eye, Record

WIDE, HIGH = 420, 420  #: high enough to see the open upper lid
CAMERA = camera(WIDE, HIGH)
MS = 1_000_000
START_NS = 5_000_000_000  #: the first image's arrival


class Listener:
    """Where the samples are sent: a UDP socket that a thread of its own empties as they come, in the order they came.

    The kernel keeps only so much unread. On Linux the 4 MiB asked for is cut to `net.core.rmem_max`, which Ubuntu leaves at 208 KiB, as
    GitHub's runners do: room for 186 messages, and a test reads after a thousand (pitfall P54)."""

    def __init__(self, at: tuple[str, int] = ("127.0.0.1", 0)) -> None:
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 22)
        self.socket.bind(at)
        self.socket.setblocking(False)
        self.address: tuple[str, int] = self.socket.getsockname()
        self.lock = threading.Lock()  # every `recv` is under it, so none overtakes another
        self.got: list[bytes] = []
        self.stop = threading.Event()
        self.thread = threading.Thread(target=self.gather, daemon=True)
        self.thread.start()

    def __enter__(self) -> Listener:
        return self

    def __exit__(self, *_) -> None:
        self.close()

    def empty(self) -> None:
        while True:
            try:
                self.got.append(self.socket.recv(65535))
            except BlockingIOError:
                return

    def gather(self) -> None:
        while not self.stop.is_set():
            if select.select([self.socket], [], [], 0.01)[0]:
                with self.lock:
                    self.empty()

    def take(self) -> list[live.Message]:
        """Every message since the last take, the newest too."""
        with self.lock:
            self.empty()
            got, self.got = self.got, []
        return [live.unpack(one) for one in got]

    def close(self) -> None:
        self.stop.set()
        self.thread.join()
        self.socket.close()


def camera_file(folder: Path, width: int = WIDE, height: int = HIGH, rate_hz: float = 1000.0) -> Path:
    text = (ROOT / "cameras" / "example.toml").read_text(encoding="utf-8")
    for name, value in (("width_px", width), ("height_px", height), ("rate_hz", rate_hz)):
        text = "\n".join(f"{name} = {value}" if line.split(" ")[0] == name else line for line in text.split("\n"))
    path = folder / f"camera-{width}-{height}-{rate_hz:.0f}.toml"
    path.write_text(text, encoding="utf-8")
    return path


def settings_file(folder: Path, camera_path: Path, text: str = "") -> Path:
    """With settings that give nothing up as the drive fills, unless `text` has its own: no test depends on this machine's room."""
    path = folder / "settings.toml"
    if "space_" not in text:
        text = "".join(f"space_{name} = 0\n" for name in ("warn_hours", "condense_minutes", "patches_hours", "rows_hours")) + text
    path.write_text(f'camera = "{camera_path.name}"\nsetup = 3\nnumber = 14\n{text}', encoding="utf-8")
    return path


def lid(ms: float, shuts_at: float) -> float:
    """The upper lid's height: shut in 30 ms, shut for 20, open in 60. Quicker than a real one."""
    half = 2.0
    for start, length, a, b in ((shuts_at - 30, 30, simmotion.LID_UPPER_MM, -half), (shuts_at, 20, -half, -half),
                                (shuts_at + 20, 60, -half, simmotion.LID_UPPER_MM)):
        if start <= ms < start + length:
            return a + (b - a) * (ms - start) / length
    return simmotion.LID_UPPER_MM


def draw(path: Path, eye: Eye, images: int, *, az: float = 0.0, blink_at: float = math.inf, p4_gone=(), dropped=(),
         late=(), first_pulse: int = 100, rate_hz: float = 1000.0, seed: int = 1, line=lambda ms: ms // 5 % 2, starts_ms: float = 0.0,
         size: tuple[int, int] = (WIDE, HIGH), trigger_of=None, count_of=None, clock_of=None) -> None:
    """A video of one eye: images counted from 0, `blink_at` in ms. A late image comes half a pulse after its time.
    `line` is the barcode line's level at a time in ms (2: unknown). `starts_ms`: how long after the others' first image this one's is.

    A late image's exposure begins on time and only its arrival is late, as a real camera's would, whether the file is played as
    its records say (`xgaze_record_tool path`) or paced by the arrivals it records (pitfall P58); `trigger_of(k)`, the trigger of
    image k, which sets its exposure's start (k if left out); `count_of(k)`, the camera back end's count, `pulse` in the record
    (`first_pulse + k` if left out); `clock_of(k)`, ns added to the camera's clock from image k on (a clock that was set)."""
    camera_model = camera(*size)
    rng = np.random.default_rng([seed, eye])
    period = 1000 / rate_hz

    def records():
        for k in range(images):
            if k in dropped:
                continue
            upper = lid(k * period, blink_at)
            state = simeyes.State(az, 0.0, simmotion.PUPIL_MM, upper, min(simmotion.LID_LOWER_MM, upper),
                                  p4_snr=1.0 if k in p4_gone else simeyes.USUAL_SNR)
            trigger = trigger_of(k) if trigger_of else k
            exposed = round(trigger * period * MS) + round(starts_ms * MS)
            start = exposed + (round(period * MS / 2) if k in late else 0)
            camera_ns = 40_000 + exposed + int(eye) + (clock_of(k) if clock_of else 0)
            yield Record(eye, Barcode(int(line(trigger * period))), 7000 + k, count_of(k) if count_of else first_pulse + k, camera_ns,
                         950_000, *size, START_NS + start,
                         simeyes.render(camera_model, simeyes.Eye(), state, rng)[0].tobytes())

    rawvideo.write(path, records())


def two_eyes(folder: Path, images: int) -> None:
    """In each eye, at places of its own: a blink, P4 lost alone, an image dropped and one late."""
    draw(folder / "left.ximg", Eye.LEFT, images, blink_at=70, p4_gone=range(170, 178), dropped={150}, late={160})
    draw(folder / "right.ximg", Eye.RIGHT, images, az=2.0, blink_at=75, p4_gone=range(190, 196), dropped={152}, late={162})


def record(folder: Path, name: str, *more, left=None, right=None, settings=None, clock="stepped", video: str | None = "full",
           says: int = 0) -> tuple[list[live.Message], str]:
    """Runs `xgaze-track` and records to `folder/name/xeyes` and `folder/storage/name`. What it sent, and said."""
    (folder / "storage").mkdir(exist_ok=True)
    with Listener() as listens:
        run = subprocess.run([
            program("xgaze-track"), "--left", f"file:{left or folder / 'left.ximg'}",
            "--right", f"file:{right or folder / 'right.ximg'}", "--settings", settings or folder / "settings.toml",
            "--to", "127.0.0.1:{}".format(listens.address[1]), "--clock", clock,
            "--record", folder / name / "xeyes", "--storage", f"eyes={folder / 'storage'}", "--under", name,
            *(["--video", video] if video else []), *more,
        ], capture_output=True, text=True, timeout=120)
        assert run.returncode == says, run.stderr
        return listens.take(), run.stderr


def same(a, b) -> bool:
    """Every field alike, a NaN like a NaN."""
    return a.dtype == b.dtype and a.tobytes() == b.tobytes()


def sample_of(row) -> live.Sample:
    """What was sent, from the row alone."""
    eyes = []
    for side in ("left", "right"):
        def of(name: str, side=side):
            return row[f"{side}_{name}"].item()

        def two(name: str, of=of):
            return of(f"{name}_x"), of(f"{name}_y")

        eyes.append(live.EyeSample(
            live.Mark(of("fine_mark")), live.Mark(of("coarse_mark")), live.SaidBy(of("said_by")), of("lamp"), two("fine"),
            two("coarse"), of("fine_confidence"), of("coarse_confidence"), of("pupil_mm"), of("lid_upper_mm"),
            of("lid_lower_mm"), of("torsion_deg"), two("p1")))
    return live.Sample(row["pulse"].item(), row["mid_ns"].item(), row["mid_error_ns"].item(), row["gap"].item(),
                       Barcode(row["barcode"].item()), live.Flag(row["sample_flags"].item()), *eyes)


def alone(message: live.Message, sample: live.Sample) -> bytes:
    return live.pack(replace(message, samples=(sample,)))


#: What an old program can meet in version 2 of the files: the new `version` alone, the new `format` alone, both.
OTHER_VERSIONS = ("version", "format", "both")


def of_another_version(path: Path, how: str) -> None:
    """`live.json` or `storage.json` of version 1 made one of version 2, in one of `OTHER_VERSIONS`' ways."""
    said = json.loads(path.read_text(encoding="utf-8"))
    was = {"live.json": "xeyes-files", "storage.json": "xeyes-storage"}[path.name]
    assert (said["format"], said["version"]) == (was, 1)
    change = {"version": 2, "format": was.replace("xeyes", "xgaze")}
    path.write_text(json.dumps(said | (change if how == "both" else {how: change[how]})), encoding="utf-8")
