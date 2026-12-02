"""Position-based granular particle simulation (numpy only).

Grains are discs.  Each sub-step: apply forces (gravity, drag, moisture
cohesion, static electricity, vibration), predict positions, find contacts
with a uniform grid, then iteratively resolve grain-grain and grain-glass
contacts (with Coulomb-style friction), and finally derive velocities.
"""
from __future__ import annotations

import math

import numpy as np

G0 = 2500.0            # world units / s^2 at gravity multiplier 1.0
DRAG_QUAD0 = 3.0e-4    # quadratic air drag coefficient at multiplier 1.0


class Simulation:
    def __init__(self, geom, cfg, n, radius, rng):
        self.geom = geom
        self.rng = rng
        p = cfg["particle"]
        ph = cfg["physics"]
        perf = cfg["performance"]

        self.friction = p["friction"]
        self.restitution = p["restitution"]
        self.max_speed = p["max_speed"]
        self.geomspeed = p["initial_speed"]
        self.gravity = ph["gravity"] * G0
        self.tilt = math.radians(-ph["tilt"])          # CCW radians, glass on screen
        self.viscosity = ph["viscosity"]
        self.drag_quad = DRAG_QUAD0 * ph["air_resistance"] * ph["air_pressure"]
        self.wall_friction = ph["bulb_friction"]
        self.moisture = ph["moisture"]
        self.static = ph["static_electricity"]
        vib = ph["vibration"]
        self.vib_amp = vib["amplitude"] * G0
        self.vib_freq = vib["frequency"]
        self.vib_axis = vib["axis"]
        self.substeps = perf["substeps"]
        self.iterations = perf["iterations"]

        self.n = n
        self.r0 = radius
        var = p["size_variation"]
        self.r = radius * (1.0 + var * rng.uniform(-1, 1, n))
        self.rmax = float(self.r.max())
        self.rmin = float(self.r.min())
        self.mass = (self.r / radius) ** 2
        self.invm = 1.0 / self.mass
        self.size_ratio = radius / self.r                # for drag scaling

        self.pos = np.zeros((n, 2))
        self.vel = np.zeros((n, 2))
        self.time = 0.0
        self.choke = 0.0                    # neck drag (1/s), set by the governor
        self.zone_half = geom.y_neck + 2.5 * 2 * radius
        self.kick = 0.0                     # anti-clog agitation strength
        self.last_pairs = 0

        # contact cut-off distance (as a multiple of the contact distance)
        self.coh_range = 0.30 if self.moisture > 0 else 0.0
        self.static_range = 3.0 if self.static > 0 else 0.0

    # -- setup -------------------------------------------------------------
    def place(self, pts_up_sign):
        """Fill the bulb on the side given by +1 (y>0) or -1 (y<0)."""
        g = self.geom
        pts = g.lattice_upper(self.rmax)
        n = min(self.n, len(pts))
        if n < self.n:
            self.n = n
            self.r = self.r[:n]
            self.mass = self.mass[:n]
            self.invm = self.invm[:n]
            self.size_ratio = self.size_ratio[:n]
        pts = pts[:n].copy()
        pts[:, 0] += self.rng.uniform(-0.04, 0.04, n) * self.rmax
        pts[:, 1] += self.rng.uniform(-0.02, 0.02, n) * self.rmax
        pts[:, 1] *= pts_up_sign
        self.pos = pts
        self.prev = pts.copy()
        self.vel = np.zeros((n, 2))
        speed = self.geomspeed
        if speed > 0:
            ang = self.rng.uniform(0, 2 * math.pi, n)
            self.vel = np.stack([np.cos(ang), np.sin(ang)], axis=1) * speed

    # -- forces ------------------------------------------------------------
    def gravity_vector(self):
        """Acceleration vector in the glass frame (tilt + vibration)."""
        g = self.gravity
        ax = -g * math.sin(self.tilt)
        ay = -g * math.cos(self.tilt)
        if self.vib_amp > 0:
            ph = 2 * math.pi * self.vib_freq * self.time
            s = math.sin(ph)
            if self.vib_axis == "horizontal":
                ax += self.vib_amp * s
            elif self.vib_axis == "vertical":
                ay += self.vib_amp * s
            elif self.vib_axis == "both":
                ax += self.vib_amp * s * 0.7071
                ay += self.vib_amp * math.sin(ph + 1.3) * 0.7071
            else:
                ax += self.vib_amp * self.rng.uniform(-1, 1)
                ay += self.vib_amp * self.rng.uniform(-1, 1)
        return ax, ay

    def upstream_sign(self):
        """+1 if the glass-frame +y bulb is 'above' (feeding), else -1."""
        return 1.0 if math.cos(self.tilt) >= 0 else -1.0

    # -- neighbour search --------------------------------------------------
    def _pairs(self, pos, cutoff):
        """Return index arrays (i, j) of candidate pairs closer than cutoff."""
        n = len(pos)
        cell = cutoff
        g = self.geom
        gx = np.floor((pos[:, 0] - g.fx0) / cell).astype(np.int64)
        gy = np.floor((pos[:, 1] - g.fy0) / cell).astype(np.int64)
        gx = np.clip(gx, 1, None)
        gy = np.clip(gy, 1, None)
        wcells = int(gx.max()) + 3
        key = gy * wcells + gx
        order = np.argsort(key, kind="stable")
        ks = key[order]
        starts = np.searchsorted(ks, ks, side="left")
        slot = np.arange(n) - starts
        K = int(slot.max()) + 1
        K = min(K, 40)
        ok = slot < K
        ncell = int(ks.max()) + wcells + 3
        grid = np.full((ncell, K), -1, dtype=np.int64)
        grid[ks[ok], slot[ok]] = order[ok]

        pi_list, pj_list = [], []
        for dx, dy in ((0, 0), (1, 0), (-1, 1), (0, 1), (1, 1)):
            nk = key + dx + dy * wcells                # (n,)
            cand = grid[nk]                            # (n, K)
            ii = np.broadcast_to(np.arange(n)[:, None], cand.shape)
            m = cand >= 0
            if dx == 0 and dy == 0:
                m &= cand > ii
            ii = ii[m]
            jj = cand[m]
            d = pos[ii] - pos[jj]
            close = (d * d).sum(axis=1) < cutoff * cutoff
            pi_list.append(ii[close])
            pj_list.append(jj[close])
        return np.concatenate(pi_list), np.concatenate(pj_list)

    # -- main step ---------------------------------------------------------
    def step(self, dt):
        h = dt / self.substeps
        for _ in range(self.substeps):
            self._substep(h)
            self.time += h

    def _substep(self, h):
        pos, vel, r, n = self.pos, self.vel, self.r, len(self.pos)
        if n == 0:
            return
        gax, gay = self.gravity_vector()
        acc_x = np.full(n, gax)
        acc_y = np.full(n, gay)

        # drag: linear (medium viscosity) + quadratic (air, scales with pressure)
        speed = np.sqrt((vel * vel).sum(axis=1))
        if self.drag_quad > 0:
            acc_x -= self.drag_quad * speed * vel[:, 0] * self.size_ratio
            acc_y -= self.drag_quad * speed * vel[:, 1] * self.size_ratio

        vel[:, 0] += acc_x * h
        vel[:, 1] += acc_y * h

        damp = np.full(n, self.viscosity) * self.size_ratio if self.viscosity > 0 else None
        if self.choke > 0:
            zone = np.abs(pos[:, 1]) < self.zone_half
            extra = np.where(zone, self.choke, 0.0)
            damp = extra if damp is None else damp + extra
        if damp is not None:
            f = 1.0 / (1.0 + damp * h)         # implicit => unconditionally stable
            vel *= f[:, None]

        if self.kick > 0:
            zone = np.abs(pos[:, 1]) < self.zone_half
            kk = self.kick * G0 * h
            vel[zone] += self.rng.normal(0, kk, (int(zone.sum()), 2))

        # speed limit (also prevents tunnelling)
        vmax = min(self.max_speed, 0.9 * self.rmin / h)
        sp = np.sqrt((vel * vel).sum(axis=1))
        over = sp > vmax
        if over.any():
            vel[over] *= (vmax / sp[over])[:, None]

        self.prev = pos.copy()
        pos += vel * h

        # contact search ----------------------------------------------------
        contact = 2.0 * self.rmax
        cutoff = contact * (1.0 + self.coh_range)
        if self.static_range:
            cutoff = max(cutoff, contact * self.static_range)
        pi_, pj_ = self._pairs(pos, cutoff)
        self.last_pairs = len(pi_)
        rsum = r[pi_] + r[pj_]

        # long-range-ish forces from the pair list --------------------------
        if len(pi_) and (self.moisture > 0 or self.static > 0):
            self._pair_forces(pos, vel, pi_, pj_, rsum, h)
        if self.static > 0:
            self._wall_static(pos, vel, h)

        pre_vel = vel.copy()
        self._solve(pos, pi_, pj_, rsum)
        if self.choke > 0:
            self._throat_drag(pos, h)

        vel[:] = (pos - self.prev) / h
        if self.restitution > 0:
            self._bounce(pre_vel, vel, pi_, pj_, rsum, pos)

    # -- extra forces ------------------------------------------------------
    def _pair_forces(self, pos, vel, pi_, pj_, rsum, h):
        n = len(pos)
        d = pos[pi_] - pos[pj_]
        dist = np.sqrt((d * d).sum(axis=1))
        dist = np.maximum(dist, 1e-6)
        nrm = d / dist[:, None]
        fx = np.zeros(n)
        fy = np.zeros(n)
        if self.moisture > 0:
            gap = dist - rsum
            bridge = gap < self.coh_range * rsum
            if bridge.any():
                a = 1.6 * G0 * self.moisture
                mag = np.where(bridge, a, 0.0)
                # pull together (i toward j) ...
                px = -nrm[:, 0] * mag
                py = -nrm[:, 1] * mag
                # ... and damp relative motion across liquid bridges
                rel = vel[pi_] - vel[pj_]
                c = 10.0 * self.moisture * bridge
                px = px - rel[:, 0] * c
                py = py - rel[:, 1] * c
                fx += np.bincount(pi_, px, n) - np.bincount(pj_, px, n)
                fy += np.bincount(pi_, py, n) - np.bincount(pj_, py, n)
        if self.static > 0:
            contact = 2.0 * self.rmax
            rng_ = contact * self.static_range
            m = dist < rng_
            if m.any():
                mag = self.static * 0.5 * G0 * (contact / np.maximum(dist, 0.6 * contact)) ** 2
                mag = np.where(m, mag, 0.0)
                px = nrm[:, 0] * mag
                py = nrm[:, 1] * mag
                fx += np.bincount(pi_, px, n) - np.bincount(pj_, px, n)
                fy += np.bincount(pi_, py, n) - np.bincount(pj_, py, n)
        dvx, dvy = fx * h, fy * h
        vel[:, 0] += dvx
        vel[:, 1] += dvy
        pos[:, 0] += dvx * h
        pos[:, 1] += dvy * h

    def _wall_static(self, pos, vel, h):
        sd, nx, ny = self.geom.sample(pos)
        contact = 2.0 * self.rmax
        near = (sd < contact * 2.5) & (sd > -contact)
        mag = self.static * 0.6 * G0 * (contact / np.maximum(sd + self.r, 0.8 * contact)) ** 2
        mag = np.where(near, mag, 0.0)
        # attraction towards the wall = against the inward normal
        vel[:, 0] -= nx * mag * h
        vel[:, 1] -= ny * mag * h
        pos[:, 0] -= nx * mag * h * h
        pos[:, 1] -= ny * mag * h * h

    # -- constraint solver -------------------------------------------------
    def _solve(self, pos, pi_, pj_, rsum):
        n = len(pos)
        r = self.r
        invm = self.invm
        mu_g = self.friction * (1.0 + 2.0 * self.moisture)
        mu_w = self.wall_friction * (1.0 + 2.0 * self.moisture)
        prev = self.prev
        geom = self.geom
        sor = 1.3
        near_idx = None
        for it in range(self.iterations):
            # ---- grain-grain contacts
            if len(pi_):
                d = pos[pi_] - pos[pj_]
                dist2 = (d * d).sum(axis=1)
                hit = dist2 < rsum * rsum
                if hit.any():
                    a = pi_[hit]
                    b = pj_[hit]
                    dh = d[hit]
                    dist = np.maximum(np.sqrt(dist2[hit]), 1e-6)
                    nrm = dh / dist[:, None]
                    pen = rsum[hit] - dist
                    wi = invm[a]
                    wj = invm[b]
                    ws = wi + wj
                    corr = nrm * pen[:, None]
                    ci = corr * (wi / ws)[:, None]
                    cj = -corr * (wj / ws)[:, None]
                    if mu_g > 0:
                        rel = (pos[a] - prev[a]) - (pos[b] - prev[b])
                        tang = rel - (rel * nrm).sum(axis=1)[:, None] * nrm
                        tl = np.sqrt((tang * tang).sum(axis=1))
                        stat = tl < mu_g * pen
                        scale = np.where(stat, 1.0,
                                         np.minimum(0.8 * mu_g * pen / np.maximum(tl, 1e-9), 1.0))
                        t = tang * scale[:, None]
                        ci -= t * (wi / ws)[:, None]
                        cj += t * (wj / ws)[:, None]
                    cnt = np.bincount(a, minlength=n) + np.bincount(b, minlength=n)
                    sx = np.bincount(a, ci[:, 0], n) + np.bincount(b, cj[:, 0], n)
                    sy = np.bincount(a, ci[:, 1], n) + np.bincount(b, cj[:, 1], n)
                    avg = sor / np.maximum(cnt, 1)
                    pos[:, 0] += sx * avg
                    pos[:, 1] += sy * avg
            # ---- grain-glass contacts
            if near_idx is None:
                sd, nx, ny = geom.sample(pos)
                near_idx = np.nonzero(sd < r + 4.0 * self.rmax)[0]
                sub_sd, sub_nx, sub_ny = sd[near_idx], nx[near_idx], ny[near_idx]
            else:
                p = pos[near_idx]
                sub_sd, sub_nx, sub_ny = geom.sample(p)
            if len(near_idx):
                rr = r[near_idx]
                pen = rr - sub_sd
                m = pen > 0
                if m.any():
                    idx = near_idx[m]
                    pn = pen[m]
                    nxm, nym = sub_nx[m], sub_ny[m]
                    pos[idx, 0] += nxm * pn
                    pos[idx, 1] += nym * pn
                    if mu_w > 0:
                        dx = pos[idx, 0] - prev[idx, 0]
                        dy = pos[idx, 1] - prev[idx, 1]
                        dn = dx * nxm + dy * nym
                        tx = dx - dn * nxm
                        ty = dy - dn * nym
                        tl = np.sqrt(tx * tx + ty * ty)
                        stat = tl < mu_w * pn
                        sc = np.where(stat, 1.0,
                                      np.minimum(0.8 * mu_w * pn / np.maximum(tl, 1e-9), 1.0))
                        pos[idx, 0] -= tx * sc
                        pos[idx, 1] -= ty * sc
        # safety: anything that ended up outside the glass is pushed back in
        sd, nx, ny = geom.sample(pos)
        out = sd < 0
        if out.any():
            pos[out, 0] += nx[out] * (r[out] - sd[out])
            pos[out, 1] += ny[out] * (r[out] - sd[out])

    def _throat_drag(self, pos, h):
        """Viscous plug in the throat: damp net displacement of grains there.

        Pile pressure moves grains through contact corrections, which bypass
        velocity damping, so the damping is applied to the displacement itself.
        """
        zone = np.nonzero(np.abs(pos[:, 1]) < self.zone_half)[0]
        if len(zone) == 0:
            return
        f = 1.0 / (1.0 + self.choke * h)
        pos[zone] = self.prev[zone] + (pos[zone] - self.prev[zone]) * f
        sd, nx, ny = self.geom.sample(pos[zone])
        pen = self.r[zone] - sd
        m = pen > 0
        if m.any():
            idx = zone[m]
            pos[idx, 0] += nx[m] * pen[m]
            pos[idx, 1] += ny[m] * pen[m]

    def _bounce(self, pre_vel, vel, pi_, pj_, rsum, pos):
        e = self.restitution
        thr = 0.06 * self.gravity * 0.02 + 8.0
        if len(pi_):
            d = pos[pi_] - pos[pj_]
            dist = np.sqrt((d * d).sum(axis=1))
            hit = dist < rsum * 1.001
            if hit.any():
                a, b = pi_[hit], pj_[hit]
                nrm = d[hit] / np.maximum(dist[hit], 1e-6)[:, None]
                closing = -((pre_vel[a] - pre_vel[b]) * nrm).sum(axis=1)
                m = closing > thr
                if m.any():
                    imp = (e * closing[m])[:, None] * nrm[m] * 0.5
                    np.add.at(vel, a[m], imp)
                    np.add.at(vel, b[m], -imp)
        sd, nx, ny = self.geom.sample(pos)
        hit = sd < self.r * 1.01
        if hit.any():
            vn = pre_vel[hit, 0] * nx[hit] + pre_vel[hit, 1] * ny[hit]
            m = -vn > thr
            if m.any():
                idx = np.nonzero(hit)[0][m]
                add = e * (-vn[m])
                vel[idx, 0] += add * nx[hit][m]
                vel[idx, 1] += add * ny[hit][m]

    # -- queries -----------------------------------------------------------
    def counts(self):
        """(upstream_count, downstream_count) relative to gravity direction."""
        up = self.upstream_sign()
        above = int((self.pos[:, 1] * up > 0).sum())
        return above, len(self.pos) - above
