"""Builds the simulated world (geometry, grains, governor) from a config."""
from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np

from . import timer as tm
from .config import ConfigError, timer_seconds, warn
from .geometry import Geometry
from .physics import G0, Simulation


@dataclass
class World:
    cfg: dict
    geom: Geometry
    sim: Simulation
    mode: str
    n: int
    radius: float
    gov: "tm.Governor | None" = None
    total_seconds: float = 0.0
    until: object = None
    notes: list = field(default_factory=list)

    def describe(self):
        g = self.geom
        d = 2 * self.radius
        lines = [
            f"mode            : {self.mode}",
            f"grains          : {self.sim.n}",
            f"grain radius    : {self.radius:.2f} units (glass is {g.H:.0f} tall)",
            f"neck width      : {g.neck_width:.1f} units = {g.neck_width / d:.1f} grain diameters",
            f"bulb shape      : {g.shape}",
        ]
        if self.mode == "timer":
            h, rem = divmod(int(round(self.total_seconds)), 3600)
            m, s = divmod(rem, 60)
            lines.append(f"timer           : {h:02d}:{m:02d}:{s:02d}"
                         + (f" (until {self.until:%Y-%m-%d %H:%M:%S})" if self.until else ""))
            lines.append(f"required flow   : {self.sim.n / self.total_seconds * self.cfg['timer']['time_scale']:.2f} grains/s")
        for note in self.notes:
            lines.append(f"note            : {note}")
        return "\n".join(lines)


def build_world(cfg, seed_override=None):
    mode = cfg["mode"]
    h = cfg["hourglass"]
    p = cfg["particle"]
    perf = cfg["performance"]
    seed = seed_override if seed_override is not None else perf["seed"]
    rng = np.random.default_rng(seed)
    gravity = cfg["physics"]["gravity"] * G0
    notes = []

    total_seconds, until = 0.0, None
    if mode == "timer":
        total_seconds, until = timer_seconds(cfg)
        n_req = tm.grain_count(cfg, total_seconds)
        scale = cfg["timer"]["time_scale"]
    else:
        n_req = cfg["particles"]["count"]
        if n_req > perf["max_particles"]:
            warn(f"particles.count {n_req} exceeds performance.max_particles "
                 f"{perf['max_particles']}; using {perf['max_particles']} "
                 "(raise max_particles to override; large counts run slowly)")
            n_req = perf["max_particles"]
        scale = 1.0

    neck_cfg = h["neck_width"]
    neck_auto = isinstance(neck_cfg, str)
    if neck_auto and neck_cfg.lower() != "auto":
        raise ConfigError("hourglass.neck_width must be a number or \"auto\"")
    if not neck_auto and not isinstance(neck_cfg, (int, float)):
        raise ConfigError("hourglass.neck_width must be a number or \"auto\"")

    provisional = 50.0 if neck_auto else float(neck_cfg)
    geom = Geometry(h["height"], h["width"], provisional, h["neck_length"],
                    h["bulb_shape"], h["bulb_angle"], perf["sdf_resolution"])
    if provisional >= geom.wm * 2 * 0.9:
        warn("neck_width is nearly as wide as the bulb; clamped")
    geom.build_sdf()

    var = p["size_variation"]
    if isinstance(p["size"], str):
        if p["size"].lower() != "auto":
            raise ConfigError("particle.size must be a number (radius) or \"auto\"")
        radius = geom.radius_for_count(n_req, p["fill_fraction"], var)
    else:
        radius = float(p["size"])
        if radius <= 0.3:
            raise ConfigError("particle.size must be > 0.3 world units")
    rmax = radius * (1 + var)

    # neck width -----------------------------------------------------------
    if neck_auto:
        horizon = total_seconds / scale if mode == "timer" else 1e9
        neck = tm.auto_neck_width(radius, n_req, horizon, gravity, geom.wm)
    else:
        neck = float(neck_cfg)
    min_neck = 2.8 * 2 * rmax
    if not h["allow_clogging"] and neck < min_neck:
        notes.append(f"neck widened from {neck:.1f} to {min_neck:.1f} units to avoid "
                     "clogging (set hourglass.allow_clogging=true to keep it)")
        neck = min_neck
    if neck != provisional:
        geom.set_neck(neck)
        geom.build_sdf()

    sim = Simulation(geom, cfg, n_req, radius, rng)
    up_sign = sim.upstream_sign()
    sim.place(up_sign)
    if sim.n < n_req:
        notes.append(f"only {sim.n} of {n_req} grains fit in the upper bulb at this grain "
                     "size; use a smaller particle.size or particle.size=\"auto\"")
    sim.zone_half = geom.y_neck + 2.5 * 2 * radius

    world = World(cfg, geom, sim, mode, sim.n, radius, None, total_seconds, until, notes)
    if mode == "timer":
        free = tm.estimate_free_rate(radius, geom.neck_width, gravity)
        world.gov = tm.Governor(sim, total_seconds, scale, free)
        if free < 1.2 * sim.n / total_seconds * scale:
            notes.append("the neck may be too small to empty on time; widen "
                         "hourglass.neck_width or lower timer.time_scale")
    return world
