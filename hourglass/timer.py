"""Timer planning and the flow governor.

In timer mode the sand must run out after a chosen time.  Real hourglasses do
this by choosing the neck size; here the neck is sized for comfortable free
flow and a feedback controller applies "neck drag" (a viscous plug in the
throat) so that the number of grains still in the upper bulb follows a straight
line from "full" to "empty" over the requested time.
"""
from __future__ import annotations

import math

import numpy as np

K_HI = 1.0e8                      # neck drag at full choke (1/s)
LN_K = math.log(K_HI + 1.0)


def grain_count(cfg, seconds):
    t = cfg["timer"]
    n = int(round(seconds * t["grains_per_second"]))
    n = max(n, t["min_grains"])
    n = min(n, cfg["performance"]["max_particles"])
    return n


def estimate_free_rate(radius, neck_width, gravity, fill_pack=0.8):
    """Rough free-flow rate (grains / s) through the neck (Beverloo-style)."""
    d = 2.0 * radius
    open_w = max(neck_width - 1.2 * d, 0.2 * d)
    rho = fill_pack / (math.pi * radius ** 2)
    return 2.5 * rho * math.sqrt(max(gravity, 1.0)) * open_w ** 1.5


def auto_neck_width(radius, n_grains, seconds, gravity, wm):
    """Neck width wide enough for reliable (non-clogging) flow."""
    d = 2.0 * radius
    w = 3.6 * d
    q_req = n_grains / max(seconds, 1e-6)
    # make sure the free rate is at least ~3x what is needed
    for _ in range(40):
        if estimate_free_rate(radius, w, gravity) >= 3.0 * q_req or w > 0.35 * 2 * wm:
            break
        w *= 1.08
    return min(w, 0.35 * 2 * wm)


class Governor:
    """Feedback controller that makes the upper bulb empty on schedule."""

    def __init__(self, sim, total_seconds, time_scale, free_rate):
        self.sim = sim
        self.total = total_seconds
        self.scale = time_scale
        self.free_rate = max(free_rate, 1e-6)
        self.active = False
        self.z = 0.0
        self.zi = 0.0
        self.clock = 0.0              # timer seconds elapsed in this run
        self.run_seconds = total_seconds
        self.n0 = 0
        self.passed_hist = []
        self.stalled = 0.0
        self.finished = False
        self.q_meas = 0.0
        self._last_up = None

    # -- run control -------------------------------------------------------
    def start_run(self, up_count, total_n):
        """Begin timing.  A partly drained glass gets a proportional time."""
        self.n0 = max(up_count, 1)
        self.run_seconds = self.total * self.n0 / max(total_n, 1)
        self.clock = 0.0
        self.finished = False
        self.active = True
        self.stalled = 0.0
        self.passed_hist.clear()
        self._last_up = up_count
        q_nom = self.n0 / self.run_seconds
        ratio = self.free_rate / max(q_nom, 1e-9)
        z0 = math.log(max(ratio, 1.0)) / LN_K
        self.z = self.zi = min(max(z0, 0.0), 1.0)
        self._apply()

    def stop_run(self):
        self.active = False
        self.finished = False
        self.sim.choke = 0.0
        self.sim.kick = 0.0

    def remaining(self):
        return max(self.run_seconds - self.clock, 0.0)

    # -- per-frame update --------------------------------------------------
    def update(self, dt_real, up_count):
        if not self.active:
            return
        self.clock += dt_real * self.scale
        q_nom_c = self.n0 / self.run_seconds           # grains per timer-second
        q_nom = q_nom_c * self.scale                   # grains per real second

        # smoothed measured flow (grains per real second)
        self.passed_hist.append((self.sim.time, up_count))
        while len(self.passed_hist) > 2 and self.sim.time - self.passed_hist[0][0] > 4.0:
            self.passed_hist.pop(0)
        t0, u0 = self.passed_hist[0]
        t1, u1 = self.passed_hist[-1]
        self.q_meas = (u0 - u1) / (t1 - t0) if t1 - t0 > 0.5 else q_nom

        if self.clock >= self.run_seconds:
            self.finished = True
            self.z = 0.0                               # flush whatever is left
            self.zi = 0.0
        else:
            target = self.n0 * (1.0 - self.clock / self.run_seconds)
            # error in grains (positive = too much sand still in the upper bulb)
            eg = up_count - target
            q_ref = max(q_nom_c * self.scale, 1e-9)
            e = max(min(eg / q_ref, 60.0), -60.0)          # "seconds behind schedule"
            ki, kp = 0.012, 0.05
            self.zi -= ki * e * dt_real
            self.zi = min(max(self.zi, 0.0), 1.0)
            # proportional term ignores +-1 grain of counting noise
            ep = (eg - min(max(eg, -1.0), 1.0)) / q_ref
            pz = min(max(kp * ep, -0.2), 0.2)
            self.z = min(max(self.zi - pz, 0.0), 1.0)
        self._apply()

        # anti-clog: nudge the throat if flow has stopped although it is open
        wants_flow = up_count > 0 and self.z < 0.25
        if wants_flow and self.q_meas < 0.05 * q_nom:
            self.stalled += dt_real
        else:
            self.stalled = max(self.stalled - dt_real, 0.0)
        self.sim.kick = 0.06 if self.stalled > 2.0 else 0.0

    def _apply(self):
        self.sim.choke = math.expm1(self.z * LN_K)
