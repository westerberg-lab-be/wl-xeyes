"""The old name of `wl_xgaze`, kept for one release (the PI's decision of 2026-12-23 to rename wl-xeyes to wl-xgaze).
Importing it warns once, with a DeprecationWarning.

Every `wl_xeyes.X` is the very module `wl_xgaze.X`, not a second copy, which would give every class a second identity: the
finder below answers each `wl_xeyes.` import by importing the `wl_xgaze.` module and handing that object back. As wl-xpreproc's
`wl_preproc` does it.

It goes once wl-xcon's tests, the one known importer (`tests/conftest.py` on its branch `rust-engine-build`), have switched."""

from __future__ import annotations

import importlib
import importlib.abc
import importlib.machinery
import sys
import warnings

import wl_xgaze as _new

warnings.warn(
    "wl_xeyes is renamed wl_xgaze: import wl_xgaze instead. This alias is kept for one release.",
    DeprecationWarning,
    stacklevel=2,
)

_OLD, _NEW = "wl_xeyes", "wl_xgaze"


class _Alias(importlib.abc.MetaPathFinder, importlib.abc.Loader):
    """Resolve `wl_xeyes.X` to the module object `wl_xgaze.X`."""

    def __init__(self) -> None:
        self._real_specs: dict[str, importlib.machinery.ModuleSpec | None] = {}

    def find_spec(self, fullname, path=None, target=None):
        if not fullname.startswith(_OLD + "."):
            return None
        return importlib.machinery.ModuleSpec(fullname, self)

    def create_module(self, spec):
        module = importlib.import_module(_NEW + spec.name[len(_OLD):])
        self._real_specs[spec.name] = module.__spec__
        return module

    def exec_module(self, module) -> None:
        # The import system set the alias's spec on the real module; put its own back.
        module.__spec__ = self._real_specs.pop(module.__spec__.name)


if not any(isinstance(finder, _Alias) for finder in sys.meta_path):
    sys.meta_path.insert(0, _Alias())


def __getattr__(name: str):
    return getattr(_new, name)
