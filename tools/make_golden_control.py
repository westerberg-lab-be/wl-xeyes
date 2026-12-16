"""Writes `tests/golden/control-v1/`: one request and its answer for every command, and for what is refused.

    python tools/make_golden_control.py

Each pair is `NN-name.request.msgpack` and `NN-name.reply.msgpack`, the bytes as they went, and all of them are in
`pairs.json` for people. They come from one run of `xeyes-track`, started by `xeyes-run`, with two simulated eyes, in this order; the numbers in the
answers are that run's. For whoever writes a console (`docs/contracts/control.md`), and for `tests/test_control.py`.
"""

from __future__ import annotations

import json
import shutil
import sys
import tempfile
from pathlib import Path

import msgpack

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests"))

from consoles import Console, videos, wait_for  # noqa: E402

GOLDEN = ROOT / "tests" / "golden" / "control-v1"
WHO = "a tester"
SESSION = "/sessions/example"  #: stands for the folder each run makes
OPEN = {"who": WHO, "session": "example-1", "animal": "simulated", "folder": f"{SESSION}/xeyes"}
#: Name, command, values. `ready` waits until an answer says so; `closed` until the session is.
STEPS = [
    ("facts", "facts", {}),
    ("state", "state", {}),
    ("lamp", "lamp", {"who": WHO, "level_w_m2": 20}),
    ("lamp-no-such-level", "lamp", {"who": WHO, "level_w_m2": 45}),
    ("speed", "speed", {"who": WHO, "rate_hz": 1000}),
    ("speed-no-such-speed", "speed", {"who": WHO, "rate_hz": 750}),
    ("move-nobody-there", "move", {"who": WHO, "slide": "sideways", "um": 200, "person_at_rig": False}),
    ("move-no-motors", "move", {"who": WHO, "slide": "sideways", "um": 200, "person_at_rig": True}),
    ("suggest-collecting", "suggest", {"seconds": 1}),
    ("suggest-ready", "suggest", {}),
    ("check-animal-ready", "check", {"what": "animal"}),
    ("check-model-eye", "check", {"what": "model eye"}),
    ("check-storage", "check", {"what": "storage", "hours": 2}),
    ("check-storage-no-hours", "check", {"what": "storage"}),
    ("accept", "accept", {"who": WHO, "suggestion": 1}),
    ("apply", "apply", {}),
    ("open-no-session-id", "open", {k: v for k, v in OPEN.items() if k != "session"}),
    ("open", "open", OPEN),
    ("state-recording", "state", {}),
    ("set", "set", {"who": WHO, "eye": "left", "settings": {"p4_min_snr": 9}}),
    ("set-outside-its-limits", "set", {"who": WHO, "eye": "left", "settings": {"p4_min_snr": 99}}),
    ("apply-at-a-pulse", "apply", {"pulse": 1}),
    ("automatic", "automatic", {"who": WHO, "on": False}),
    ("warn", "warn", {"who": WHO, "lamp_dim_band": 0.1}),
    ("warn-outside-its-limits", "warn", {"who": WHO, "lamp_dim_band": 0.5}),
    ("video", "video", {"who": WHO, "video": "condensed"}),
    ("video-full-again", "video", {"who": WHO, "video": "full"}),
    ("lamp-in-a-session", "lamp", {"who": WHO, "level_w_m2": 10}),
    ("close", "close", {"who": WHO}),
    ("state-closed", "state", {}),
    ("no-such-command", "reboot", {}),
    ("restart-nobody", "restart", {}),
    ("restart", "restart", {"who": WHO}),
    ("state-restarting", "state", {}),
]


def requests() -> list[tuple[str, bytes]]:
    return [(f"{k:02d}-{name}", msgpack.packb({"v": 1, "id": k, "do": do, **values})) for k, (name, do, values) in enumerate(STEPS, 1)]


def run(folder: Path, asked: list[tuple[str, bytes]]) -> list[tuple[str, bytes, bytes]]:
    """Sends them in order to a program of its own."""
    videos(folder)
    (folder / "example").mkdir()
    out = []
    with Console(folder, "--lamp", "simulated", settings="p4_model = [0.0, -0.4, 0.0, 0.5, 0.0, -0.4]\n", run=()) as console:
        wait_for(lambda: console.state()["eyes"]["left"]["precise_lost_percent"] is not None)
        wait_for(lambda: None not in console.state()["storage"].values())
        for name, request in asked:
            values = msgpack.unpackb(request)
            if "folder" in values:
                values["folder"] = values["folder"].replace(SESSION, str(folder / "example"))
            if name.endswith("ready"):
                wait_for(lambda: console.do("state")["look"]["stage"] == "ready", 60)
            if name.endswith("closed"):
                wait_for(lambda: console.state()["last_recording"])
            if name.endswith("recording"):
                wait_for(lambda: console.state()["recording"]["rows"] > 100)
            if name.endswith(("apply-at-a-pulse", "open")):  # the change before it has been taken up
                wait_for(lambda before=console.state()["newest_pulse"]: console.state()["newest_pulse"] > before + 20)
            out.append((name, request, console.raw(msgpack.packb(values))))
    return out


def read(folder: Path) -> list[tuple[str, bytes, bytes]]:
    names = sorted(path.name.removesuffix(".request.msgpack") for path in folder.glob("*.request.msgpack"))
    return [(name, (folder / f"{name}.request.msgpack").read_bytes(), (folder / f"{name}.reply.msgpack").read_bytes()) for name in names]


def main() -> None:
    with tempfile.TemporaryDirectory() as made:
        pairs = run(Path(made), requests())
        shutil.rmtree(GOLDEN, ignore_errors=True)
        GOLDEN.mkdir(parents=True)
        readable = []
        for name, request, reply in pairs:
            assert made.encode() not in reply, f"{name}: a folder of this machine"
            (GOLDEN / f"{name}.request.msgpack").write_bytes(request)
            (GOLDEN / f"{name}.reply.msgpack").write_bytes(reply)
            readable.append({"name": name, "request": msgpack.unpackb(request), "reply": msgpack.unpackb(reply)})
        (GOLDEN / "pairs.json").write_text(json.dumps(readable, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{len(pairs)} pairs in {GOLDEN.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
