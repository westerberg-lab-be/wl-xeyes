"""A test that needs an outside tool never passes by being skipped where that tool must be there.

`require_tool` and the markers `kicad`, `ngspice` and `cargo` are `tests/conftest.py`'s. The markers are tried in a pytest of
their own, on a file that they mark, for that is where a skip would hide."""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

import pytest

from conftest import ROOT, require_tool

MARKED = """
import pytest

@pytest.mark.{marker}
def test_marked():
    pass
"""


def _an_empty_path(monkeypatch, folder: Path) -> None:
    monkeypatch.setenv("PATH", str(folder))


def _a_tool(folder: Path, name: str) -> Path:
    tool = folder / name
    tool.write_text("#!/bin/sh\n")
    tool.chmod(0o755)
    return tool


#: What `require_tool` raises. Both are caught wherever one is expected: a skip that got out would skip the very test that is to find it.
ENDS = (pytest.fail.Exception, pytest.skip.Exception)


def test_a_missing_tool_fails_when_required(monkeypatch, tmp_path):
    _an_empty_path(monkeypatch, tmp_path)
    monkeypatch.setenv("WLXE_REQUIRE_TOOLS", "1")
    with pytest.raises(ENDS, match="ngspice") as ended:
        require_tool("ngspice")
    assert ended.type is pytest.fail.Exception


@pytest.mark.parametrize("said", [None, "", "0"])
def test_a_missing_tool_skips_when_not_required(monkeypatch, tmp_path, said):
    _an_empty_path(monkeypatch, tmp_path)
    monkeypatch.delenv("WLXE_REQUIRE_TOOLS", raising=False)
    if said is not None:
        monkeypatch.setenv("WLXE_REQUIRE_TOOLS", said)
    with pytest.raises(ENDS, match="ngspice") as ended:
        require_tool("ngspice")
    assert ended.type is pytest.skip.Exception


def test_a_tool_that_is_there_is_given_by_its_path(monkeypatch, tmp_path):
    _an_empty_path(monkeypatch, tmp_path)
    monkeypatch.setenv("WLXE_REQUIRE_TOOLS", "1")
    tool = _a_tool(tmp_path, "ngspice")
    assert require_tool("ngspice") == tool


@pytest.mark.parametrize(("marker", "tool"), [("kicad", "kicad-cli"), ("ngspice", "ngspice"), ("cargo", "cargo")])
@pytest.mark.parametrize(("there", "required", "outcome"), [
    (False, True, "1 error"), (False, False, "1 skipped"), (True, True, "1 passed")])
def test_a_marked_test_runs_only_with_its_tool(tmp_path, marker, tool, there, required, outcome):
    tools = tmp_path / "tools"
    tools.mkdir()
    if there:
        _a_tool(tools, tool)
    marked = tmp_path / "test_marked.py"
    marked.write_text(MARKED.format(marker=marker))
    env = {**os.environ, "PATH": str(tools), "PYTHONPATH": str(ROOT / "tests"), "WLXE_REQUIRE_TOOLS": "1" if required else ""}
    ran = subprocess.run(
        [sys.executable, "-m", "pytest", "-q", "-rs", "--strict-markers", "-p", "conftest", "-p", "no:cacheprovider",
         "--rootdir", str(tmp_path), "-c", str(ROOT / "pyproject.toml"), str(marked)],
        cwd=tmp_path, env=env, capture_output=True, text=True, timeout=300)
    assert outcome in ran.stdout, ran.stdout + ran.stderr
    assert (ran.returncode == 0) == (outcome != "1 error")
    if not there:
        assert tool in ran.stdout, "it does not name the tool"
