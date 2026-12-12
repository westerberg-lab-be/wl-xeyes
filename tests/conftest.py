"""Finds wl-xcon, for the tests that run its code against ours.

The checkout is the one `WLXE_XCON` points at, or a folder `wl-xcon` inside this repository or beside it. Without
one those tests are skipped; with `WLXE_REQUIRE_XCON=1`, as in CI, that is a failure. It is read, never changed."""

from __future__ import annotations

import importlib
import os
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent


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
