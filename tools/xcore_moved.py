"""Shows that the code in `xcore/` is what the tracker had before it was cut out (docs/xcore.md): moved, and changed in names only.

    python tools/xcore_moved.py BRANCH_POINT [--at COMMIT]

Each old file, as it was at BRANCH_POINT, has its namespace and its includes renamed and the few lines of `ALLOWED` replaced. What
comes out must be the new file, byte for byte. It prints each pair and each allowed line, and ends with 1 if anything else differs.
`--at` compares with the new files of a commit instead of the ones on disk: for once `xcore/` has been changed for a reason."""

from __future__ import annotations

import argparse
import difflib
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

HEADERS = {
    **{name: f"include/xgaze/{name}.hpp" for name in ("camera", "clock", "lab_clock", "space")},
    **{name: f"src/{name}.hpp" for name in ("restarter", "control_socket", "control_asked", "control_shape", "path", "bytes", "udp", "toml_file")},
}
SOURCES = ("camera", "camera_sim", "camera_file", "camera_push", "toml_camera", "clock", "lab_clock", "space", "restarter")
#: old path -> new path
PAIRS = {
    **{old: f"xcore/include/xcore/{name}.hpp" for name, old in HEADERS.items()},
    **{f"src/{name}.cpp": f"xcore/src/{name}.cpp" for name in SOURCES},
}

ANSWER_WITHIN = """\
/// How long a question may wait for the tracker before `xgaze-run` answers it in its place, saying so: its `--answer-within`, if left
/// out. The tracker records a silence of its console this long (`console_silent`): every warning shown is recorded (PI, 2026-12-13).
inline constexpr double kAnswerWithinS = 5;
"""
#: The only lines that differ in more than a name's place: old path -> (old text, new text, why). Each is there exactly once.
ALLOWED = {
    "include/xgaze/camera.hpp": [
        ('#include "xgaze/live.hpp"\n', '#include "xcore/barcode.hpp"\n', "Barcode, without the live sample"),
        ("  live::Barcode barcode = live::Barcode::unknown;\n", "  Barcode barcode = Barcode::unknown;\n", "Barcode is xcore's"),
    ],
    "src/camera.cpp": [("h.barcode <= live::Barcode::unknown &&", "h.barcode <= Barcode::unknown &&", "Barcode is xcore's")],
    "include/xgaze/lab_clock.hpp": [
        ('#include "xgaze/live.hpp"\n', '#include "xcore/barcode.hpp"\n', "kErrorUnknown, without the live sample"),
        ("error_ns = live::kErrorUnknown;\n", "error_ns = kErrorUnknown;\n", "kErrorUnknown is xcore's"),
    ],
    "src/camera_sim.cpp": [('#include "xgaze/version.hpp"\n', '#include "xcore/version.hpp"\n', "version() is xcore's, the same text")],
    "src/control_shape.hpp": [(ANSWER_WITHIN, "", "kAnswerWithinS is xgaze-run's: it stays at the old path")],
}
#: What `barcode.hpp` took from `include/xgaze/live.hpp`, as it stood there.
FROM_LIVE = (
    "inline constexpr std::uint32_t kErrorUnknown = 0xFFFFFFFF;\n",
    "enum class Barcode : std::uint8_t { low = 0, high = 1, unknown = 2 };\n",
)


def at_commit(commit: str, path: str) -> str | None:
    """The file as it was at that commit; nothing if it was not there."""
    got = subprocess.run(["git", "show", f"{commit}:{path}"], cwd=ROOT, capture_output=True)
    return got.stdout.decode() if got.returncode == 0 else None


def on_disk(path: str) -> str | None:
    file = ROOT / path
    return file.read_bytes().decode() if file.is_file() else None


def _include(line: re.Match) -> str:
    name = line[1].removeprefix("xgaze/").removesuffix(".hpp")
    return f'#include "xcore/{name}.hpp"' if name in HEADERS else line[0]


def renamed(text: str) -> str:
    """The namespace and the includes of moved files under their new names, and nothing else."""
    text = re.sub(r'^#include "([^"]+)"', _include, text, flags=re.M)
    text = re.sub(r"^((?:\}  // )?)namespace xgaze\b", r"\1namespace xcore", text, flags=re.M)
    return re.sub(r"\bxgaze::", "xcore::", text)


def expected(old_path: str, old: str) -> tuple[str, list[str]]:
    """What the new file must be, and what is wrong with the list of allowed lines."""
    wrong = []
    for was, now, why in ALLOWED.get(old_path, []):
        if old.count(was) != 1:
            wrong.append(f"{old_path}: the allowed line ({why}) is there {old.count(was)} times, not once")
        old = old.replace(was, now)
    return renamed(old), wrong


def faults(base: str, at: str | None = None) -> list[str]:
    """Everything that differs in more than names between `base` and now (or the commit `at`)."""
    new_of = on_disk if at is None else lambda path: at_commit(at, path)
    out = []
    for old_path, new_path in PAIRS.items():
        old, new = at_commit(base, old_path), new_of(new_path)
        if old is None or new is None:
            out.append(f"{old_path if old is None else new_path}: not there")
            continue
        want, wrong = expected(old_path, old)
        out += wrong
        if want != new:
            out.append("".join(difflib.unified_diff(want.splitlines(True), new.splitlines(True), f"{old_path}, renamed", new_path, n=0)))
        left = new_of(old_path)
        if old_path.endswith(".cpp") and left is not None:
            out.append(f"{old_path}: still there beside {new_path}")
        if old_path.endswith(".hpp") and f'#include "{new_path.removeprefix("xcore/include/")}"\n' not in (left or ""):
            out.append(f"{old_path}: does not lead to {new_path}")
    if ANSWER_WITHIN not in (new_of("src/control_shape.hpp") or ""):
        out.append("src/control_shape.hpp: kAnswerWithinS did not stay as it was")
    live, barcode = at_commit(base, "include/xgaze/live.hpp") or "", new_of("xcore/include/xcore/barcode.hpp") or ""
    out += [f"barcode.hpp: not live.hpp's line: {line.strip()}" for line in FROM_LIVE if line not in live or line not in barcode]
    return out


def main() -> int:
    asked = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    asked.add_argument("base", help="the commit before the code moved")
    asked.add_argument("--at", help="the new files as of this commit; left out, the ones on disk")
    given = asked.parse_args()
    for old_path, new_path in PAIRS.items():
        print(f"{old_path} -> {new_path}")
        for was, now, why in ALLOWED.get(old_path, []):
            print(f"  allowed: {why}")
            print("".join(f"    - {line}\n" for line in was.splitlines()) + "".join(f"    + {line}\n" for line in now.splitlines()), end="")
    found = faults(given.base, given.at)
    print("\n".join(found) if found else f"{len(PAIRS)} files: nothing else differs")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
