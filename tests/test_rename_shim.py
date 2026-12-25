"""The old package name `wl_xeyes`, kept for one release: it warns, and each module reached through it is `wl_xgaze`'s own."""

from __future__ import annotations

import subprocess
import sys

CODE = """
import warnings
with warnings.catch_warnings(record=True) as said:
    warnings.simplefilter("always")
    import wl_xeyes.live as old
    from wl_xeyes import rawvideo as old_video
assert [w.category for w in said] == [DeprecationWarning] and "import wl_xgaze" in str(said[0].message), said
import wl_xeyes
import wl_xgaze.live as new
import wl_xgaze.rawvideo as new_video
assert old is new and old_video is new_video
assert new.__spec__.name == new.__name__ == "wl_xgaze.live"
import wl_xgaze
assert wl_xeyes.__version__ == wl_xgaze.__version__
assert new.Tracker.WL_XEYES is new.Tracker.WL_XGAZE and new.Tracker(1).name == "WL_XGAZE"
"""


def test_the_old_name_warns_and_is_the_same_modules():
    run = subprocess.run([sys.executable, "-c", CODE], capture_output=True, text=True)
    assert run.returncode == 0, run.stderr
