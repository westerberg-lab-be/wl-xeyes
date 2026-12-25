"""What `measure_clock.py`, `measure_path.py` and `measure_transport.py` share: the cable's two ends, and how a record is
written.

**Alone, each runs on loopback: both ends on this machine, one clock, no cable. Its record says so and is never quoted for
a rig.** Between two PCs, with both built (README):

    the rig's PC:       build/xgaze-measure rig --at 0.0.0.0:9200
    the tracker's PC:   python tools/measure_clock.py --machine linux-pair --cable HOST:9200      and so the others

Never put an address in a record: they are public.
"""

from __future__ import annotations

import argparse
import contextlib
import datetime
import os
import platform
import signal
import subprocess
from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
RECORDS = ROOT / "docs" / "measurements"
#: A record of many thousand times counts them in steps of so many µs.
STEP_US = 5
LOOPBACK = """**Loopback on one machine: there was no cable and no second PC, so this says nothing of the rig and is never quoted for
it.** It shows that the tool and the two ends work."""
TWO_PCS = "**Two PCs on a cable.** Neither is named here; what they are is for whoever ran this to write below."


@dataclass
class Run:
    """One tool's measurement: where the rig's end is, and what its record is called."""

    what: str
    machine: str
    date: str
    rig: str
    cable: bool
    before: float | None = None  # the load when measuring began

    def measure(self, *args: object) -> tuple[np.ndarray, str]:
        """`xgaze-measure`'s rows, one for each measurement, and what it said was lost."""
        if self.before is None:
            self.before = os.getloadavg()[0]
        done = subprocess.run([_program(), *map(str, args)], capture_output=True, text=True)
        if done.returncode != 0:
            raise SystemExit(done.stderr)
        rows = np.array([line.split() for line in done.stdout.splitlines()], dtype=np.int64)
        if not len(rows):
            raise SystemExit(f"nothing came back from the rig's end: {done.stderr}")
        return rows, done.stderr.strip()

    def write(self, title: str, body: str, columns: str, rows: np.ndarray, needs: str) -> None:
        """The record, and the rows beside it."""
        name = f"{self.date}-{self.what}{'-cable' if self.cable else ''}"
        folder = RECORDS / self.machine
        folder.mkdir(parents=True, exist_ok=True)
        (folder / f"{name}.csv").write_text(columns + "\n" + "".join(",".join(map(str, row)) + "\n" for row in rows.tolist()), encoding="utf-8")
        (folder / f"{name}.md").write_text(f"""# {title} ({self.date}, {self.machine})

{TWO_PCS if self.cable else LOOPBACK}

{body.strip()}
{conditions(self.before, f"tools/measure_{self.what}.py")} The numbers: `{name}.csv`.

## What the two-PC run needs

Two Linux PCs joined by one network cable, with nothing else on it, and this repository built on both.

1. **On the rig's PC:** `build/xgaze-measure rig --at 0.0.0.0:9200`. Stop it with Ctrl-C when all is done.
2. **On the tracker's PC:** `{needs}`,
   with the rig's PC's address on that cable for `HOST`.

It writes `{self.date[:4]}-MM-DD-{self.what}-cable.md` in a folder named for the kind of machine.
""", encoding="utf-8")
        print(folder / f"{name}.md")


def conditions(load_before: float, script: str) -> str:
    """The lines of every record that say on what it was measured, and with what."""
    changed = _read("git", "status", "--porcelain", "--", "src", "include", "xcore", "CMakeLists.txt")
    commit = _read("git", "rev-parse", "--short", "HEAD") + (" and the changes committed with this record" if changed else "")
    chip = _read("sysctl", "-n", "machdep.cpu.brand_string") or platform.processor() or platform.machine()
    return f"""- **Machine:** {chip}, {os.cpu_count()} cores, {platform.system()} {platform.machine()}, nothing done to keep it quiet. Load over the last
  minute: {load_before:.1f} before, {os.getloadavg()[0]:.1f} after.
- **Build:** {_build()}, commit {commit}. **Script:** `{script}`."""


@contextlib.contextmanager
def run(what: str, about: str, argv: list[str] | None = None, **numbers: int) -> Iterator[tuple[Run, argparse.Namespace]]:
    """The tool's arguments, and the rig's end: at `--cable`, or else started here for as long as the tool runs."""
    parser = argparse.ArgumentParser(description=about, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--machine", required=True, help="the kind of machine, never its name: dev-mac, linux-pair")
    parser.add_argument("--cable", metavar="HOST:PORT", help="where `xgaze-measure rig` runs on the other PC; left out, loopback")
    parser.add_argument("--date", default=datetime.date.today().isoformat())
    for name, default in numbers.items():
        parser.add_argument(f"--{name}", type=int, default=default, help="(default: %(default)s)")
    args = parser.parse_args(argv)
    _build()
    if args.cable:
        yield Run(what, args.machine, args.date, args.cable, True), args
        return
    rig = subprocess.Popen([_program(), "rig", "--at", "127.0.0.1:0"], stdout=subprocess.PIPE, text=True)
    try:
        port = rig.stdout.readline().split()[-1]
        yield Run(what, args.machine, args.date, f"127.0.0.1:{port}", False), args
    finally:
        rig.send_signal(signal.SIGINT)
        rig.wait()


def counted(*columns: np.ndarray) -> np.ndarray:
    """For each step of `STEP_US`, how many of each column's times (ns) were in it."""
    steps = [times // (STEP_US * 1000) * STEP_US for times in columns]
    every = np.unique(np.concatenate(steps))
    return np.column_stack([every] + [np.array([np.sum(one == step) for step in every]) for one in steps])


def spread(values_ns: np.ndarray, targets: dict[float, str] | None = None) -> list[tuple[str, str, str]]:
    """Name, µs and target of the numbers every record gives."""
    places = (("Middle", 50.0), ("99%", 99.0), ("99.9%", 99.9), ("Longest", 100.0))
    return [(name, f"{np.percentile(values_ns, at) / 1e3:,.1f} µs", (targets or {}).get(at, "")) for name, at in places]


def _read(*command: str) -> str:
    try:
        return subprocess.run(command, capture_output=True, text=True, cwd=ROOT).stdout.strip()
    except FileNotFoundError:  # sysctl, on Linux
        return ""


def _program(name: str = "xgaze-measure") -> Path:
    return Path(os.environ.get("XGAZE_BUILD", ROOT / "build")) / name


def _build() -> str:
    lines = (_program().parent / "CMakeCache.txt").read_text(encoding="utf-8").splitlines()
    cache = dict(line.split("=", 1) for line in lines if "=" in line)
    if "ON" in (cache.get("XGAZE_SANITIZE:BOOL"), cache.get("XGAZE_SANITIZE_THREADS:BOOL")):
        raise SystemExit("this build has the sanitizers on: its speed means nothing")
    return cache["CMAKE_BUILD_TYPE:STRING"]
