"""Reads what `xeyes-retrack` made of a recording: `docs/contracts/improved.md`.

    again = improved.open("/the/storage/root/SESSION")         # the newest; or number=2
    good = again.rows[again.rows.left_fine_mark == Mark.GOOD]  # the same rows as live.bin's, under the same names
    print("\\n".join(again.check()) or "whole")

Only a folder named by its number alone is a result. `3.part` is what a killed program left, and is never opened."""

from __future__ import annotations

import json
from dataclasses import dataclass
from enum import IntEnum
from functools import cached_property
from pathlib import Path

import numpy as np

from wl_xeyes import files

FORMAT, FORMAT_VERSION = "xeyes-improved", 0
#: A mark beside those of `live.Mark`: the images that were kept do not say.
NOT_READ_AGAIN = 8


class Source(IntEnum):
    """What an eye's numbers in one row were read from."""

    NOTHING = 0
    VIDEO = 1
    PATCHES = 2


def numbers(storage: str | Path) -> list[int]:
    """Every whole re-read in a recording's storage folder, oldest first."""
    folder = Path(storage) / "improved"
    return sorted(int(p.name) for p in folder.iterdir() if p.name.isdecimal() and p.is_dir()) if folder.is_dir() else []


def open(storage: str | Path, number: int | None = None) -> Improved:
    """That re-read of a recording, or the newest. Raises `files.FormatError`."""
    there = numbers(storage)
    if not there or number is not None and number not in there:
        raise files.FormatError(f"{storage}: no re-read" + ("" if number is None else f" number {number}") + f"; there are {there}")
    folder = Path(storage) / "improved" / str(there[-1] if number is None else number)
    try:
        about = json.loads((folder / "improved.json").read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise files.FormatError(f"{folder}: no re-read's improved.json: {e}") from e
    if not isinstance(about, dict) or about.get("format") != FORMAT or about.get("version") != FORMAT_VERSION:
        raise files.FormatError(f"{folder}: not {FORMAT} version {FORMAT_VERSION}")
    return Improved(folder, about)


@dataclass(frozen=True)
class Improved:
    folder: Path
    about: dict  #: improved.json

    @cached_property
    def rows(self) -> np.recarray:
        """One row for each of `live.bin`'s, in its order and with its columns, and `left_source` and `right_source`."""
        return files._rows_of(self.folder / "rows.bin", files.dtype_of(self.about["rows"])).view(np.recarray)

    def check(self, session: files.Session | None = None) -> list[str]:
        """What is wrong, in words, every byte read; with `session`, also whether it was made from that recording as it is now."""
        wrong = files._sum_differs(self.folder / "rows.bin", self.about["closed"]["rows.bin"])
        if session is not None:
            if session.about["recording"] != self.about["recording"]:
                return [*wrong, "made from another recording"]
            wrong += files._sum_differs(session.folder / "live.bin", self.about["input"]["live.bin"])
        return wrong
