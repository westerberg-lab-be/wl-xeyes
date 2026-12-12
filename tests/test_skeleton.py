"""The repository's own facts: one version, the lab's license, a true manifest, nothing private.

The repository is public, so `test_no_file_holds_a_home_path_or_an_address` is the last check
before a push, not a style rule. It reads the working tree, tracked or about to be.
"""

from __future__ import annotations

import os
import re
import subprocess
from pathlib import Path

import pytest
import yaml

import wl_xeyes

ROOT = Path(__file__).resolve().parent.parent

HOME_PATH = re.compile(r"/(?:Users|home)/[A-Za-z0-9_.-]+")
ADDRESS = re.compile(r"[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}")
#: The lab's old navies, split so that this file does not hold them itself.
RETIRED = ("#050" "C19", "#0D1" "B33")


def _files() -> list[Path]:
    """Every file git tracks or would add: what a push can publish."""
    listed = subprocess.run(
        ["git", "ls-files", "--cached", "--others", "--exclude-standard", "-z"],
        cwd=ROOT, check=True, capture_output=True,
    ).stdout.decode()
    return [ROOT / name for name in listed.split("\0") if name and (ROOT / name).is_file()]


def _matches(pattern: re.Pattern) -> list[tuple[str, str]]:
    found = []
    for path in _files():
        text = path.read_bytes().decode("utf-8", "replace")
        found += [(str(path.relative_to(ROOT)), m.group()) for m in pattern.finditer(text)]
    return found


def test_the_python_and_cpp_versions_are_one():
    declared = re.search(r"^project\(wl_xeyes VERSION (\S+)", (ROOT / "CMakeLists.txt").read_text(), re.M)
    assert declared and declared[1] == wl_xeyes.__version__


def test_the_license_is_wl_xcons():
    xcon = next((p for p in (ROOT / "wl-xcon", ROOT.parent / "wl-xcon") if (p / "LICENSE").is_file()), None)
    if xcon is None:
        assert os.environ.get("WLXE_REQUIRE_XCON") != "1", "WLXE_REQUIRE_XCON=1 and no wl-xcon checkout"
        pytest.skip("no wl-xcon checkout beside or inside this repository")
    assert (ROOT / "LICENSE").read_bytes() == (xcon / "LICENSE").read_bytes()


def test_the_manifest_names_this_package():
    manifest = yaml.safe_load((ROOT / "wl.yaml").read_text())
    assert (manifest["slug"], manifest["visibility"]) == ("wl-xeyes", "public")


def test_the_file_list_is_not_empty():
    """The checks below pass on an empty list, so this one may not."""
    assert ROOT / "wl.yaml" in _files()


def test_no_file_holds_a_home_path_or_an_address():
    assert _matches(HOME_PATH) == []
    assert _matches(ADDRESS) == []


def test_no_file_holds_a_retired_navy():
    assert _matches(re.compile("|".join(RETIRED), re.I)) == []
