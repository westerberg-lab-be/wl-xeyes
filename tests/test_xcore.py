"""The shared layer, `xcore/` (docs/xcore.md): moved unchanged, needing nothing of the tracker, and building by itself."""

from __future__ import annotations

import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest
import xcore_moved

ROOT = Path(__file__).resolve().parent.parent
XCORE = ROOT / "xcore"
#: The commit that moved the files: a moved file has been changed since, for a reason (docs/xcore.md).
MOVED_AT = "dc8ec4c31c03049536c0e7a00c47e9c000b7f3e0"


def _code() -> list[Path]:
    return sorted(p for p in XCORE.rglob("*") if p.suffix in (".hpp", ".cpp"))


def _version(cmake: Path, project: str) -> str:
    declared = re.search(rf"^project\({project} VERSION (\S+)", cmake.read_text(encoding="utf-8"), re.M)
    assert declared, f"{cmake} declares no version of {project}"
    return declared[1]


def test_the_moved_files_differ_only_in_names():
    base = re.search(r"Branch point: `([0-9a-f]{40})`", (ROOT / "docs" / "xcore.md").read_text(encoding="utf-8"))
    assert base, "docs/xcore.md does not say which commit the files were cut from"
    if subprocess.run(["git", "cat-file", "-e", f"{base[1]}^{{commit}}"], cwd=ROOT, capture_output=True).returncode != 0:
        assert os.environ.get("WLXE_REQUIRE_HISTORY") != "1", "WLXE_REQUIRE_HISTORY=1 and the branch point is not in this checkout"
        pytest.skip("a checkout without history: the files before the move are not here")
    assert xcore_moved.faults(base[1], MOVED_AT) == []


def test_xcore_includes_nothing_of_the_tracker():
    assert len(_code()) >= len(xcore_moved.PAIRS)
    for path in _code():
        for line in path.read_text(encoding="utf-8").splitlines():
            if not re.match(r"\s*#\s*include\b", line):
                continue
            where = f"{path.relative_to(ROOT)}: {line}"
            quoted, system = re.match(r'#include "(xcore/\w+\.hpp)"$', line), re.match(r"#include <([\w./+]+)>$", line)
            assert quoted or system, where
            if quoted:
                assert (XCORE / "include" / quoted[1]).is_file(), where
            else:
                assert not system[1].startswith(("xgaze", "xeyes", ".", "/")), where


def test_xcore_and_xgaze_versions_are_one():
    assert _version(XCORE / "CMakeLists.txt", "wl_xcore") == _version(ROOT / "CMakeLists.txt", "wl_xgaze")
    assert 'XCORE_VERSION="${PROJECT_VERSION}"' in (XCORE / "CMakeLists.txt").read_text(encoding="utf-8")
    assert "return XCORE_VERSION;" in (XCORE / "src" / "version.cpp").read_text(encoding="utf-8")


CONSUMER = """\
cmake_minimum_required(VERSION 3.28)
project(consumer LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
add_subdirectory(xcore)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE xcore::xcore xcore::toml xcore::json xcore::cppzmq)
if(TARGET xgaze)
  message(FATAL_ERROR "the tracker is here")
endif()
"""


@pytest.mark.long
def test_xcore_builds_alone(tmp_path):
    """A copy of the folder, with nothing of this repository beside it: by itself, and in a program that includes every header."""
    cmake = shutil.which("cmake")
    assert cmake, "no cmake"
    generator = ["-G", "Ninja"] if shutil.which("ninja") else []
    shutil.copytree(XCORE, tmp_path / "xcore", ignore=shutil.ignore_patterns("build*"))
    headers = sorted(p.name for p in (XCORE / "include" / "xcore").glob("*.hpp"))
    (tmp_path / "CMakeLists.txt").write_text(CONSUMER)
    (tmp_path / "main.cpp").write_text(
        "".join(f'#include "xcore/{name}"\n' for name in headers)
        + "#include <cstdio>\n"
        "int main() {\n"
        "  zmq::context_t context;\n"
        '  xcore::ConsoleSocket console(context, "tcp://127.0.0.1:*");\n'
        "  xcore::SteppedClock clock(5);\n"
        "  xcore::real_clock();\n"
        '  std::printf("%s %d", std::string(xcore::version()).c_str(), static_cast<int>(clock.now()));\n'
        "}\n"
    )
    for source, build in ((tmp_path / "xcore", tmp_path / "alone"), (tmp_path, tmp_path / "consumer")):
        for command in ([cmake, "-S", source, "-B", build, *generator], [cmake, "--build", build, "--parallel", "3"]):
            done = subprocess.run(command, capture_output=True, text=True)
            assert done.returncode == 0, done.stdout[-4000:] + done.stderr[-4000:]
    assert list((tmp_path / "alone").glob("libxcore.*"))
    said = subprocess.run([tmp_path / "consumer" / "consumer"], capture_output=True, text=True, check=True)
    assert said.stdout == f"{_version(XCORE / 'CMakeLists.txt', 'wl_xcore')} 5"
