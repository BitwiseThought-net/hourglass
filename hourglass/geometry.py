"""Hourglass outline, signed-distance collision field and grain placement.

World units: x to the right, y up, the glass is centred on the origin and the
neck sits at y = 0.  Physics runs in this "glass frame"; tilting the glass is
done by rotating the gravity vector (see physics.py).
"""
from __future__ import annotations

import math

import numpy as np


def _smoothstep(t):
    return t * t * (3.0 - 2.0 * t)


def profile_fraction(shape, t, angle_deg, hb, wm, wn):
    """Fraction (0 at neck .. 1 at full width) for t in [0, 1] up the bulb."""
    t = np.clip(t, 0.0, 1.0)
    if shape == "classic":
        return _smoothstep(t)
    if shape == "parabolic":
        return t * t
    if shape == "bell":
        return 1.0 - np.sqrt(np.maximum(0.0, 1.0 - t * t))
    if shape == "round":
        return np.sqrt(np.maximum(0.0, 1.0 - (1.0 - t) ** 2))
    if shape == "conical":
        y_full = (wm - wn) / math.tan(math.radians(angle_deg))
        return np.minimum(1.0, t * hb / max(y_full, 1e-6))
    raise ValueError(f"unknown bulb shape {shape!r}")


class Geometry:
    """Hourglass inner outline plus a signed distance field for collisions."""

    def __init__(self, height, width, neck_width, neck_length, shape, angle_deg,
                 sdf_resolution=2.5, samples=90):
        self.H = float(height)
        self.wm = float(width) / 2.0
        self.neck_length = float(neck_length)
        self.shape = shape
        self.angle = angle_deg
        self.res = float(sdf_resolution)
        self.samples = samples
        self.set_neck(neck_width)
        self._sdf_ready = False

    # -- outline -----------------------------------------------------------
    def set_neck(self, neck_width):
        self.neck_width = float(min(neck_width, self.wm * 2 * 0.9))
        self.wn = self.neck_width / 2.0
        self.hb = (self.H - self.neck_length) / 2.0      # height of one bulb
        self.y_neck = self.neck_length / 2.0
        self._build_polygon()
        self._sdf_ready = False

    def half_width(self, y):
        """Inner half width of the glass at height y (vectorised)."""
        y = np.asarray(y, dtype=float)
        a = np.abs(y)
        t = (a - self.y_neck) / self.hb
        f = profile_fraction(self.shape, t, self.angle, self.hb, self.wm, self.wn)
        w = self.wn + (self.wm - self.wn) * f
        return np.where(a <= self.y_neck, self.wn, w)

    def _build_polygon(self):
        n = self.samples
        # denser sampling near the neck where curvature is highest
        t = np.linspace(0.0, 1.0, n) ** 1.6
        ys_up = self.y_neck + t * self.hb               # neck -> top
        w_up = self.half_width(ys_up)
        # left side top->neck->bottom, then right side bottom->neck->top
        left_y = np.concatenate([ys_up[::-1], -ys_up])
        left_w = np.concatenate([w_up[::-1], w_up])
        left = np.stack([-left_w, left_y], axis=1)
        right = np.stack([left_w[::-1], left_y[::-1]], axis=1)
        self.polygon = np.concatenate([left, right], axis=0)
        # separate sampled edges used by the renderer: (y, half_width)
        self.edge_y = left_y
        self.edge_w = left_w

    def area_upper(self):
        ys = np.linspace(self.y_neck, self.H / 2, 400)
        return float(np.trapz(2 * self.half_width(ys), ys)) if hasattr(np, "trapz") \
            else float(np.trapezoid(2 * self.half_width(ys), ys))

    # -- signed distance field ---------------------------------------------
    def build_sdf(self):
        """Grid of (signed distance, normal x, normal y); positive inside glass."""
        pad = 40.0
        res = self.res
        x0, x1 = -self.wm - pad, self.wm + pad
        y0, y1 = -self.H / 2 - pad, self.H / 2 + pad
        nx = int(math.ceil((x1 - x0) / res)) + 1
        ny = int(math.ceil((y1 - y0) / res)) + 1
        xs = x0 + np.arange(nx) * res
        ys = y0 + np.arange(ny) * res
        gx, gy = np.meshgrid(xs, ys)
        px = gx.ravel().astype(np.float32)
        py = gy.ravel().astype(np.float32)

        poly = self.polygon.astype(np.float32)
        a = poly
        b = np.roll(poly, -1, axis=0)
        ab = b - a
        ab2 = np.maximum((ab ** 2).sum(axis=1), 1e-9)

        dist = np.empty(px.size, dtype=np.float32)
        inside = np.zeros(px.size, dtype=bool)
        chunk = 6000
        for s in range(0, px.size, chunk):
            qx = px[s:s + chunk, None]
            qy = py[s:s + chunk, None]
            apx = qx - a[None, :, 0]
            apy = qy - a[None, :, 1]
            tt = np.clip((apx * ab[None, :, 0] + apy * ab[None, :, 1]) / ab2[None, :], 0, 1)
            dx = apx - tt * ab[None, :, 0]
            dy = apy - tt * ab[None, :, 1]
            dist[s:s + chunk] = np.sqrt((dx * dx + dy * dy).min(axis=1))
            # even-odd ray cast to the right
            cond = ((a[None, :, 1] > qy) != (b[None, :, 1] > qy))
            with np.errstate(divide="ignore", invalid="ignore"):
                xint = a[None, :, 0] + (qy - a[None, :, 1]) * ab[None, :, 0] / \
                    np.where(ab[None, :, 1] == 0, 1e-9, ab[None, :, 1])
            inside[s:s + chunk] = ((cond & (qx < xint)).sum(axis=1) % 2) == 1

        sdf = np.where(inside, dist, -dist).reshape(ny, nx)
        gyy, gxx = np.gradient(sdf, res)
        norm = np.maximum(np.sqrt(gxx ** 2 + gyy ** 2), 1e-6)
        field = np.stack([sdf, gxx / norm, gyy / norm], axis=-1).astype(np.float32)
        self.field = field
        self.fx0, self.fy0 = x0, y0
        self.fnx, self.fny = nx, ny
        self._sdf_ready = True

    def sample(self, pos):
        """Bilinear sample at (N,2) positions -> (sdf, nx, ny) arrays."""
        if not self._sdf_ready:
            self.build_sdf()
        fx = (pos[:, 0] - self.fx0) / self.res
        fy = (pos[:, 1] - self.fy0) / self.res
        fx = np.clip(fx, 0.0, self.fnx - 1.001)
        fy = np.clip(fy, 0.0, self.fny - 1.001)
        ix = fx.astype(np.int32)
        iy = fy.astype(np.int32)
        tx = (fx - ix)[:, None]
        ty = (fy - iy)[:, None]
        f = self.field
        v = (f[iy, ix] * (1 - tx) * (1 - ty) + f[iy, ix + 1] * tx * (1 - ty)
             + f[iy + 1, ix] * (1 - tx) * ty + f[iy + 1, ix + 1] * tx * ty)
        nrm = np.sqrt(v[:, 1] ** 2 + v[:, 2] ** 2)
        nrm = np.maximum(nrm, 1e-6)
        return v[:, 0], v[:, 1] / nrm, v[:, 2] / nrm

    # -- grain placement ---------------------------------------------------
    def lattice_upper(self, rmax, margin=1.02, jitter_rng=None):
        """Hex-lattice points (sorted bottom-up) that fit in the upper bulb.

        Returns an (M,2) array of centres where a grain of radius `rmax` fits.
        """
        if not self._sdf_ready:
            self.build_sdf()
        d = 2.0 * rmax * margin
        rows_h = d * math.sqrt(3) / 2.0
        y_start = self.y_neck + rmax * 1.2
        ys = np.arange(y_start, self.H / 2 - rmax, rows_h)
        pts = []
        for k, y in enumerate(ys):
            hw = float(self.half_width(y)) - rmax * margin
            if hw <= 0:
                continue
            off = (d / 2.0) if (k % 2) else 0.0
            xs = np.arange(-hw + off, hw + 1e-6, d)
            xs = xs[np.abs(xs) <= hw]
            if xs.size:
                pts.append(np.stack([xs, np.full_like(xs, y)], axis=1))
        if not pts:
            return np.zeros((0, 2))
        pts = np.concatenate(pts)
        sd, _, _ = self.sample(pts)
        pts = pts[sd >= rmax * margin]
        return pts

    def capacity(self, rmax):
        return len(self.lattice_upper(rmax))

    def radius_for_count(self, n, fill_fraction, size_variation):
        """Largest grain radius such that n grains fill `fill_fraction` of the bulb."""
        target = n / max(fill_fraction, 0.05)
        lo, hi = 0.3, self.wm * 0.5
        for _ in range(22):
            mid = 0.5 * (lo + hi)
            if self.capacity(mid * (1 + size_variation)) >= target:
                lo = mid
            else:
                hi = mid
        return lo
