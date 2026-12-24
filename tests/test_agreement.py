"""C++, which runs in a session, says what the numpy judge says, picture by picture."""

from __future__ import annotations

import math
import subprocess
from dataclasses import replace

import numpy as np
import pytest
from pictures import UM, camera, look, p1_at_peak, program, settings_text, sizes, smeared, two_p1s

from wl_xeyes import simeyes, simmotion
from wl_xeyes.finder import Settings
from wl_xeyes.live import Mark
from wl_xeyes.simeyes import Eye, Lashes, LidGlint, State, Tear
from wl_xeyes.validity import Limits

RUN = 100  # pictures in a row, but for one whole blink


def _everything(cam, runs, rng):
    """Short runs out of a 60 s trace, half of them where the lid moves, and the first of those a whole
    blink; each run with its own pupil, P4, iris and dirt. Between runs the eye jumps, so the rule against
    jumps is used as well."""
    # First what the trace never shows: no P1 at all, and lids so near shut that no pupil can be traced.
    level = Eye(p1_from_pupil_mm=(-0.5, 0.1), p4_from_pupil_mm=(0.35, -0.1))
    for k in range(40):
        eye = Eye(p1_over_p4=0.0) if k < 10 else level
        lid = 0.75 if k > 30 else 3.6
        yield simeyes.render(cam, eye, State(0.0, 0.0, 7.0, lid, -lid), rng)[0]
    # P1 as a sharp lamp die makes it: a square, fitted as one (XY-037).
    square = Eye(p1_square_um=68.0, p1_sigma_um=15.0)
    for k in range(12):
        yield simeyes.render(cam, square, State(0.04 * k, 0.03 * k, 5.0, 3.6, -4.0), rng)[0]
    # The eye turning during the exposure: P1 and P4 are streaks, the last too long for P4.
    for degrees in (0.4, 0.7, 1.0, 1.3, 1.7):
        for turn in (0.3, 1.4, 2.6):
            over = degrees * math.cos(turn), degrees * math.sin(turn)
            yield simeyes.expose(cam, smeared(cam, Eye(), State(over[0], over[1], 5.0, 3.6, -4.0), over), rng)
    # The same length, at rest: no streak.
    for _ in range(2):
        yield simeyes.expose(cam, smeared(cam, Eye(), State(0.0, 0.0, 5.0, 3.6, -4.0), (0.9, 0.0)), rng)
    # Two spots like P1 and no P4, after nothing; then with P4. Then one alone, both, and both with one P4 between them.
    yield np.zeros((cam.height_px, cam.width_px), np.uint8)
    far = Eye(p1_from_pupil_mm=(1.2, 0.0))  # so that neither lies where P1 was
    for k in range(10):
        yield simeyes.expose(cam, two_p1s(cam, far, State(0.0, 0.0, 5.0, 3.6, -4.0, p4_snr=0.0 if k < 6 else 45.0), 0.7), rng)
    for k in range(9):
        state = State(0.0, 0.0, 5.0, 3.6, -4.0, p4_snr=0.0 if k < 6 else 45.0)
        yield simeyes.expose(cam, simeyes.light(cam, far, state) if k < 3 else two_p1s(cam, far, state, 0.7 if k < 6 else 0.4), rng)
    # Two so near that they are one long spot, at rest; and more streaks than are fitted.
    for apart in (0.06, 0.06, 0.08, 0.1):
        yield simeyes.expose(cam, two_p1s(cam, Eye(), State(0.0, 0.0, 5.0, 3.6, -4.0), apart), rng)
    # P1 and another in one patch of full pixels, longer than round and not, and a third spot: beside P4, and where P1 was seen before.
    level = State(0.0, 0.0, 5.0, 3.6, -4.0)
    for apart, turn in ((0.18, 0.0), (0.18, 0.8), (0.25, 0.4)):
        for snr in (45.0, 0.0):
            state = replace(level, p4_snr=snr)
            three = two_p1s(cam, Eye(), state, apart, turn) + two_p1s(cam, Eye(), state, 0.8, turn + 2, both=False) - simeyes.light(
                cam, Eye(p1_over_p4=0.0), state)
            for light in (simeyes.light(cam, Eye(), state), three, three):
                yield simeyes.expose(cam, light, rng)
    # More patches of full pixels than are looked at.
    crowd = simeyes.light(cam, Eye(), level)
    for k in range(9):
        (rows, columns), spot = simeyes.spot(crowd.shape, 140 + 20 * k, 130.0, 40 / cam.um_per_px)
        crowd[rows, columns] += 7000 / cam.dn_per_e * spot / spot.max()
        if k > 6:
            yield simeyes.expose(cam, crowd, rng)
    many = smeared(cam, Eye(), State(0.4, 0.0, 5.0, 3.6, -4.0), (0.9, 0.0))
    for k in range(5):
        for part in range(12):
            (rows, columns), spot = simeyes.spot(many.shape, 170 + 16 * k + 0.25 * part, 150.0, 40 / cam.um_per_px)
            many[rows, columns] += 600 / cam.dn_per_e * spot / spot.max()
    yield simeyes.expose(cam, many, rng)
    # P1 too dim to fill a pixel: with P4, without it, dimmer than can be told, and gone with P4 in view.
    for peak, snr in ((7000, 45), (300, 45), (7000, 45), (3600, 45), (1900, 0), (1000, 0), (520, 45), (300, 45), (200, 45), (150, 45), (150, 0),
                      (145, 0), (110, 0), (150, 0), (150, 90), (41, 90), (41, 90)):
        yield simeyes.expose(cam, p1_at_peak(cam, Eye(), State(0.5, 0.2, 5.0, 3.6, -4.0, p4_snr=float(snr)), peak), rng)
    trace = simmotion.trace(60.0, 1000, rng)
    lid = np.array([s.lid_upper_mm for s in trace])
    moving = np.flatnonzero(lid[: -2 * RUN] < simmotion.LID_UPPER_MM)
    for run in range(runs):
        start = int(rng.choice(moving)) if run % 2 else int(rng.integers(len(trace) - RUN))
        eye = Eye(texture_seed=10 * (run % 5))
        size, snr = (5.0 if run == 1 else rng.uniform(1.8, 7.0)), float(rng.choice([4, 8, 24, 45, 90]))
        extras = (
            LidGlint(rng.uniform(-2, 2), rng.uniform(0.2, 1.5), rng.uniform(25, 60)),
            Tear(rng.uniform(-1.5, 1.5), rng.uniform(0.1, 1.2)), Lashes(seed=run),
        )[: run % 4]
        if run == 1:
            start = int(moving[np.flatnonzero(np.diff(moving) > 1)[0] + 1])  # the second blink's first picture
        for state in trace[start : start + (3 * RUN if run == 1 else RUN)]:
            yield simeyes.render(cam, eye, replace(state, pupil_mm=size, p4_snr=snr), rng, extras)[0]


def _same(a, b, limit, relative=False):
    """Both there and this near each other, or both not there."""
    a, b = np.atleast_1d(a), np.atleast_1d(b)
    near = limit * np.abs(b) if relative else limit
    return bool(np.all((np.isnan(a) & np.isnan(b)) | (np.abs(a - b) <= near)))


@sizes
def test_cpp_agrees_with_the_judge(full):
    cam = camera(440, 400)
    pictures = list(_everything(cam, 30 if full else 6, np.random.default_rng(0)))
    theirs, ours = look(pictures, "cpp"), look(pictures, "numpy")
    seen = set()
    assert any(f.p1_too_dim for f in ours[0]) and any(f.p1_two for f in ours[0])
    for k, (f, g, i, j) in enumerate(zip(theirs[0], ours[0], theirs[1], ours[1], strict=True)):
        assert (i.fine_mark, i.coarse_mark) == (j.fine_mark, j.coarse_mark), k
        seen |= {i.fine_mark, i.coarse_mark}
        assert (f.rays_used, f.p1_dim, f.p1_two, f.p1_too_dim) == (g.rays_used, g.p1_dim, g.p1_two, g.p1_too_dim), k
        for name in ("pupil", "p1", "p4"):
            assert _same(getattr(f, name), getattr(g, name), 0.002), (k, name)
        for name in ("p1_smear_px", "p4_smear_px", "p4_stretch_px"):
            assert _same(getattr(f, name), getattr(g, name), 0.005), (k, name)
        for name in ("axes_px", "lid_upper_mm", "lid_lower_mm"):
            assert _same(getattr(f, name), getattr(g, name), 0.005, relative=True), (k, name)
        for name in ("angle_rad", "p1_height", "p1_sigma_px", "p1_misfit", "p4_height", "p4_sigma_px", "p4_misfit",
                     "noise_dn"):
            assert _same(getattr(f, name), getattr(g, name), 1e-4, relative=True), (k, name)
        for name in ("fine", "coarse", "fine_confidence", "coarse_confidence", "pupil_mm"):
            assert _same(getattr(i, name), getattr(j, name), 0.002), (k, name)
    assert {Mark.GOOD, Mark.BLINK, Mark.P1_LOST, Mark.P4_LOST, Mark.PUPIL_LOST, Mark.NOT_BELIEVABLE} <= seen


def test_they_agree_with_other_settings_at_another_scale(tmp_path):
    """Every setting and every limit away from its default, read from a file."""
    settings = Settings(
        shrink=3, p4_search_mm=0.25, p4_patch_mm=0.27, p1_reach_mm=2.5, p4_model=(0.46, -0.6, 0.01, 0.1, -0.01, -0.6),
        fit_steps=5, pupil_rays=48, p1_patch_mm=0.45, full_dn=245, p1_full_mm=(0.08, 0.5), spot_sigma_mm=0.04,
        pupil_mm=(1.2, 8.0), edge_miss_mm=0.04, edge_part=0.35,
    )
    limits = Limits(
        p4_min_snr=10.0, p4_widest_mm=0.05, p4_narrowest_mm=0.012, p4_longest_mm=0.013, p4_worst_misfit=2.0, p4_edge_mm=0.2, p4_from_p1_mm=0.5, p1_widest_mm=0.055,
        p1_worst_misfit=6.0, speed_mm_per_ms=0.1, lid_drop=0.2, lid_drop_ms=12.0, covered=0.2, blink_ends_ms=6.0,
        blink_longest_ms=60.0,
    )
    assert all(getattr(settings, k) != v for k, v in vars(Settings()).items())
    assert all(getattr(limits, k) != v for k, v in vars(Limits()).items())
    cam = camera(520, 480, 23.0)
    pictures = list(_everything(cam, 2, np.random.default_rng(1)))
    args = dict(um=23.0, rate_hz=500.0, settings=settings, limits=limits, tmp=tmp_path)
    theirs, ours = look(pictures, "cpp", **args), look(pictures, "numpy", **args)
    for f, g, i, j in zip(theirs[0], ours[0], theirs[1], ours[1], strict=True):
        assert (i.fine_mark, i.coarse_mark) == (j.fine_mark, j.coarse_mark)
        assert all(_same(getattr(f, name), getattr(g, name), 0.002) for name in ("pupil", "p1", "p4"))
    assert len({i.fine_mark for i in theirs[1]}) > 1
    assert look(pictures[:20], "cpp", um=23.0)[0] != theirs[0][:20]


@pytest.mark.parametrize("text, says", [
    ("shrink = 2.5", "line 1"), ("\nshrnk = 4", "line 2: no setting called shrnk"), ("covered 0.2", "no `=`"),
    ("pupil_mm = 3", "wrong count"), ("covered = high", "line 1"), ("covered = 0.2 0.3", "not a number"),
    ("covered = 2", "under 1"),
])
def test_a_settings_file_that_is_wrong_is_refused(tmp_path, text, says):
    file = tmp_path / "settings.toml"
    file.write_text(text + "\n", encoding="utf-8")
    run = subprocess.run(
        [program("xeyes-find"), "--width", "100", "--height", "100", "--um-per-px", str(UM), "--settings", file],
        input=b"", capture_output=True,
    )
    assert run.returncode == 1 and says in run.stderr.decode()


def test_a_picture_cut_short_is_an_error_not_a_row():
    command = [program("xeyes-find"), "--width", "100", "--height", "80", "--um-per-px", "30"]
    run = subprocess.run(command, input=bytes(8000 + 100), capture_output=True, text=False)
    assert run.returncode == 1 and b"cut short" in run.stderr and len(run.stdout.splitlines()) == 2
    assert "shrink = 4\n" in settings_text(Settings())
    assert math.isnan(float(run.stdout.splitlines()[1].split(b",")[0]))
