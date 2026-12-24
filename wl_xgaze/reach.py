"""How far one lamp reaches: at which gaze directions its two reflections, P1 and P4, can be seen.

Two answers, side by side (the design, §3.2):

- **Simple** (`share`, `to_side`): the cornea is a ball, the lamp and camera are far away, and P1 sits
  where the ball faces halfway between them. P1 is lost when that place passes the cornea's edge.
- **Traced** (`traced`): rays from the lamp go through the four surfaces of a published schematic eye,
  reflect off the front of the cornea (P1) or the back of the lens (P4), and have to reach the camera.

Directions: azimuth is positive to the subject's own right, elevation is positive up. World axes here
are x to the subject's right, y up, z from the eye to the screen, in mm, with the front of the cornea
at the origin when the eye looks straight ahead.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

#: Where the lamp and camera stand, degrees below the line of sight (the design, §3.2).
CAMERA_BELOW_DEG = 35.0
LAMP_BELOW_DEG = 25.0
#: The eye to the camera's lens, mm: "sharp at about 43 cm" (the design, §3.1).
CAMERA_MM = 430.0
#: How far "safe" stops short of the cornea's edge (the design, §3.2).
SAFE_MARGIN_DEG = 4.0


@dataclass(frozen=True)
class Screen:
    """Half the screen's width and height, in degrees from straight ahead."""

    half_width_deg: float = 30.0
    half_height_deg: float = 17.0

    def grid(self, step_deg: float) -> tuple[np.ndarray, np.ndarray]:
        """The centers of equal cells covering the screen: azimuth and elevation, each `(up, across)`."""
        def centers(half: float) -> np.ndarray:
            n = max(1, round(2 * half / step_deg))
            return (np.arange(n) + 0.5) * (2 * half / n) - half
        return tuple(np.meshgrid(centers(self.half_width_deg), centers(self.half_height_deg)))


def _facing(below_deg: float) -> np.ndarray:
    """The direction from the eye to something straight ahead and `below_deg` below."""
    return np.array([0.0, -math.sin(math.radians(below_deg)), math.cos(math.radians(below_deg))])


def _gaze(az_deg, el_deg) -> np.ndarray:
    """The direction looked in, `(..., 3)`."""
    az, el = np.radians(az_deg), np.radians(el_deg)
    return np.stack(np.broadcast_arrays(np.cos(el) * np.sin(az), np.sin(el), np.cos(el) * np.cos(az)), -1)


# ------------------------------------------------------------------------------------- simple


def corneal_angle(az_deg, el_deg, camera_below_deg: float = CAMERA_BELOW_DEG, lamp_below_deg: float = LAMP_BELOW_DEG):
    """The simple model: degrees from the cornea's center to P1, at this gaze."""
    halfway = _facing((camera_below_deg + lamp_below_deg) / 2)
    return np.degrees(np.arccos(np.clip(_gaze(az_deg, el_deg) @ halfway, -1.0, 1.0)))


def share(screen: Screen, edge_deg: float, step_deg: float = 0.1) -> float:
    """The simple model: the part of the screen, 0-1, where P1 is within `edge_deg` of the cornea's center."""
    return float(np.mean(corneal_angle(*screen.grid(step_deg)) <= edge_deg))


def to_side(up_deg: float, edge_deg: float) -> float | None:
    """The simple model: how far to each side P1 lasts when looking `up_deg` up; `None` if it is lost
    straight ahead too."""
    up, half = math.radians(up_deg), math.radians((CAMERA_BELOW_DEG + LAMP_BELOW_DEG) / 2)
    cosine = (math.cos(math.radians(edge_deg)) + math.sin(up) * math.sin(half)) / (math.cos(up) * math.cos(half))
    return math.degrees(math.acos(cosine)) if cosine <= 1.0 else None


# ------------------------------------------------------------------------------------- traced


@dataclass(frozen=True)
class Schematic:
    """An eye as four surfaces, each a cone section: radius at its middle in mm, and asphericity Q.
    The lens's index rises from `edge_n` at its rim to `core_n` at its core, along parabolas.

    The defaults are the relaxed, normal-sighted eye of Atchison and Charman 2024
    (doi.org/10.1111/opo.13406, Table 1 with SR = 0 and A = 0), which restates Atchison 2006.
    **One number is read differently from print.** It gives the index's fall from core to rim as 0.037
    and the two indices as 1.418 and 1.371, which differ by 0.047. Only 0.047 makes its two halves of
    the lens meet, so the fall here is `core_n - edge_n`.
    """

    cornea_front: tuple[float, float] = (7.77, -0.15)
    cornea_back: tuple[float, float] = (6.4, -0.275)
    lens_front: tuple[float, float] = (11.48, -5.0)
    lens_back: tuple[float, float] = (5.9, -2.0)
    cornea_mm: float = 0.55
    chamber_mm: float = 3.15
    lens_to_core_mm: float = 1.44
    core_to_back_mm: float = 2.16
    lens_diameter_mm: float = 9.6
    cornea_n: float = 1.376
    aqueous_n: float = 1.3374
    edge_n: float = 1.371
    core_n: float = 1.418
    #: Not the paper's. The cornea's visible width, ASSUMED (the camera study, §7.1).
    cornea_width_mm: float = 11.7
    #: Not the paper's. The middle of rotation behind the cornea: Fry and Hill 1962, as Wu et al. 2023 use it.
    rotation_mm: float = 13.8

    def edge_deg(self) -> float:
        """Which way the cornea faces at its edge, degrees from its axis: where P1 is lost."""
        radius, q = self.cornea_front
        x = self.cornea_width_mm / 2
        return math.degrees(math.atan2(x, math.sqrt(radius**2 - (1 + q) * x**2)))


    def pupil_magnified(self) -> float:
        """How much larger the cornea makes the pupil look from in front (the usual small-angle sums)."""
        before = -self.aqueous_n / self.chamber_mm
        after = before - (self.cornea_n - self.aqueous_n) / self.cornea_back[0]
        out = self.cornea_n / (self.cornea_n / after - self.cornea_mm)
        return (before / after) * (out / (out + (self.cornea_n - 1) / self.cornea_front[0]))


def _meet(p, d, vertex: float, curvature: float, q: float):
    """Where rays `p + t d` meet a cone section. NaN where they miss.

    Of the two crossings, the one on the sheet that holds the surface's middle: there a ray going into
    the eye always crosses the same way. The nearer crossing would be wrong, since the lens's front is
    a hyperbola whose other sheet lies inside the eye's chamber."""
    z, k = p[..., 2] - vertex, 1 + q
    a = curvature * (d[..., 0]**2 + d[..., 1]**2 + k * d[..., 2]**2)
    b = 2 * (curvature * (p[..., 0] * d[..., 0] + p[..., 1] * d[..., 1] + k * z * d[..., 2]) - d[..., 2])
    c = curvature * (p[..., 0]**2 + p[..., 1]**2 + k * z**2) - 2 * z
    with np.errstate(invalid="ignore", divide="ignore"):
        t = -2 * c / (b - np.copysign(np.sqrt(b**2 - 4 * a * c), d[..., 2]))
    return p + t[..., None] * d


def _normal(p, vertex: float, curvature: float, q: float):
    """The surface's direction at `p`, pointing out of the eye."""
    n = -np.stack([curvature * p[..., 0], curvature * p[..., 1], curvature * (1 + q) * (p[..., 2] - vertex) - 1], -1)
    return n / np.linalg.norm(n, axis=-1, keepdims=True)


def _bend(d, n, ratio):
    """Snell's law: `ratio` is the index before over the index after. NaN where light cannot leave."""
    n = np.where(np.sum(d * n, -1, keepdims=True) > 0, -n, n)
    cosine = -np.sum(d * n, -1, keepdims=True)
    ratio = np.asarray(ratio)[..., None]
    with np.errstate(invalid="ignore"):
        return ratio * d + (ratio * cosine - np.sqrt(1 - ratio**2 * (1 - cosine**2))) * n


def _bounce(d, n):
    return d - 2 * np.sum(d * n, -1, keepdims=True) * n


class _Rays:
    """Rays through one `Schematic`, in the eye's own axes: z along its optical axis, the cornea at 0."""

    STEPS = 16  # inside the lens, each way

    def __init__(self, eye: Schematic):
        self.eye = eye
        iris = -eye.cornea_mm - eye.chamber_mm
        back = iris - eye.lens_to_core_mm - eye.core_to_back_mm
        self.core = iris - eye.lens_to_core_mm
        self.front = (0.0, -1 / eye.cornea_front[0], eye.cornea_front[1])
        self.inner = (-eye.cornea_mm, -1 / eye.cornea_back[0], eye.cornea_back[1])
        self.lens = (iris, -1 / eye.lens_front[0], eye.lens_front[1])
        self.back = (back, 1 / eye.lens_back[0], eye.lens_back[1])

    def _index(self, p):
        """The lens's index at `p`, and which way and how fast it rises."""
        eye = self.eye
        fall = eye.core_n - eye.edge_n
        z = p[..., 2] - self.core
        depth = np.where(z > 0, eye.lens_to_core_mm, eye.core_to_back_mm)
        rim = eye.lens_diameter_mm / 2
        n = eye.core_n - fall * ((p[..., 0]**2 + p[..., 1]**2) / rim**2 + z**2 / depth**2)
        rise = -2 * fall * np.stack([p[..., 0] / rim**2, p[..., 1] / rim**2, z / depth**2], -1)
        return n, rise

    def _through_lens(self, p, d, surface):
        """Follow rays bending inside the lens until `surface`."""
        ray = self._index(p)[0][..., None] * d

        def slope(p, ray):
            n, rise = self._index(p)
            return ray, n[..., None] * rise

        for left in range(self.STEPS, 0, -1):
            n = self._index(p)[0]
            whole = np.sum((_meet(p, ray, *surface) - p) * ray, -1) / n**2
            h = (whole / left)[..., None]
            p1, r1 = slope(p, ray)
            p2, r2 = slope(p + h / 2 * p1, ray + h / 2 * r1)
            p3, r3 = slope(p + h / 2 * p2, ray + h / 2 * r2)
            p4, r4 = slope(p + h * p3, ray + h * r3)
            p, ray = p + h / 6 * (p1 + 2 * p2 + 2 * p3 + p4), ray + h / 6 * (r1 + 2 * r2 + 2 * r3 + r4)
        return _meet(p, ray, *surface), ray / np.linalg.norm(ray, axis=-1, keepdims=True)

    def enter(self, xy, d):
        """The place on the cornea's front at `xy`, whichever way the light comes."""
        p = np.concatenate([xy, np.zeros((*xy.shape[:-1], 1))], -1)
        return _meet(p, np.broadcast_to([0.0, 0.0, -1.0], p.shape), *self.front)

    def p1(self, xy, d):
        """One reflection off the cornea's front: where it leaves, which way, and nothing crossed inside."""
        p = self.enter(xy, d)
        return p, _bounce(d, _normal(p, *self.front)), [p]

    def p4(self, xy, d):
        """In through three surfaces, back off the fourth, and out: where it leaves, which way, and every
        crossing (cornea, iris in, lens back, iris out, cornea)."""
        eye = self.eye
        p = first = self.enter(xy, d)
        d = _bend(d, _normal(p, *self.front), np.full(p.shape[:-1], 1 / eye.cornea_n))
        p = _meet(p, d, *self.inner)
        d = _bend(d, _normal(p, *self.inner), np.full(p.shape[:-1], eye.cornea_n / eye.aqueous_n))
        p = going_in = _meet(p, d, *self.lens)
        d = _bend(d, _normal(p, *self.lens), eye.aqueous_n / self._index(p)[0])
        p, d = self._through_lens(p, d, self.back)
        mirror, d = p, _bounce(d, _normal(p, *self.back))
        p, d = self._through_lens(p, d, self.lens)
        coming_out = p
        d = _bend(d, _normal(p, *self.lens), self._index(p)[0] / eye.aqueous_n)
        p = _meet(p, d, *self.inner)
        d = _bend(d, _normal(p, *self.inner), np.full(p.shape[:-1], eye.aqueous_n / eye.cornea_n))
        p = _meet(p, d, *self.front)
        d = _bend(d, _normal(p, *self.front), np.full(p.shape[:-1], eye.cornea_n))
        return p, d, [first, going_in, mirror, coming_out, p]

    def to_camera(self, path, light, camera, guess):
        """The one ray of each beam that reaches the camera: Newton's method on where it enters, from
        `guess`. Returns what `path` returns, and how far each ray still misses by, as a slope."""
        def miss(xy, beam, to):
            p, d, crossed = path(xy, beam)
            want = to - p
            return d[..., :2] / d[..., 2:] - want[..., :2] / want[..., 2:], (p, d, crossed)

        xy, nudge = guess.copy(), 1e-5
        left = np.arange(len(xy))  # the rays still being aimed
        for _ in range(25):
            here, beam, to = xy[left], light[left], camera[left]
            off = miss(here, beam, to)[0]
            rough = np.linalg.norm(off, axis=-1) > 1e-10  # False for a ray that misses the eye: given up
            if not rough.any():
                break
            left, here, beam, to, off = left[rough], here[rough], beam[rough], to[rough], off[rough]
            slopes = [(miss(here + nudge * np.eye(2)[axis], beam, to)[0] - off) / nudge for axis in (0, 1)]
            jacobian = np.stack(slopes, -1)
            jacobian = np.where(np.isfinite(jacobian).all((-2, -1), keepdims=True), jacobian, np.eye(2))
            step = np.linalg.solve(jacobian + 1e-12 * np.eye(2), off[..., None])[..., 0]
            size = np.linalg.norm(step, axis=-1, keepdims=True)
            xy[left] = here - step * np.minimum(1.0, 0.5 / np.maximum(size, 1e-12))
        off, found = miss(xy, light, camera)
        return found, np.linalg.norm(off, axis=-1)


@dataclass(frozen=True)
class Reach:
    """Where the trace sees P1 and P4. The arrays are `(up, across)` over the screen's equal cells.

    `p1_mm` and `p4_mm` are where each reflection appears, in the plane at the eye that faces the
    camera: mm to the image's right and mm up, from the cornea's front when looking straight ahead;
    NaN where it is not seen. `edge_deg` is which way the cornea faces at its edge, and `p1_angle_deg`
    which way it faces where P1 is: P1 is seen where the second is at most the first, and safe where it
    is at least `SAFE_MARGIN_DEG` less.
    """

    az_deg: np.ndarray
    el_deg: np.ndarray
    p1_mm: np.ndarray
    p4_mm: np.ndarray
    p1_angle_deg: np.ndarray
    edge_deg: float

    @property
    def p1_seen(self) -> np.ndarray:
        return self.p1_angle_deg <= self.edge_deg

    @property
    def p1_safe(self) -> np.ndarray:
        return self.p1_angle_deg <= self.edge_deg - SAFE_MARGIN_DEG

    @property
    def p4_seen(self) -> np.ndarray:
        return np.isfinite(self.p4_mm[..., 0])

    def share(self, seen: np.ndarray, within_deg: float = math.inf) -> float:
        """The part, 0-1, of the screen's cells within `within_deg` of its center that `seen` marks."""
        near = np.hypot(self.az_deg, self.el_deg) <= within_deg
        return float(np.mean(seen[near]))


def traced(eye: Schematic, screen: Screen, pupil_mm: float, step_deg: float = 1.0) -> Reach:
    """Trace P1 and P4 at every cell of the screen. The lamp is a parallel beam; the camera is the
    middle of its lens, `CAMERA_MM` away. `pupil_mm` is the pupil's width as a camera sees it, which is
    what the tracker reports; the real hole, at the lens's front, is smaller by `pupil_magnified`."""
    az, el = screen.grid(step_deg)
    p1, p4, angle = trace_gaze(eye, az, el, pupil_mm)
    return Reach(az, el, p1, p4, angle, eye.edge_deg())


def trace_gaze(eye: Schematic, az_deg, el_deg, pupil_mm: float) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """P1's place, P4's place (as in `Reach`), and which way the cornea faces at P1, for these gazes."""
    az, el = np.broadcast_arrays(np.asarray(az_deg, float), np.asarray(el_deg, float))
    shape, az, el = az.shape, az.ravel(), el.ravel()
    ahead = _gaze(az, el)
    up = np.stack([-np.sin(np.radians(el)) * np.sin(np.radians(az)), np.cos(np.radians(el)),
                   -np.sin(np.radians(el)) * np.cos(np.radians(az))], -1)
    turn = np.stack([np.cross(up, ahead), up, ahead], -1)  # the eye's axes as columns, in the world's
    middle = np.array([0.0, 0.0, -eye.rotation_mm])
    camera_world = CAMERA_MM * _facing(CAMERA_BELOW_DEG)

    def to_eye(v):
        return np.einsum("nji,j->ni", turn, v)

    camera = to_eye(camera_world - middle) - [0.0, 0.0, eye.rotation_mm]
    light = -to_eye(_facing(LAMP_BELOW_DEG))
    view = to_eye(_facing(CAMERA_BELOW_DEG))
    half = (view - light) / np.linalg.norm(view - light, axis=-1, keepdims=True)

    rays = _Rays(eye)
    (p, d, _), off = rays.to_camera(rays.p1, light, camera, eye.cornea_front[0] * 0.97 * half[:, :2])
    facing = _normal(p, *rays.front)
    angle = np.where(off < 1e-6, np.degrees(np.arccos(np.clip(facing[:, 2], -1, 1))), np.inf)

    def appears(p, d, seen):
        """Back along the ray to the plane at the eye that faces the camera."""
        p_world = np.einsum("nij,nj->ni", turn, p + [0.0, 0.0, eye.rotation_mm]) + middle
        d_world = np.einsum("nij,nj->ni", turn, d)
        facing = _facing(CAMERA_BELOW_DEG)
        at = p_world - (p_world @ facing / (d_world @ facing))[:, None] * d_world
        upward = np.array([0.0, math.cos(math.radians(CAMERA_BELOW_DEG)), math.sin(math.radians(CAMERA_BELOW_DEG))])
        xy = np.stack([-at[:, 0], at @ upward], -1)
        return np.where(seen[:, None], xy, np.nan).reshape(*shape, 2)

    p1 = appears(p, d, angle <= eye.edge_deg())

    # P4's mirror is the lens's back, a bowl whose middle is in front of it: start near the ray that
    # meets it head on, in a straight line outward.
    depth = -rays.back[0]
    inside = half[:, :2] / eye.aqueous_n
    guess = -eye.lens_back[0] * inside - depth * light[:, :2] / eye.aqueous_n
    (p, d, crossed), off = rays.to_camera(rays.p4, light, camera, guess)
    cornea, hole, lens = eye.cornea_width_mm / 2, pupil_mm / 2 / eye.pupil_magnified(), eye.lens_diameter_mm / 2
    limits = [cornea, hole, lens, hole, cornea]
    seen = off < 1e-6
    for place, limit in zip(crossed, limits, strict=True):
        seen &= np.hypot(place[:, 0], place[:, 1]) <= limit
    return p1, appears(p, d, seen), angle.reshape(shape)
