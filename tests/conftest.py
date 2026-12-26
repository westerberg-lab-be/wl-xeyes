"""Finds what is not this repository's own: wl-xcon, and the outside tools that some tests run.

**wl-xcon**, for the tests that run its code against ours. The checkout is the one `WLXE_XCON` points at, or a folder `wl-xcon` inside this repository or beside it. Without
one those tests are skipped; with `WLXE_REQUIRE_XCON=1`, as in CI, that is a failure. It is read, never changed.

**A tool** (`require_tool`) is one on the `PATH`. A test marked `kicad`, `ngspice` or `cargo` needs `kicad-cli`, `ngspice` or `cargo`. Without it
the test is skipped; with `WLXE_REQUIRE_TOOLS=1`, as before a commit and in CI's full check, that is a failure."""

from __future__ import annotations

import importlib
import os
import shutil
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent

#: Each marker, and the program that a test which carries it runs.
TOOLS = {"kicad": "kicad-cli", "ngspice": "ngspice", "cargo": "cargo"}


def require_tool(name: str) -> Path:
    """The program's path. Without it the test is skipped, or fails where `WLXE_REQUIRE_TOOLS=1`."""
    found = shutil.which(name)
    if found is None:
        if os.environ.get("WLXE_REQUIRE_TOOLS") == "1":
            pytest.fail(f"WLXE_REQUIRE_TOOLS=1 and no {name} on the PATH", pytrace=False)
        pytest.skip(f"no {name} on the PATH")
    return Path(found)


def pytest_configure(config: pytest.Config) -> None:
    for marker, tool in TOOLS.items():
        config.addinivalue_line("markers", f"{marker}: runs {tool}. Skipped without it; fails with WLXE_REQUIRE_TOOLS=1")


def pytest_runtest_setup(item: pytest.Item) -> None:
    for marker, tool in TOOLS.items():
        if item.get_closest_marker(marker):
            require_tool(tool)


@pytest.fixture(scope="session")
def xcon() -> Path:
    """wl-xcon's checkout, its package ready to import."""
    given = os.environ.get("WLXE_XCON")
    if given:
        found = Path(given).resolve()
        assert (found / "wl_xcon" / "eye.py").is_file(), f"WLXE_XCON={given} is no wl-xcon checkout"
    else:
        near = (ROOT / "wl-xcon", ROOT.parent / "wl-xcon")
        found = next((p for p in near if (p / "wl_xcon" / "eye.py").is_file()), None)
        if found is None:
            assert os.environ.get("WLXE_REQUIRE_XCON") != "1", "WLXE_REQUIRE_XCON=1 and no wl-xcon checkout"
            pytest.skip("no wl-xcon checkout inside or beside this repository, nor at WLXE_XCON")
    # First on the path: an installed wl-xcon would otherwise be the one tested.
    sys.path.insert(0, str(found))
    package = importlib.import_module("wl_xcon")
    assert found in Path(package.__file__).resolve().parents, f"{package.__file__} is not {found}'s"
    return found
