"""A recording read again by `xgaze-retrack`: the same finder gives the same numbers, what a re-read cannot know is marked, and
nothing that was recorded is ever touched, whatever is asked and wherever it is killed. The format is `docs/contracts/improved.md`.

The recordings are those of `tests/sessions.py`, made by `xgaze-track`, and golden ones."""

from __future__ import annotations

import fcntl
import json
import os
import resource
import shutil
import signal
import subprocess
import time
from dataclasses import replace
from pathlib import Path

import numpy as np
import pytest
import sessions
from pictures import ROOT, p1_at_peak, program, two_p1s

from wl_xgaze import files, improved, rawvideo, simeyes
from wl_xgaze.improved import NOT_READ_AGAIN, Source
from wl_xgaze.live import Mark
from wl_xgaze.rawvideo import Eye

IMAGES = 240
CONTRACT = ROOT / "docs" / "contracts" / "improved.md"
GOLDEN = ROOT / "tests" / "golden" / "files-v1"
EYES = ("left", "right")
#: What reading again decides, and so what must be the same when nothing changed.
AGAIN = ("fine_x", "fine_y", "coarse_x", "coarse_y", "fine_confidence", "coarse_confidence", "pupil_mm", "lid_upper_mm", "lid_lower_mm", "p1_x", "p1_y",
         "refused_fine_x", "refused_fine_y", "refused_coarse_x", "refused_coarse_y", "found_p1_x", "found_p1_y", "found_p1_height", "found_p1_sigma_px",
         "found_p1_misfit", "found_p4_x", "found_p4_y", "found_p4_height", "found_p4_sigma_px", "found_p4_misfit", "found_pupil_x", "found_pupil_y",
         "found_long_px", "found_short_px", "found_angle_rad", "found_noise_dn", "found_lid_upper_mm", "found_lid_lower_mm", "found_rays", "fine_mark",
         "coarse_mark", "judged_fine_mark", "judged_coarse_mark", "blink_padded")


@pytest.fixture(scope="module")
def ran(tmp_path_factory):
    """One recording with its whole video: in each eye a blink, a lost P4, a dropped image and a late one. Nobody changes it."""
    folder = tmp_path_factory.mktemp("recorded")
    sessions.two_eyes(folder, IMAGES)
    sessions.settings_file(folder, sessions.camera_file(folder))
    sessions.record(folder, "one")
    return folder


@pytest.fixture
def copied(ran, tmp_path):
    shutil.copytree(ran / "one", tmp_path / "one")
    shutil.copytree(ran / "storage", tmp_path / "storage")
    for path in ran.glob("*.toml"):
        shutil.copy(path, tmp_path)
    return tmp_path


def again(folder: Path, *more, session=None, storage=None, says=0, **how) -> subprocess.CompletedProcess:
    run = subprocess.run([program("xgaze-retrack"), session or folder / "one" / "xeyes" / "1", storage or folder / "storage" / "one" / "1", *map(str, more)],
                         capture_output=True, text=True, timeout=120, **how)
    assert run.returncode == says, run.stdout + run.stderr
    return run


def live_of(folder: Path) -> files.Session:
    return files.open(folder / "one" / "xeyes" / "1", folder / "storage")


def no_video(folder: Path, eye="*", but=()) -> None:
    """As if the video had been let go: files and their descriptions."""
    for path in (folder / "storage" / "one" / "1" / "video").glob(f"{eye}-*"):
        if path.name not in but:
            path.unlink()


def found(folder: Path, but=()) -> dict[str, tuple]:
    """Every file there, with its bytes and when it was last written, and every folder."""
    return {str(p.relative_to(folder)): (p.stat().st_mtime_ns, p.stat().st_ino, p.read_bytes()) if p.is_file() else None
            for p in sorted(folder.rglob("*")) if "improved" not in p.parts and p.name not in but}


def equal(a, b) -> np.ndarray:
    return (a == b) | (a != a) & (b != b)


# The same numbers ------------------------------------------------------------------------------------------


def test_a_re_read_with_the_same_settings_gives_the_same_numbers(copied):
    """From video bit for bit, late images and all; from patches, P1 and P4 within 0.002 px."""
    live = live_of(copied).rows
    again(copied)
    video = improved.open(copied / "storage" / "one" / "1")
    assert video.check(live_of(copied)) == [] and len(video.rows) == len(live) == IMAGES
    for eye in EYES:
        assert (video.rows[f"{eye}_source"] == np.where(live[f"{eye}_came"] == 1, Source.VIDEO, Source.NOTHING)).all()
        late = live[f"{eye}_fine_mark"] == Mark.LATE
        assert late.sum() == 1 and (live[f"{eye}_judged_fine_mark"][late] == Mark.GOOD).all()
        for name in AGAIN:
            now, was = video.rows[f"{eye}_{name}"], live[f"{eye}_{name}"]
            same = [a.tobytes() == b.tobytes() for a, b in zip(now, was, strict=True)]
            assert np.array_equal(~np.array(same), late) or all(same), name
        # The one that came late live is judged by what it shows, as the recorder itself noted.
        assert (video.rows[f"{eye}_fine_mark"] == live[f"{eye}_judged_fine_mark"]).all()
        assert {Mark.GOOD, Mark.BLINK, Mark.P4_LOST, Mark.NO_IMAGE} <= set(video.rows[f"{eye}_fine_mark"].tolist())
    for name in live.dtype.names:
        if name.split("_", 1)[-1] not in AGAIN:
            assert video.rows[name].tobytes() == live[name].tobytes(), name

    no_video(copied)
    again(copied)
    patches = improved.open(copied / "storage" / "one" / "1").rows
    for eye in EYES:
        assert not (patches[f"{eye}_source"] == Source.VIDEO).any()
        good = live[f"{eye}_judged_fine_mark"] == Mark.GOOD
        read = good & (patches[f"{eye}_fine_mark"] == Mark.GOOD)
        assert read.sum() == good.sum() > 100
        for name in ("found_p1_x", "found_p1_y", "found_p4_x", "found_p4_y"):
            assert np.abs(patches[f"{eye}_{name}"][read].astype(float) - live[f"{eye}_{name}"][read]).max() <= 0.002, name
        assert np.abs(patches[f"{eye}_found_p4_misfit"][read] / live[f"{eye}_found_p4_misfit"][read] - 1).max() < 0.01


def test_a_p1_that_was_believed_is_followed_live_and_read_again(tmp_path):
    """A second spot like P1 comes at image 10, with no P4 to tell them apart. Both programs must tell the finder that P1 was believed in the
    image before, or there is no signal from then on."""
    state, rng = simeyes.State(0.0, 0.0, 5.0, 3.6, -4.0, p4_snr=0.0), np.random.default_rng(5)
    lights = simeyes.light(sessions.CAMERA, simeyes.Eye(), state), two_p1s(sessions.CAMERA, simeyes.Eye(), state, 0.7)
    for eye in (Eye.LEFT, Eye.RIGHT):
        rawvideo.write(tmp_path / f"{eye.name.lower()}.ximg", (rawvideo.Record(
            eye, 1, 7000 + k, 100 + k, 40_000 + k * sessions.MS, 950_000, sessions.WIDE, sessions.HIGH, sessions.START_NS + k * sessions.MS,
            simeyes.expose(sessions.CAMERA, lights[k >= 10], rng).tobytes()) for k in range(40)))
    sessions.settings_file(tmp_path, sessions.camera_file(tmp_path))
    sessions.record(tmp_path, "one")
    again(tmp_path)
    for rows in (live_of(tmp_path).rows, improved.open(tmp_path / "storage" / "one" / "1").rows):
        for eye in EYES:
            assert len(rows) == 40 and (rows[f"{eye}_coarse_mark"] == Mark.GOOD).all()
            assert np.ptp(rows[f"{eye}_p1_x"]) < 0.5


def test_a_dim_p1_is_followed_in_the_patches_too(tmp_path):
    """Without full pixels and without P4 a spot is P1 only by its place in the image before, if that was believed: the re-read of patches must tell
    the finder so. Through one image that never came, no place is carried."""
    state, rng = simeyes.State(0.0, 0.0, 5.0, 3.6, -4.0, p4_snr=0.0), np.random.default_rng(6)
    peaks = [7000, 4000, 2300, 1400, 850, 520, 330, *[220] * 33]
    for eye in (Eye.LEFT, Eye.RIGHT):
        rawvideo.write(tmp_path / f"{eye.name.lower()}.ximg", (rawvideo.Record(
            eye, 1, 7000 + k, 100 + k, 40_000 + k * sessions.MS, 950_000, sessions.WIDE, sessions.HIGH, sessions.START_NS + k * sessions.MS,
            simeyes.expose(sessions.CAMERA, p1_at_peak(sessions.CAMERA, simeyes.Eye(), state, peak), rng).tobytes())
            for k, peak in enumerate(peaks) if (eye, k) != (Eye.RIGHT, 25)))
    sessions.settings_file(tmp_path, sessions.camera_file(tmp_path))
    sessions.record(tmp_path, "one")
    no_video(tmp_path)
    again(tmp_path)
    live, rows = live_of(tmp_path).rows, improved.open(tmp_path / "storage" / "one" / "1").rows
    for eye, there in (("left", 40), ("right", 25)):
        assert np.isfinite(live[f"{eye}_found_p1_x"]).sum() == there
        assert np.array_equal(np.isfinite(rows[f"{eye}_found_p1_x"]), np.isfinite(live[f"{eye}_found_p1_x"])), eye


def test_what_patches_cannot_say_is_marked_and_not_filled_in(copied):
    """The pupil, the lids and so coarse gaze are in no patch; a reflection that is not in its patch may have been elsewhere."""
    no_video(copied)
    again(copied)
    live, rows = live_of(copied).rows, improved.open(copied / "storage" / "one" / "1").rows
    for eye in EYES:
        source = rows[f"{eye}_source"]
        patched = source == Source.PATCHES
        assert patched.sum() > 100
        for name in ("coarse_x", "coarse_y", "pupil_mm", "lid_upper_mm", "lid_lower_mm", "refused_coarse_x", "found_pupil_x", "found_pupil_y", "found_long_px",
                     "found_short_px", "found_angle_rad", "found_noise_dn", "found_lid_upper_mm", "found_lid_lower_mm"):
            assert np.isnan(rows[f"{eye}_{name}"]).all(), name
        assert set(rows[f"{eye}_coarse_mark"][patched].tolist()) <= {NOT_READ_AGAIN, Mark.BLINK}
        unseen = (source == Source.NOTHING) & (live[f"{eye}_came"] == 1)
        assert unseen.any() and (rows[f"{eye}_fine_mark"][unseen] == NOT_READ_AGAIN).all()
        assert (rows[f"{eye}_fine_mark"][live[f"{eye}_came"] == 0] == Mark.NO_IMAGE).all()
        # Whether a number is there and its mark says good are one thing, as in live.bin.
        for signal in ("fine", "coarse"):
            assert (np.isfinite(rows[f"{eye}_{signal}_x"]) == (rows[f"{eye}_{signal}_mark"] == Mark.GOOD)).all()
        no_p4 = patched & np.isnan(rows[f"{eye}_found_p4_x"]) & (rows[f"{eye}_fine_mark"] != Mark.BLINK)
        assert set(rows[f"{eye}_fine_mark"][no_p4].tolist()) <= {NOT_READ_AGAIN, Mark.P1_LOST}


def test_a_spot_that_no_kept_pixel_shows_is_not_made_up(copied):
    """A patch of one gray has no P4, whatever the live row said."""
    no_video(copied)
    path = copied / "storage" / "one" / "1" / "patches.bin"
    stored = json.loads((path.parent / "storage.json").read_text())
    kept = np.fromfile(path, files.dtype_of(stored["patches"]))
    kept["left_p4"][:] = 30
    path.write_bytes(kept.tobytes())
    stored["closed"] = None  # its sum is another now
    (path.parent / "storage.json").write_text(json.dumps(stored))
    again(copied)
    rows = improved.open(path.parent).rows
    assert not (rows.left_fine_mark == Mark.GOOD).any() and (rows.right_fine_mark == Mark.GOOD).sum() > 100
    assert set(rows.left_fine_mark.tolist()) <= {NOT_READ_AGAIN, Mark.P4_LOST, Mark.BLINK, Mark.NO_IMAGE}
    assert (rows.left_fine_mark == NOT_READ_AGAIN).sum() > 100


def test_an_eye_whose_pupil_was_not_found_is_read_from_patches_too(copied):
    no_video(copied)
    path = copied / "one" / "xeyes" / "1" / "live.bin"
    about = json.loads((path.parent / "live.json").read_text())
    live = np.fromfile(path, files.dtype_of(about["rows"]))
    for name in ("pupil_x", "pupil_y", "long_px", "short_px", "angle_rad"):
        live[f"left_found_{name}"] = np.nan
    path.write_bytes(live.tobytes())
    about["closed"] = None
    (path.parent / "live.json").write_text(json.dumps(about))
    again(copied)
    rows = improved.open(copied / "storage" / "one" / "1").rows
    good = live["left_judged_fine_mark"] == Mark.GOOD
    read = good & np.isfinite(rows.left_found_p4_x)
    assert read.sum() >= 0.9 * good.sum()
    for name in ("p1_x", "p1_y", "p4_x", "p4_y"):
        assert np.abs(rows[f"left_found_{name}"][read].astype(float) - live[f"left_found_{name}"][read]).max() <= 0.002


def test_video_and_patches_in_one_recording_are_told_apart(copied):
    """As condensed video has it: the images around each loss are in the video, the rest in patches alone. And an image that has a row's
    pulse but came at another time of the camera's is not that row's."""
    storage, live, keep = copied / "storage" / "one" / "1", live_of(copied).rows, {}
    for eye, side in ((Eye.LEFT, "left"), (Eye.RIGHT, "right")):
        keep[side] = np.convolve(live[f"{side}_judged_fine_mark"] != Mark.GOOD, np.ones(21), "same") > 0
        path = storage / "video" / f"{side}-0001.ximg"
        records = [r for r in rawvideo.read(path) if keep[side][r.pulse - 100]]
        if side == "left":
            keep[side][records[2].pulse - 100] = False
            records[2] = replace(records[2], camera_ns=records[2].camera_ns + 1)
        path.unlink()
        rawvideo.write(path, records)
        about = json.loads(path.with_suffix(".json").read_text())
        del about["crc32"], about["bytes"]
        path.with_suffix(".json").write_text(json.dumps(about))
    again(copied)
    one = improved.open(storage)
    for eye in EYES:
        came, kept = live[f"{eye}_came"] == 1, keep[eye]
        assert (came & kept).sum() > 60 < (came & ~kept).sum()
        assert (one.rows[f"{eye}_source"] == np.where(~came, Source.NOTHING, np.where(kept, Source.VIDEO, Source.PATCHES))).all()
        assert (one.rows[f"{eye}_fine_mark"] == live[f"{eye}_judged_fine_mark"]).all()
        assert (one.rows[f"{eye}_blink_padded"] == live[f"{eye}_blink_padded"]).all() and live[f"{eye}_blink_padded"].any()
        good = one.rows[f"{eye}_fine_mark"] == Mark.GOOD
        number = np.where(live[f"{eye}_fine_mark"] == Mark.GOOD, live[f"{eye}_fine_x"], live[f"{eye}_refused_fine_x"])
        assert np.abs(one.rows[f"{eye}_fine_x"][good].astype(float) - number[good]).max() <= 0.004
        assert one.about["images"][eye] == {"came": int(came.sum()), "video": int((came & kept).sum()), "patches": int((came & ~kept).sum()),
                                            "nothing": 0, "video_of_no_row": int(eye == "left")}


def test_without_a_time_of_the_cameras_an_image_is_known_by_its_arrival(copied):
    """Then an image that has a row's pulse but arrived at another time is not that row's, as with another time of the camera's."""
    path = copied / "one" / "xeyes" / "1" / "live.bin"
    rows = np.fromfile(path, live_of(copied).rows.dtype)
    rows["left_camera_ns"][rows["left_came"] == 1] = rawvideo.CAMERA_TIME_UNKNOWN
    path.write_bytes(rows.tobytes())
    about = json.loads((path.parent / "live.json").read_text())
    about["closed"] = None
    (path.parent / "live.json").write_text(json.dumps(about))
    video = copied / "storage" / "one" / "1" / "video" / "left-0001.ximg"
    records = [replace(r, camera_ns=rawvideo.CAMERA_TIME_UNKNOWN) for r in rawvideo.read(video)]
    records[2] = replace(records[2], arrived_ns=records[2].arrived_ns + 1)
    video.unlink()
    rawvideo.write(video, records)
    said = json.loads(video.with_suffix(".json").read_text())
    del said["crc32"], said["bytes"]
    video.with_suffix(".json").write_text(json.dumps(said))
    again(copied)
    one = improved.open(copied / "storage" / "one" / "1")
    came = int((rows["left_came"] == 1).sum())
    assert one.about["images"]["left"] == {"came": came, "video": came - 1, "patches": 1, "nothing": 0, "video_of_no_row": 1}
    assert one.rows["left_source"][records[2].pulse - 100] == Source.PATCHES


def test_packed_video_is_read_alike(copied):
    again(copied)
    lab = copied / "lab"
    lab.mkdir()
    subprocess.run([program("xgaze-copy"), "--mark", lab], check=True, capture_output=True)
    subprocess.run([program("xgaze-copy"), "--from", copied / "storage" / "one" / "1", "--to", lab / "one" / "1"], check=True, capture_output=True)
    again(copied, storage=lab / "one" / "1")
    plain, packed = improved.open(copied / "storage" / "one" / "1"), improved.open(lab / "one" / "1")
    assert plain.rows.tobytes() == packed.rows.tobytes() and (packed.rows.left_source == Source.VIDEO).sum() == IMAGES - 1
    assert {Path(one["file"]).suffix for one in packed.about["input"]["video"]} == {".ximz"}
    # And here, where the video no longer is, it says where to go and leaves the older result alone.
    assert "lab's storage" in again(copied, says=1).stderr
    assert improved.numbers(copied / "storage" / "one" / "1") == [1]


def test_a_pulse_count_that_starts_over(ran, tmp_path):
    """Pulses come twice then, and each image finds its own row."""
    for side in EYES:
        rawvideo.write(tmp_path / f"{side}.ximg", (replace(r, pulse=r.pulse if r.pulse < 230 else r.pulse - 130) for r in rawvideo.read(ran / f"{side}.ximg")))
    sessions.settings_file(tmp_path, sessions.camera_file(tmp_path))
    sessions.record(tmp_path, "one")
    live = live_of(tmp_path).rows
    assert live.restarts.max() == 1 and len(np.unique(live.pulse)) < len(live) - 100
    again(tmp_path)
    rows = improved.open(tmp_path / "storage" / "one" / "1").rows
    for eye in EYES:
        assert (rows[f"{eye}_source"] == live[f"{eye}_came"]).all()
        for name in ("found_p1_x", "found_p4_x", "found_pupil_y", "judged_fine_mark", "judged_coarse_mark", "blink_padded"):
            assert equal(rows[f"{eye}_{name}"], live[f"{eye}_{name}"]).all(), name


def test_a_killed_recorders_files_are_read_as_far_as_they_go(copied):
    """No sums, no description of the last video file, and the last row, record and image cut."""
    (copied / "storage" / "one" / "1" / "video" / "left-0001.json").unlink()
    for path in (copied / "one" / "xeyes" / "1" / "live.json", copied / "storage" / "one" / "1" / "storage.json"):
        about = json.loads(path.read_text())
        about["closed"] = None
        path.write_text(json.dumps(about))
    for path in (copied / "one" / "xeyes" / "1" / "live.bin", copied / "storage" / "one" / "1" / "patches.bin", copied / "storage" / "one" / "1" / "video" / "left-0001.ximg"):
        with path.open("ab") as file:
            file.write(b"\0" * 100)
    whole = live_of(copied).rows
    run = again(copied)
    one = improved.open(copied / "storage" / "one" / "1")
    assert "never closed" in run.stdout and one.about["input"]["closed"] is False
    assert (one.rows.left_fine_mark == whole.left_judged_fine_mark).all()
    assert [v["cut_bytes"] for v in one.about["input"]["video"]] == [100, 0] and one.about["input"]["live.bin"]["cut_bytes"] == 100
    assert [v["sum_compared"] for v in one.about["input"]["video"]] == [False, True]


# Better settings --------------------------------------------------------------------------------------------


def test_better_settings_are_used_throughout_and_written_down(copied):
    live = live_of(copied).rows
    path = copied / "better.toml"
    path.write_text((copied / "settings.toml").read_text().replace("number = 14", "number = 77\np4_min_snr = 1000"), encoding="utf-8")
    again(copied, "--settings", path)
    one = improved.open(copied / "storage" / "one" / "1")
    assert (one.rows.settings == 77).all() and not (one.rows.left_fine_mark == Mark.GOOD).any()
    lost = one.rows.left_fine_mark == Mark.P4_LOST
    assert lost.sum() > 100 and np.isfinite(one.rows.left_refused_fine_x[lost]).sum() > 100, "refused, and still there to see"
    # Coarse is as it was; but without a P4, a lid that rested over part of the pupil is a blink again (XY-020).
    differ = one.rows.left_coarse_mark != live.left_judged_coarse_mark
    assert (live.left_judged_coarse_mark[differ] == Mark.PUPIL_LOST).all() and (live.left_judged_fine_mark[differ] == Mark.GOOD).all()
    assert (one.rows.left_coarse_mark[differ] == Mark.BLINK).all()
    settings = one.about["settings"]
    assert settings["from"] == "a file" and settings["number"] == 77 and settings["left"]["p4_min_snr"] == 1000
    assert settings["file"] == "better.toml" and str(copied) not in json.dumps(one.about), "a machine's path is in no file"
    other = copied / "other.toml"
    other.write_text(f'camera = "{sessions.camera_file(copied, 416, 416).name}"\n', encoding="utf-8")
    assert "another left camera" in again(copied, "--settings", other, says=1).stderr
    assert "unknown: p4_min" in again(copied, "--settings", _with(copied, "p4_min = 3"), says=1).stderr
    assert improved.numbers(copied / "storage" / "one" / "1") == [1]


def _with(folder: Path, line: str) -> Path:
    path = folder / "wrong.toml"
    path.write_text(f'camera = "{sessions.camera_file(folder).name}"\n{line}\n', encoding="utf-8")
    return path


def test_a_change_during_the_recording_is_made_again_where_it_was(copied):
    """From pulse 220 on no P4 is bright enough, first in the left eye alone. The rows' settings number says it too."""
    session = copied / "one" / "xeyes" / "1"
    about = json.loads((session / "live.json").read_text())
    live = np.fromfile(session / "live.bin", files.dtype_of(about["rows"]))
    live["settings"] = np.where(live["pulse"] < 220, 14, np.where(live["pulse"] < 300, 15, 16))
    (session / "live.bin").write_bytes(live.tobytes())
    run = int(live["run"][0])
    (session / "settings.jsonl").write_text("".join(json.dumps({
        "lab_ns": 1, "run": run, "pulse": pulse, "setting": "p4_min_snr", "eye": eye, "was": 8, "is": to, "who": "x", "number": number}) + "\n"
        for pulse, eye, to, number in ((220, "left", 1000, 15), (300, "left", 8, 16), (300, "right", 1000, 16))))
    about["closed"] = None
    (session / "live.json").write_text(json.dumps(about))
    again(copied)
    one = improved.open(copied / "storage" / "one" / "1")
    good = {eye: one.rows[f"{eye}_fine_mark"] == Mark.GOOD for eye in EYES}
    was = {eye: live[f"{eye}_judged_fine_mark"] == Mark.GOOD for eye in EYES}
    pulse = one.rows.pulse
    # The left eye is good again from 301 on: after a gap the first value waits for the next to agree (weakness A8).
    assert (good["left"] == was["left"] & ((pulse < 220) | (pulse > 300))).all() and (good["right"] == was["right"] & (pulse < 300)).all()
    assert [c["number"] for c in one.about["settings"]["changes"]] == [15, 16, 16]
    # A change that was lost is said, and not guessed.
    (session / "settings.jsonl").write_text("")
    assert "settings number 15" in again(copied, says=1).stderr
    again(copied, "--settings", copied / "settings.toml")


# What was recorded is never touched ---------------------------------------------------------------------------


def test_the_live_file_is_never_touched(copied):
    """Nor anything else that was recorded: no byte, no time, no file more or less, with every way to ask, also with nothing to write to."""
    before = found(copied, but=("wrong.toml", "better.toml"))
    storage = copied / "storage" / "one" / "1"
    again(copied)
    again(copied, "--settings", copied / "settings.toml")
    again(copied, "--settings", copied / "nowhere.toml", says=1)
    again(copied, session=storage, storage=copied / "one" / "xeyes" / "1", says=1)
    again(copied, "--force", says=2)
    assert found(copied) == before
    # Nor could it be: everything but `improved/` may be read and no more.
    paths = [p for p in [copied, *copied.rglob("*")] if "improved" not in p.parts]
    for path in sorted(paths, reverse=True):
        path.chmod(0o555 if path.is_dir() else 0o444)
    try:
        again(copied)
    finally:
        for path in sorted(paths):
            path.chmod(0o755 if path.is_dir() else 0o644)
    assert improved.numbers(storage) == [1, 2, 3]
    if os.geteuid() == 0:
        return  # whom no mode stops
    # On a storage where nothing may be made, it says so.
    shutil.rmtree(storage / "improved")
    storage.chmod(0o555)
    try:
        assert "improved" in again(copied, says=1).stderr
    finally:
        storage.chmod(0o755)
    after = found(copied)
    assert after == before


def test_each_re_read_gets_its_own_number(copied):
    storage = copied / "storage" / "one" / "1"
    for _ in range(2):
        again(copied)
    first = (storage / "improved" / "1" / "rows.bin").stat().st_mtime_ns
    (storage / "improved" / "7.part").mkdir()  # what a killed one left: its number is not used again
    again(copied)
    assert improved.numbers(storage) == [1, 2, 8] and improved.open(storage).about["number"] == 8
    assert (storage / "improved" / "1" / "rows.bin").stat().st_mtime_ns == first
    with pytest.raises(files.FormatError, match="no re-read number 7"):
        improved.open(storage, 7)
    # One that was damaged since, or is of a recording that was, says so.
    second, live = storage / "improved" / "2" / "rows.bin", copied / "one" / "xeyes" / "1" / "live.bin"
    assert improved.open(storage, 2).check(live_of(copied)) == []
    for path, whose in ((second, "rows.bin"), (live, "live.bin")):
        was = path.read_bytes()
        path.write_bytes(was[:-1] + bytes([was[-1] ^ 1]))
        wrong = improved.open(storage, 2).check(live_of(copied))
        assert len(wrong) == 1 and whose in wrong[0], wrong
        path.write_bytes(was)
    # Two at once, each with its own.
    here = [subprocess.Popen([program("xgaze-retrack"), copied / "one" / "xeyes" / "1", storage], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
            for _ in range(2)]
    said = [(one.communicate(timeout=60)[1], one.returncode) for one in here]
    assert all(code == 0 or "right now" in text for text, code in said) and len(improved.numbers(storage)) in (4, 5)


def test_killed_anywhere_it_leaves_no_result(copied):
    """Wherever it is killed, what has a number alone is whole, and what was recorded is as it was."""
    storage, before = copied / "storage" / "one" / "1", found(copied)
    start = time.perf_counter()
    again(copied)
    took, killed = time.perf_counter() - start, 0
    for part in np.tile(np.linspace(0.02, 0.99, 12), 5):
        if killed >= 12:
            break
        one = subprocess.Popen([program("xgaze-retrack"), copied / "one" / "xeyes" / "1", storage], stdout=subprocess.DEVNULL)
        time.sleep(took * part)
        one.send_signal(signal.SIGKILL)
        killed += one.wait() == -signal.SIGKILL
        for number in improved.numbers(storage):
            assert improved.open(storage, number).check(live_of(copied)) == []
    left = {p.name for p in (storage / "improved").iterdir()}
    assert killed >= 12 and any(name.endswith(".part") for name in left) and found(copied) == before
    assert live_of(copied).check() == [], "and a recording's own check is not troubled by it"
    again(copied)


def test_a_full_drive_ends_it_without_a_result(copied):
    """And without a half one: what it made itself is taken away."""
    before = found(copied)
    run = again(copied, says=1, preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_FSIZE, (40_000, 40_000)))
    assert "rows.bin" in run.stderr and list((copied / "storage" / "one" / "1" / "improved").iterdir()) == [] and found(copied) == before


# What it refuses ------------------------------------------------------------------------------------------------


@pytest.mark.parametrize("file", ["one/xeyes/1/live.bin", "storage/one/1/patches.bin", "storage/one/1/video/right-0001.ximg"])
def test_a_damaged_file_is_named_and_gives_no_result(copied, file):
    path = copied / file
    data = bytearray(path.read_bytes())
    data[-1000] ^= 1
    path.write_bytes(data)
    assert f"{path.name}: damaged" in again(copied, says=1).stderr and improved.numbers(copied / "storage" / "one" / "1") == []


def test_folders_of_two_recordings_are_refused(copied):
    path = copied / "storage" / "one" / "1" / "storage.json"
    stored = json.loads(path.read_text())
    path.write_text(json.dumps(stored | {"recording": "0123456789abcdef"}))
    assert "two different recordings" in again(copied, says=1).stderr


@pytest.mark.parametrize("how", sessions.OTHER_VERSIONS)
@pytest.mark.parametrize("file", ["live.json", "storage.json"])
def test_retrack_refuses_another_version(tmp_path, file, how):
    """Version 2's files have other columns and other rules. Nothing is read, and nothing is left."""
    session, storage = shutil.copytree(GOLDEN / "1000" / "xeyes" / "1", tmp_path / "session"), shutil.copytree(GOLDEN / "storage" / "1000" / "1", tmp_path / "storage")
    path = {"live.json": session, "storage.json": storage}[file] / file
    was = path.read_bytes()
    sessions.of_another_version(path, how)
    assert f"{file}: not xeyes-{'files' if file == 'live.json' else 'storage'} version 1" in again(tmp_path, session=session, storage=storage, says=1).stderr
    assert not (storage / "improved").exists()
    path.write_bytes(was)
    again(tmp_path, session=session, storage=storage)  # it was the version, and nothing else
    assert improved.numbers(storage) == [1]


@pytest.mark.parametrize("version", [1.5, True, "1", None])
@pytest.mark.parametrize("file", ["live.json", "storage.json"])
def test_retrack_refuses_a_version_that_is_no_whole_number(tmp_path, file, version):
    """1.5 and true were taken for 1."""
    session, storage = shutil.copytree(GOLDEN / "1000" / "xeyes" / "1", tmp_path / "session"), shutil.copytree(GOLDEN / "storage" / "1000" / "1", tmp_path / "storage")
    path = {"live.json": session, "storage.json": storage}[file] / file
    path.write_text(json.dumps(json.loads(path.read_text()) | {"version": version}))
    assert f"{file}: not xeyes-" in again(tmp_path, session=session, storage=storage, says=1).stderr
    assert not (storage / "improved").exists()


def test_a_recording_that_is_being_made_or_copied_is_left_alone(copied):
    storage = copied / "storage" / "one" / "1"
    for how, said in ((fcntl.LOCK_SH, "being made"), (fcntl.LOCK_EX, "xgaze-copy")):
        fd = os.open(storage, os.O_RDONLY)
        try:
            fcntl.flock(fd, how)
            assert said in again(copied, says=1).stderr
        finally:
            os.close(fd)
    assert improved.numbers(storage) == []


def test_missing_video_is_said(copied):
    """A description without its video: read from patches, and written down."""
    (copied / "storage" / "one" / "1" / "video" / "left-0001.ximg").unlink()
    assert "left-0001: not there" in again(copied).stdout
    one = improved.open(copied / "storage" / "one" / "1")
    assert one.about["input"]["not_there"] == ["video/left-0001"] and (one.rows.left_source != Source.VIDEO).all()
    assert (one.rows.right_source == Source.VIDEO).any()


# The contract ----------------------------------------------------------------------------------------------------


def test_the_golden_recordings_are_read_and_the_contract_holds(tmp_path):
    """Their video is cut to the first images and their patches to the first half second: the rest is marked, not filled in."""
    for rate in ("500", "1000"):
        shutil.copytree(GOLDEN / "storage" / rate / "1", tmp_path / rate / "1")
        again(tmp_path, session=GOLDEN / rate / "xeyes" / "1", storage=tmp_path / rate / "1")
        one, live = improved.open(tmp_path / rate / "1"), files.open(GOLDEN / rate / "xeyes" / "1").rows
        assert one.check() == [] and len(one.rows) == len(live)
        assert (one.rows.left_source == Source.PATCHES).sum() > 100 and (one.rows.left_fine_mark == NOT_READ_AGAIN).sum() > 500
        both = (one.rows.left_fine_mark == Mark.GOOD) & (live.left_fine_mark == Mark.GOOD)
        assert both.sum() > 100
        # They were recorded by the finder that fitted P1 as a round bell only; it is fitted as a square too since (XY-037).
        assert np.abs(one.rows.left_fine_x[both].astype(float) - live.left_fine_x[both]).max() <= 0.010
    text = CONTRACT.read_text(encoding="utf-8")
    assert f"{one.about['rows']['bytes']} bytes a row" in text
    for word in (*one.about, *one.about["input"], "left_source", "right_source"):
        assert f"`{word}`" in text, word
    for number, meaning in enumerate(one.about["sources"]):
        assert f"{number} {meaning.split(':')[0]}" in text
    by_name = {c["name"]: c["means"] for c in one.about["rows"]["columns"]}
    assert by_name["mid_ns"].startswith("as in live.bin") and "as read again" in by_name["left_fine_x"]
