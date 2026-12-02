"""Headless regression tests: python tests/test_headless.py  (needs numpy only)."""
import math, os, sys, time
import numpy as np
sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from hourglass.config import load_config, parse_duration, parse_color, timer_seconds, ConfigError
from hourglass.world import build_world

def run(name, over, frames=240, n_check=None):
    cfg = load_config(None, over)
    w = build_world(cfg, seed_override=7)
    sim = w.sim
    n0 = sim.n
    t0 = time.time()
    for f in range(frames):
        sim.tilt = math.radians(sim.tilt * 180 / math.pi) if False else sim.tilt
        sim.step(1 / 60)
        if w.gov:
            up, _ = sim.counts(); w.gov.update(1 / 60, up)
    ms = 1000 * (time.time() - t0) / frames
    sd, _, _ = w.geom.sample(sim.pos)
    outside = int((sd < 0).sum())
    ok = (np.isfinite(sim.pos).all() and np.isfinite(sim.vel).all()
          and outside == 0 and sim.n == n0)
    up, dn = sim.counts()
    print(f"{'PASS' if ok else 'FAIL'}  {name:<22} n={sim.n:5d} {ms:6.1f} ms/frame  up={up:5d} down={dn:5d} "
          f"outside={outside} vmax={np.abs(sim.vel).max():7.1f}")
    return ok

def unit_tests():
    assert parse_duration("1h30m15s") == 5415
    assert parse_duration("90s") == 90 and parse_duration("01:30:00") == 5400 and parse_duration("2:30") == 150
    assert parse_color("#ff8000") == (255, 128, 0, 255) and parse_color([1, 2, 3]) == (1, 2, 3, 255)
    cfg = load_config(None, {"timer": {"hours": 1.5, "minutes": 0, "seconds": 30}})
    assert timer_seconds(cfg)[0] == 5430
    for bad in ({"timer": {"minutes": 0}}, {"timer": {"until": "2001-01-01 00:00"}}):
        try:
            timer_seconds(load_config(None, bad)); raise SystemExit("expected ConfigError")
        except ConfigError:
            pass
    print("PASS  unit tests")

if __name__ == "__main__":
    unit_tests()
    cases = [
        ("timer 30s", {"timer": {"duration": "30s"}}),
        ("particles 3000", {"mode": "particles", "particles": {"count": 3000}}),
        ("moisture 0.8", {"mode": "particles", "particles": {"count": 1200}, "physics": {"moisture": 0.8}}),
        ("static 1.0", {"mode": "particles", "particles": {"count": 1200}, "physics": {"static_electricity": 1.0}}),
        ("vibration", {"mode": "particles", "particles": {"count": 1200}, "physics": {"vibration": {"amplitude": 1.5, "frequency": 30, "axis": "both"}}}),
        ("viscosity 40", {"mode": "particles", "particles": {"count": 1200}, "physics": {"viscosity": 40}}),
        ("zero gravity", {"mode": "particles", "particles": {"count": 800}, "physics": {"gravity": 0}, "particle": {"initial_speed": 300}}),
        ("high gravity x10", {"mode": "particles", "particles": {"count": 1200}, "physics": {"gravity": 10}}),
        ("tilt 80", {"mode": "particles", "particles": {"count": 1200}, "physics": {"tilt": 80}}),
        ("tilt 180", {"mode": "particles", "particles": {"count": 1200}, "physics": {"tilt": 180}}),
        ("conical 30deg", {"mode": "particles", "particles": {"count": 1200}, "hourglass": {"bulb_shape": "conical", "bulb_angle": 30}}),
        ("round bulb", {"mode": "particles", "particles": {"count": 1200}, "hourglass": {"bulb_shape": "round"}}),
        ("bell bulb", {"mode": "particles", "particles": {"count": 1200}, "hourglass": {"bulb_shape": "bell"}}),
        ("parabolic bulb", {"mode": "particles", "particles": {"count": 1200}, "hourglass": {"bulb_shape": "parabolic"}}),
        ("narrow neck+clog", {"mode": "particles", "particles": {"count": 1200}, "hourglass": {"neck_width": 20, "allow_clogging": True}}),
        ("big grains x80", {"mode": "particles", "particles": {"count": 80}}),
        ("fixed size 5", {"mode": "particles", "particles": {"count": 1500}, "particle": {"size": 5}}),
        ("high pressure", {"mode": "particles", "particles": {"count": 1200}, "physics": {"air_pressure": 30}}),
    ]
    results = [run(n, o) for n, o in cases]
    print("\nALL PASSED" if all(results) else "\nSOME FAILED")
    sys.exit(0 if all(results) else 1)
