"""A camera's numbers come from its file, and a file that is wrong is refused by name."""

from __future__ import annotations

from dataclasses import FrozenInstanceError
from pathlib import Path

import pytest

from wl_xeyes import cameras

EXAMPLE = Path(__file__).resolve().parent.parent / "cameras" / "example.toml"


def test_the_example_is_the_designs_and_says_it_is_no_choice():
    first = EXAMPLE.read_text(encoding="utf-8").splitlines()[0]
    assert first.startswith("#") and "example" in first.lower() and "not a choice" in first.lower()
    assert cameras.load(EXAMPLE) == cameras.Camera(
        "example", 800, 620, 9, 30.0, 1000, 0.95, 8, 4.7, 19557, 0.1, 0.20, 35, 25
    )


def test_a_camera_cannot_be_changed_once_read():
    with pytest.raises(FrozenInstanceError):
        cameras.load(EXAMPLE).um_per_px = 34.0


def test_an_images_way_here_is_stated_once_it_is_measured(tmp_path):
    """Left out, as in the example, no time can be promised: so its absence is told apart from 0."""
    assert cameras.load(EXAMPLE).image_delay_ms is None
    (tmp_path / "measured.toml").write_text(EXAMPLE.read_text(encoding="utf-8") + "\nimage_delay_ms = [0, 1.15]\n", encoding="utf-8")
    assert cameras.load(tmp_path / "measured.toml").image_delay_ms == (0.0, 1.15)


@pytest.mark.parametrize("given", ["1.1", "[1.1]", "[1, 2, 3]", "[1.2, 1.1]", "[-0.1, 1.1]", "[nan, 1]", "[1, 1000]", '["1", "2"]',
                                   "[true, 2]"])
def test_a_way_here_that_is_none_is_refused(tmp_path, given):
    (tmp_path / "wrong.toml").write_text(EXAMPLE.read_text(encoding="utf-8") + f"\nimage_delay_ms = {given}\n", encoding="utf-8")
    with pytest.raises(ValueError, match="image_delay_ms is .*, not two numbers of ms"):
        cameras.load(tmp_path / "wrong.toml")


@pytest.mark.parametrize("old, new, says", [
    ("um_per_px = 30.0", "", "missing: um_per_px"),
    ("bits = 8", "bits = 8\nblack = 3", "unknown: black"),
    ("width_px = 800", "width_px = 800.5", "width_px is 800.5, not int"),
    ("bits = 8", "bits = true", "bits is True, not int"),
    ("read_noise_e = 4.7", "read_noise_e = -4.7", "read_noise_e is -4.7, not above zero"),
    ("dn_per_e = 0.1", "dn_per_e = nan", "dn_per_e is nan, not above zero"),
    ('name = "example"', "name = 7", "name is 7, not str"),
])
def test_a_wrong_file_is_refused_by_name(tmp_path, old, new, says):
    text = EXAMPLE.read_text(encoding="utf-8")
    assert old in text
    wrong = tmp_path / "wrong.toml"
    wrong.write_text(text.replace(old, new), encoding="utf-8")
    with pytest.raises(ValueError, match=says.replace("(", r"\(")):
        cameras.load(wrong)
