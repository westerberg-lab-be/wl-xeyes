"""Simulated pictures of one eye, with the truth beside each. The finder is judged by these.

Ours, from the dual-Purkinje spike's clean-room model (`CLEANROOM.md` names it) and published papers.

**Axes.** Pixels: x right, y down, a pixel's center at an integer. Gaze: `az_deg` is positive to the
subject's own right, `el_deg` is positive up. **The camera faces the subject and its picture is not
mirrored, so looking right moves everything to the picture's left.** Distances ending `_mm` or `_um`
are at the eye, in the plane that faces the camera. Light is in electrons until the last step.
"""

from __future__ import annotations

import functools
import math
from dataclasses import dataclass, replace

import numpy as np

from wl_xgaze import reach
from wl_xgaze.cameras import Camera


@dataclass(frozen=True)
class Eye:
    """What one eye looks like, and how far each part moves for one degree. ASSUMED unless said."""

    #: P1 − P4, P4 and the pupil's center, mm for 1 degree. The first two: Wu et al. 2023, people.
    gain_mm_per_deg: float = 0.144
    p4_mm_per_deg: float = 0.235
    pupil_mm_per_deg: float = 0.180
    #: P1's height over P4's, at `USUAL_SNR`. P1 does not dim when `State.p4_snr` is lower.
    p1_over_p4: float = 80.0
    p4_sigma_um: float = 32.0
    p1_sigma_um: float = 40.0
    #: P1 as the lamp's die makes it when sharp: a square this wide, blurred by `p1_sigma_um`, its plateau P1's height;
    #: 0 for a round bell (XY-037).
    p1_square_um: float = 0.0
    #: Electrons in each pixel of the dark pupil: 20 electrons of noise.
    pupil_level_e: float = 380.0
    #: Looking straight ahead, mm right and down of the pupil's center (the spike, from a published figure).
    p4_from_pupil_mm: tuple[float, float] = (0.567, -0.405)
    p1_from_pupil_mm: tuple[float, float] = (-0.162, 0.826)
    #: The spike's levels of iris and skin. The white of the eye is drawn as skin.
    iris_level_e: float = 750.0
    skin_level_e: float = 1050.0
    iris_texture_e: float = 80.0
    skin_texture_e: float = 60.0
    iris_radius_mm: float = 5.35
    pupil_blur_um: float = 24.0
    lid_blur_um: float = 32.0
    #: The lids meet this far to each side of the straight-ahead pupil, and this far below it.
    lid_half_width_mm: float = 15.0
    lid_corner_below_mm: float = 1.0
    #: How far from the cornea's center P1 can be (the camera study, §7.1).
    cornea_edge_deg: float = 49.0
    texture_seed: int = 0

    @classmethod
    def macaque(cls) -> Eye:
        """A macaque's eye: the three movements are 0.85 of a person's (ASSUMED, as in the spike)."""
        person = cls()
        return replace(
            person,
            gain_mm_per_deg=0.85 * person.gain_mm_per_deg,
            p4_mm_per_deg=0.85 * person.p4_mm_per_deg,
            pupil_mm_per_deg=0.85 * person.pupil_mm_per_deg,
        )


#: P4's usual brightness, as `State.p4_snr` (the spike, §7b.8).
USUAL_SNR = 45.0


@dataclass(frozen=True)
class State:
    """One eye at one instant.

    The lids are where each crosses the vertical line through the pupil's center, mm from that center,
    **up positive**. `p4_extra_um` moves P4 alone, along the picture's x and y (so y is down).
    **`p4_snr` is P4's brightest pixel above its background, over the noise of one pixel in the dark
    pupil**, rounding included, in the very picture drawn. So a P4 between pixels holds up to 1.23 times
    the light of one centered on a pixel, at the example camera's scale.
    """

    az_deg: float
    el_deg: float
    pupil_mm: float
    lid_upper_mm: float
    lid_lower_mm: float
    p4_extra_um: tuple[float, float] = (0.0, 0.0)
    p4_snr: float = USUAL_SNR


@dataclass(frozen=True)
class Truth:
    """Where everything is, in px, exactly. The positions hold whether or not the thing can be seen.

    `p1_visible`: on the cornea, in the picture, and its center not under a lid. `p4_visible`: inside
    the pupil, in the picture, its center not under a lid, and lit at all. `blinking`: the upper lid
    covers some of the pupil, whether in a blink or resting there. Lashes and glints change none of it.
    """

    p1: tuple[float, float]
    p4: tuple[float, float]
    pupil: tuple[float, float]
    pupil_mm: float
    lid_upper_mm: float
    lid_lower_mm: float
    p1_visible: bool
    p4_visible: bool
    blinking: bool


# ------------------------------------------------------------------------------------- extras


@dataclass(frozen=True)
class LidGlint:
    """A round reflection on the upper lid's edge, `x_mm` to the picture's right of the pupil's center."""

    x_mm: float = 1.0
    over_p1: float = 1.0
    sigma_um: float = 40.0


@dataclass(frozen=True)
class Tear:
    """A bright streak lying along the lower lid's edge."""

    x_mm: float = 0.0
    half_width_mm: float = 1.0
    height_e: float = 4000.0
    sigma_um: float = 60.0


@dataclass(frozen=True)
class ModelEyeSpot:
    """The one reflection a plastic model eye shows and real eyes lack. It moves with the pupil; its
    place and brightness are ASSUMED until the model eye is on the bench."""

    x_mm: float = -0.9
    y_mm: float = -0.6  # down positive
    snr: float = USUAL_SNR
    sigma_um: float = 32.0


@dataclass(frozen=True)
class Lashes:
    """Dark hairs hanging from the upper lid's edge, the same ones in every picture."""

    count: int = 70
    level_e: float = 200.0
    length_mm: tuple[float, float] = (0.25, 0.75)
    width_um: tuple[float, float] = (32.0, 64.0)
    seed: int = 0


Extra = LidGlint | Tear | ModelEyeSpot | Lashes


# ------------------------------------------------------------------------------------- the camera


def black_dn(camera: Camera) -> int:
    """The picture's level with no light: high enough that read noise is not cut off at zero."""
    return math.ceil(6 * camera.read_noise_e * camera.dn_per_e)


def expose(camera: Camera, electrons: np.ndarray, rng: np.random.Generator) -> np.ndarray:
    """The camera: photon and read noise, a full pixel's limit, then whole steps. Photon noise is drawn
    as a bell curve of the same variance."""
    light = np.maximum(electrons, 0.0)
    noisy = light + np.sqrt(light + camera.read_noise_e**2) * rng.standard_normal(light.shape, dtype=np.float32)
    steps = np.rint(np.minimum(noisy, camera.well_e) * camera.dn_per_e) + black_dn(camera)
    return np.clip(steps, 0, 2**camera.bits - 1).astype(np.uint8 if camera.bits <= 8 else np.uint16)


def pupil_noise_e(camera: Camera, eye: Eye) -> float:
    """The noise of one pixel in the dark pupil, in electrons, rounding to whole steps included."""
    return math.sqrt(eye.pupil_level_e + camera.read_noise_e**2 + 1 / (12 * camera.dn_per_e**2))


# ------------------------------------------------------------------------------------- shapes


def spot(shape: tuple[int, int], x: float, y: float, sigma_px: float) -> tuple[tuple[slice, slice], np.ndarray]:
    """A round bell of height 1 at `(x, y)`, averaged over each pixel's square: where in a picture of
    `shape` it lies, and its values there. Exact but for the cut 7 sigmas out."""
    def along(center: float, size: int) -> tuple[slice, np.ndarray]:
        far = 7 * sigma_px + 1
        low = min(max(math.floor(center - far), 0), size)
        high = max(min(math.ceil(center + far) + 1, size), low)
        edges = [math.erf((k - 0.5 - center) / (sigma_px * math.sqrt(2))) for k in range(low, high + 1)]
        return slice(low, high), sigma_px * math.sqrt(math.pi / 2) * np.diff(edges)

    columns, across = along(x, shape[1])
    rows, down = along(y, shape[0])
    return (rows, columns), np.outer(down, across)


def square(shape: tuple[int, int], x: float, y: float, side_px: float, blur_px: float) -> tuple[tuple[slice, slice], np.ndarray]:
    """A square of side `side_px` and height 1, blurred by a round bell of SD `blur_px`, at `(x, y)`, averaged over each
    pixel's square: where in a picture of `shape` it lies, and its values there. Exact but for the cut 7 blurs out: per
    axis, the blurred edge is the bell's cumulative, and a pixel's average the difference of that cumulative's integral at
    its two edges."""
    def integral(t: float) -> float:  # of the bell's cumulative, from far left to t
        z = t / blur_px
        return blur_px * (z * 0.5 * (1 + math.erf(z / math.sqrt(2))) + math.exp(-z * z / 2) / math.sqrt(2 * math.pi))

    def along(center: float, size: int) -> tuple[slice, np.ndarray]:
        far = side_px / 2 + 7 * blur_px + 1
        low = min(max(math.floor(center - far), 0), size)
        high = max(min(math.ceil(center + far) + 1, size), low)
        edges = [k - 0.5 - center for k in range(low, high + 1)]
        up = [integral(e + side_px / 2) for e in edges]
        down = [integral(e - side_px / 2) for e in edges]
        return slice(low, high), np.diff(up) - np.diff(down)

    columns, across = along(x, shape[1])
    rows, down = along(y, shape[0])
    return (rows, columns), np.outer(down, across)


def _height_for_brightest(brightest: float, x: float, y: float, sigma_px: float) -> float:
    """The bell's height that makes its brightest pixel `brightest`."""
    fx, fy = x - math.floor(x), y - math.floor(y)
    _, values = spot((64, 64), 32 + fx, 32 + fy, sigma_px)
    return brightest / float(values.max())


def _edge(distance, blur):
    """0 to 1 across an edge, exactly one half on it. Positive distance is inside."""
    return 0.5 + 0.5 * np.tanh(distance / (blur * 1.2))


@functools.lru_cache(maxsize=8)
def _texture(shape: tuple[int, int], grain_px: float, seed: int) -> np.ndarray:
    """Smooth random texture: mean 0, SD 1, joining up at its edges so it can be shifted around."""
    fy = np.fft.fftfreq(shape[0])[:, None]
    fx = np.fft.rfftfreq(shape[1])[None, :]
    smooth = np.exp(-2 * (math.pi * grain_px) ** 2 * (fx**2 + fy**2))
    smooth[0, 0] = 0.0
    white = np.random.default_rng(seed).standard_normal(shape)
    texture = np.fft.irfft2(np.fft.rfft2(white) * smooth, shape)
    texture /= texture.std()
    texture.flags.writeable = False
    return texture


class _View:
    """One eye in one state as one camera sees it: every place and shape, before any light."""

    def __init__(self, camera: Camera, eye: Eye, state: State):
        self.camera, self.eye, self.state = camera, eye, state
        self.px_per_mm = 1000.0 / camera.um_per_px
        below = math.radians(camera.camera_below_deg)
        self.center = ((camera.width_px - 1) / 2, (camera.height_px - 1) / 2)

        def moved(mm_per_deg: float, start_mm=(0.0, 0.0)) -> tuple[float, float]:
            right = start_mm[0] - mm_per_deg * state.az_deg
            down = start_mm[1] - mm_per_deg * state.el_deg * math.cos(below)
            return self.center[0] + right * self.px_per_mm, self.center[1] + down * self.px_per_mm

        self.pupil = moved(eye.pupil_mm_per_deg)
        self.p1 = moved(eye.p4_mm_per_deg - eye.gain_mm_per_deg, eye.p1_from_pupil_mm)
        p4 = moved(eye.p4_mm_per_deg, eye.p4_from_pupil_mm)
        self.p4 = tuple(at + extra / camera.um_per_px for at, extra in zip(p4, state.p4_extra_um, strict=True))

        # The pupil and iris are flat discs facing where the eye looks, seen from the camera below: full
        # width across the direction they lean in, and `squash` of it along that direction.
        az, el = math.radians(state.az_deg), math.radians(state.el_deg)
        side, up, ahead = math.cos(el) * math.sin(az), math.sin(el), math.cos(el) * math.cos(az)
        self.squash = ahead * math.cos(below) - up * math.sin(below)
        lean = (-side, -(up * math.cos(below) + ahead * math.sin(below)))
        size = math.hypot(*lean)
        self.lean = (lean[0] / size, lean[1] / size) if size > 1e-9 else (0.0, 1.0)

    def from_pupil(self, x, y):
        """Distance from the pupil's center in px, measured on the disc itself, and how fast that grows
        for each px of picture."""
        dx, dy = x - self.pupil[0], y - self.pupil[1]
        along = (dx * self.lean[0] + dy * self.lean[1]) / self.squash
        across = dy * self.lean[0] - dx * self.lean[1]
        out = np.sqrt(along**2 + across**2) + 1e-9
        return out, np.sqrt((along / self.squash) ** 2 + across**2) / out + 1e-9

    def half_height_mm(self) -> float:
        """From the pupil's center to its highest point in the picture."""
        return self.state.pupil_mm / 2 * math.hypot(self.squash * self.lean[1], self.lean[0])

    def lid_y(self, x, lid_mm: float):
        """The y of a lid's edge at `x`: a parabola through the two corners and the given height."""
        corner = self.center[1] + self.eye.lid_corner_below_mm * self.px_per_mm
        wide = self.eye.lid_half_width_mm * self.px_per_mm

        def bow(at):
            return 1 - ((at - self.center[0]) / wide) ** 2

        return corner + (self.pupil[1] - lid_mm * self.px_per_mm - corner) * bow(x) / bow(self.pupil[0])

    def between_lids(self, x: float, y: float) -> bool:
        return bool(self.lid_y(x, self.state.lid_upper_mm) < y < self.lid_y(x, self.state.lid_lower_mm))

    def in_picture(self, x: float, y: float) -> bool:
        return -0.5 <= x < self.camera.width_px - 0.5 and -0.5 <= y < self.camera.height_px - 0.5

    def on_cornea(self) -> bool:
        angle = reach.corneal_angle(
            self.state.az_deg, self.state.el_deg, self.camera.camera_below_deg, self.camera.lamp_below_deg
        )
        return bool(angle <= self.eye.cornea_edge_deg)

    def behind_pupil(self, x: float, y: float) -> bool:
        return bool(self.from_pupil(x, y)[0] < self.state.pupil_mm / 2 * self.px_per_mm)

    def covered(self) -> float:
        """The part of the pupil's height, 0-1, that the upper lid covers."""
        half = self.half_height_mm()
        return min(max((half - self.state.lid_upper_mm) / (2 * half), 0.0), 1.0)

    def truth(self) -> Truth:
        state = self.state
        return Truth(
            p1=self.p1, p4=self.p4, pupil=self.pupil, pupil_mm=state.pupil_mm,
            lid_upper_mm=state.lid_upper_mm, lid_lower_mm=state.lid_lower_mm,
            p1_visible=self.on_cornea() and self.in_picture(*self.p1) and self.between_lids(*self.p1),
            p4_visible=state.p4_snr > 0 and self.behind_pupil(*self.p4) and self.in_picture(*self.p4)
            and self.between_lids(*self.p4),
            blinking=self.covered() > 0,
        )


# ------------------------------------------------------------------------------------- the picture


def truth(camera: Camera, eye: Eye, state: State) -> Truth:
    """The truth alone, without drawing."""
    return _View(camera, eye, state).truth()


def covered(camera: Camera, eye: Eye, state: State) -> float:
    """The part of the pupil's height, 0 to 1, that the upper lid covers."""
    return _View(camera, eye, state).covered()


def light(camera: Camera, eye: Eye, state: State, extras: tuple[Extra, ...] = ()) -> np.ndarray:
    """The picture before any noise, in electrons: what `render` exposes."""
    view = _View(camera, eye, state)
    shape = (camera.height_px, camera.width_px)
    x = np.arange(shape[1], dtype=float)[None, :]
    y = np.arange(shape[0], dtype=float)[:, None]
    per_um = 1 / camera.um_per_px

    skin = eye.skin_level_e + eye.skin_texture_e * _texture(shape, 100 * per_um, eye.texture_seed + 1)
    iris = eye.iris_level_e + eye.iris_texture_e * np.roll(
        _texture(shape, 50 * per_um, eye.texture_seed),
        (round(view.pupil[1] - view.center[1]), round(view.pupil[0] - view.center[0])), (0, 1),
    )
    out, growth = view.from_pupil(x, y)
    blur = eye.pupil_blur_um * per_um
    on_iris = _edge((eye.iris_radius_mm * view.px_per_mm - out) / growth, 2 * blur)
    in_pupil = _edge((state.pupil_mm / 2 * view.px_per_mm - out) / growth, blur)
    picture = skin + on_iris * (iris - skin)
    picture += in_pupil * (eye.pupil_level_e - picture)

    noise = pupil_noise_e(camera, eye)
    p1_height = eye.p1_over_p4 * USUAL_SNR * noise

    def add(at: tuple[float, float], sigma_um: float, height: float) -> None:
        where, values = spot(shape, *at, sigma_um * per_um)
        picture[where] += height * values

    def add_by_snr(at: tuple[float, float], sigma_um: float, snr: float) -> None:
        add(at, sigma_um, _height_for_brightest(snr * noise, *at, sigma_um * per_um))

    if view.on_cornea() and eye.p1_square_um > 0:
        where, values = square(shape, *view.p1, eye.p1_square_um * per_um, eye.p1_sigma_um * per_um)
        picture[where] += p1_height * values
    elif view.on_cornea():
        add(view.p1, eye.p1_sigma_um, p1_height)
    if state.p4_snr > 0 and view.behind_pupil(*view.p4):
        add_by_snr(view.p4, eye.p4_sigma_um, state.p4_snr)
    for extra in extras:
        if isinstance(extra, ModelEyeSpot):
            at = (view.pupil[0] + extra.x_mm * view.px_per_mm, view.pupil[1] + extra.y_mm * view.px_per_mm)
            add_by_snr(at, extra.sigma_um, extra.snr)

    upper, lower = view.lid_y(x, state.lid_upper_mm), view.lid_y(x, state.lid_lower_mm)
    lid_blur = eye.lid_blur_um * per_um
    picture += (1 - _edge(y - upper, lid_blur) * _edge(lower - y, lid_blur)) * (skin - picture)

    for extra in extras:
        if isinstance(extra, Lashes):
            _lashes(picture, view, extra)
    for extra in extras:
        if isinstance(extra, LidGlint):
            at = view.pupil[0] + extra.x_mm * view.px_per_mm
            add((at, float(view.lid_y(at, state.lid_upper_mm))), extra.sigma_um, extra.over_p1 * p1_height)
        elif isinstance(extra, Tear):
            from_middle = (x - view.pupil[0]) / view.px_per_mm - extra.x_mm
            along = _edge((extra.half_width_mm - np.abs(from_middle)) * 1000, extra.sigma_um)
            picture += extra.height_e * along * np.exp(-0.5 * ((y - lower) / (extra.sigma_um * per_um)) ** 2)
    return picture


def _lashes(picture: np.ndarray, view: _View, lashes: Lashes) -> None:
    """Draw each hair as a row of dark squares, from the lid's edge down."""
    rng = np.random.default_rng(lashes.seed)
    high, wide = picture.shape
    for _ in range(lashes.count):
        x = rng.uniform(0.05, 0.95) * wide
        lean = rng.uniform(-0.5, 0.5)
        length = rng.uniform(*lashes.length_mm) * view.px_per_mm
        half = rng.uniform(*lashes.width_um) / view.camera.um_per_px / 2
        top = float(view.lid_y(x, view.state.lid_upper_mm))
        for along in range(math.ceil(length)):
            row = round(top + along * math.cos(lean))
            middle = x + along * math.sin(lean)
            if 0 <= row < high:
                left, right = max(round(middle - half), 0), min(round(middle + half) + 1, wide)
                picture[row, left:right] = lashes.level_e


def render(
    camera: Camera, eye: Eye, state: State, rng: np.random.Generator, extras: tuple[Extra, ...] = ()
) -> tuple[np.ndarray, Truth]:
    """One picture, `(height, width)`, and the truth about it."""
    return expose(camera, light(camera, eye, state, extras), rng), truth(camera, eye, state)
