"""Command line entry point and the interactive window loop."""
from __future__ import annotations

import argparse
import math
import os
import sys
import time

import numpy as np

from . import __version__
from .config import ConfigError, apply_overrides, load_config
from .world import build_world

HINT = ["Space pause   F flip   R restart / reload config   Esc quit",
        "Left/Right tilt   Up level   H hud   S shadows   F11 fullscreen"]


def parse_args(argv=None):
    ap = argparse.ArgumentParser(
        prog="hourglass",
        description="2D hourglass sand simulation (timer mode and particle mode).")
    ap.add_argument("config", nargs="?", help="path to a JSON config file")
    ap.add_argument("--mode", choices=["timer", "particles"], help="override config mode")
    ap.add_argument("--time", metavar="DURATION",
                    help='timer duration, e.g. "90s", "5m", "1h30m", "01:30:00" (implies timer mode)')
    ap.add_argument("--until", metavar="DATETIME",
                    help='timer end, e.g. "2026-12-31 23:59:00" (implies timer mode)')
    ap.add_argument("--particles", type=int, metavar="N",
                    help="particle count (implies particle mode)")
    ap.add_argument("--time-scale", type=float, help="run the timer clock faster/slower")
    ap.add_argument("--tilt", type=float, help="glass tilt in degrees (clockwise)")
    ap.add_argument("--seed", type=int, help="random seed (repeatable runs)")
    ap.add_argument("--check", action="store_true",
                    help="validate the config, print the plan and exit (no window)")
    ap.add_argument("--frames", type=int, metavar="N",
                    help="run N fixed 1/60 s frames then exit (for tests / screenshots)")
    ap.add_argument("--screenshot", metavar="PNG", help="save a PNG of the last frame (use with --frames)")
    ap.add_argument("--version", action="version", version=f"hourglass {__version__}")
    return ap.parse_args(argv)


def overrides_from_args(args):
    ov = {}
    if args.mode:
        ov["mode"] = args.mode
    if args.time:
        ov["mode"] = "timer"
        ov.setdefault("timer", {}).update({"duration": args.time, "until": None})
    if args.until:
        ov["mode"] = "timer"
        ov.setdefault("timer", {})["until"] = args.until
    if args.particles is not None:
        ov["mode"] = "particles"
        ov["particles"] = {"count": args.particles}
    if args.time_scale is not None:
        ov.setdefault("timer", {})["time_scale"] = args.time_scale
    if args.tilt is not None:
        ov["physics"] = {"tilt": args.tilt}
    return ov


def fmt_hms(seconds):
    seconds = int(math.ceil(max(seconds, 0)))
    h, rem = divmod(seconds, 3600)
    m, s = divmod(rem, 60)
    return f"{h:02d}:{m:02d}:{s:02d}"


def smoothstep(t):
    t = min(max(t, 0.0), 1.0)
    return t * t * (3 - 2 * t)


def make_beep(pg):
    try:
        if not pg.mixer.get_init():
            pg.mixer.init(frequency=22050, size=-16, channels=2)
        freq, size, channels = pg.mixer.get_init()
        t = np.linspace(0, 0.9, int(freq * 0.9), endpoint=False)
        env = np.exp(-3.5 * t)
        wave = (np.sin(2 * math.pi * 880 * t) + 0.5 * np.sin(2 * math.pi * 1320 * t)) * env
        wave = (wave * 0.35 * 32767).astype(np.int16)
        if channels == 2:
            wave = np.stack([wave, wave], axis=1)
        return pg.sndarray.make_sound(np.ascontiguousarray(wave))
    except Exception:
        return None


class App:
    def __init__(self, pg, cfg, args, config_path):
        self.pg = pg
        self.args = args
        self.config_path = config_path
        self.cfg = cfg
        self.clock = pg.time.Clock()
        self.beep = None
        self.screen = None
        self.fullscreen = cfg["window"]["fullscreen"]
        self.show_hud = cfg["window"]["show_hud"]
        self.rebuild()

    # -- (re)build ------------------------------------------------------
    def rebuild(self, new_cfg=None):
        from .render import Renderer
        if new_cfg is not None:
            self.cfg = new_cfg
        cfg = self.cfg
        t0 = time.time()
        self.world = build_world(cfg, self.args.seed)
        print(self.world.describe())
        print(f"[hourglass] world built in {time.time() - t0:.1f}s")
        w = self.world
        self.base_tilt = -cfg["physics"]["tilt"]            # CCW degrees on screen
        self.tilt = self.base_tilt
        self.flip_t = None                                   # None or progress 0..1
        self.flip_from = 0.0
        self.paused = False
        self.finished_announced = False
        self.finish_time = None
        self.shadow_on = cfg["appearance"]["shadows"]["enabled"]
        self.renderer = Renderer(self.pg, cfg, w.geom, w.sim.r)
        self.renderer.shadow_on = self.shadow_on
        self._open_window()
        self.renderer.resize(*self.screen.get_size(), static_tilt_deg=self.base_tilt)
        if w.gov:
            up, _ = w.sim.counts()
            w.gov.start_run(up, w.sim.n)
        if cfg["timer"]["finish_sound"] and self.beep is None and cfg["mode"] == "timer":
            self.beep = make_beep(self.pg)
        self.fps_smooth = float(cfg["window"]["fps"])

    def _open_window(self):
        pg = self.pg
        wc = self.cfg["window"]
        flags = 0
        size = (wc["width"], wc["height"])
        if self.fullscreen:
            flags |= pg.FULLSCREEN
            size = (0, 0)
        elif wc["resizable"]:
            flags |= pg.RESIZABLE
        title = wc["title"]
        pg.display.set_caption(title)
        if self.screen is not None and not self.fullscreen and \
                self.screen.get_size() == size:
            return
        try:
            if wc["vsync"]:
                self.screen = pg.display.set_mode(size, flags, vsync=1)
            else:
                self.screen = pg.display.set_mode(size, flags)
        except Exception:
            self.screen = pg.display.set_mode(size, flags)

    # -- actions --------------------------------------------------------
    def flip(self):
        if self.flip_t is not None:
            return
        w = self.world
        if w.gov:
            w.gov.stop_run()
        self.flip_t = 0.0
        self.flip_from = self.tilt
        self.finished_announced = False
        self.finish_time = None

    def _update_flip(self, dt):
        if self.flip_t is None:
            return
        dur = self.cfg["timer"]["flip_duration"]
        self.flip_t += dt / dur
        p = smoothstep(self.flip_t)
        self.tilt = self.flip_from + 180.0 * p
        if self.flip_t >= 1.0:
            self.flip_t = None
            self.tilt = self.flip_from + 180.0
            self.base_tilt = self.tilt
            w = self.world
            if w.gov:
                up, _ = w.sim.counts()
                if up > 0:
                    w.gov.start_run(up, w.sim.n)

    def toggle_fullscreen(self):
        self.fullscreen = not self.fullscreen
        self.screen = None
        self._open_window()
        self.renderer.resize(*self.screen.get_size(), static_tilt_deg=self.base_tilt)

    def reload(self):
        new_cfg = self.cfg
        if self.config_path:
            try:
                new_cfg = apply_overrides(load_config(self.config_path),
                                          overrides_from_args(self.args))
            except ConfigError as exc:
                print(f"[hourglass] reload failed: {exc}", file=sys.stderr)
                return
        try:
            self.rebuild(new_cfg)
        except ConfigError as exc:
            print(f"[hourglass] restart failed: {exc}", file=sys.stderr)

    # -- main loop ------------------------------------------------------
    def handle_events(self):
        pg = self.pg
        for ev in pg.event.get():
            if ev.type == pg.QUIT:
                return False
            if ev.type == pg.VIDEORESIZE:
                self.screen = pg.display.get_surface()
                self.renderer.resize(*self.screen.get_size(), static_tilt_deg=self.base_tilt)
            elif ev.type == pg.KEYDOWN:
                k = ev.key
                if k in (pg.K_ESCAPE, pg.K_q):
                    return False
                elif k == pg.K_SPACE:
                    self.paused = not self.paused
                elif k == pg.K_f:
                    self.flip()
                elif k == pg.K_r:
                    self.reload()
                elif k == pg.K_h:
                    self.show_hud = not self.show_hud
                elif k == pg.K_s:
                    self.renderer.shadow_on = not self.renderer.shadow_on
                elif k == pg.K_F11:
                    self.toggle_fullscreen()
                elif k == pg.K_LEFT and self.flip_t is None:
                    self.tilt += 5.0
                    self.base_tilt = self.tilt
                elif k == pg.K_RIGHT and self.flip_t is None:
                    self.tilt -= 5.0
                    self.base_tilt = self.tilt
                elif k == pg.K_UP and self.flip_t is None:
                    self.tilt = self.base_tilt = 0.0
        return True

    def hud_lines(self):
        w = self.world
        sim = w.sim
        up, down = sim.counts()
        lines = []
        if w.mode == "timer" and w.gov:
            g = w.gov
            if self.flip_t is not None:
                lines.append("Flipping...")
            elif g.finished:
                lines.append("Time left: 00:00:00   - time's up -")
            else:
                lines.append(f"Time left: {fmt_hms(g.remaining())}")
            if w.until:
                lines.append(f"Ends at: {w.until:%Y-%m-%d %H:%M:%S}")
        else:
            lines.append(f"Particle mode: {sim.n} grains")
        lines.append(f"Upper: {up}   Lower: {down}")
        lines.append(f"FPS: {self.fps_smooth:4.0f}" + ("   [paused]" if self.paused else ""))
        return lines

    def run(self, max_frames=None, screenshot=None):
        pg = self.pg
        w = self.world
        fixed = max_frames is not None
        frame = 0
        running = True
        while running:
            if fixed:
                dt = 1.0 / 60.0
                self.clock.tick()
            else:
                dt = self.clock.tick(self.cfg["window"]["fps"]) / 1000.0
            dt = min(max(dt, 1e-4), 0.25)
            if dt > 0:
                self.fps_smooth += (1.0 / dt - self.fps_smooth) * 0.05
            running = self.handle_events()
            w = self.world

            if not self.paused:
                self._update_flip(dt)
                w.sim.tilt = math.radians(self.tilt)
                w.sim.step(min(dt, 1.0 / 30.0))
                if w.gov and w.gov.active:
                    up, _ = w.sim.counts()
                    w.gov.update(dt, up)
                    self._check_finish(dt)
                elif w.gov and self.finish_time is not None:
                    self._check_finish(dt)

            shake = (0.0, 0.0)
            amp = self.cfg["physics"]["vibration"]["amplitude"]
            if amp > 0 and not self.paused:
                a = 3.0 * min(1.0, amp)
                f = self.cfg["physics"]["vibration"]["frequency"]
                ph = 2 * math.pi * f * w.sim.time
                shake = (a * math.sin(ph), a * math.sin(ph * 1.13 + 0.7))

            hud = self.hud_lines() if self.show_hud else None
            self.renderer.draw(self.screen, w.sim.pos, self.tilt, shake, hud,
                               HINT if self.show_hud else None)
            pg.display.flip()

            frame += 1
            if fixed and frame >= max_frames:
                break
        if screenshot:
            pg.image.save(self.screen, screenshot)
            print(f"[hourglass] saved {screenshot}")

    def _check_finish(self, dt):
        w = self.world
        g = w.gov
        t = self.cfg["timer"]
        if g.finished and not self.finished_announced:
            self.finished_announced = True
            self.finish_time = 0.0
            print("[hourglass] time's up")
            if t["finish_sound"] and self.beep:
                try:
                    self.beep.play()
                except Exception:
                    pass
        if self.finished_announced and self.finish_time is not None:
            self.finish_time += dt
            if t["on_finish"] == "exit" and self.finish_time > 2.0:
                self.pg.event.post(self.pg.event.Event(self.pg.QUIT))
            elif t["on_finish"] == "flip" and self.finish_time > t["restart_delay"]:
                self.finish_time = None
                self.flip()


def main(argv=None):
    args = parse_args(argv)
    try:
        cfg = apply_overrides(load_config(args.config), overrides_from_args(args)) \
            if overrides_from_args(args) else load_config(args.config)
        if args.check:
            world = build_world(cfg, args.seed)
            print(world.describe())
            print("[hourglass] configuration OK")
            return 0
    except ConfigError as exc:
        print(f"[hourglass] error: {exc}", file=sys.stderr)
        return 2

    if args.frames and "SDL_VIDEODRIVER" not in os.environ and not os.environ.get("DISPLAY") \
            and sys.platform.startswith("linux"):
        os.environ["SDL_VIDEODRIVER"] = "dummy"
    os.environ.setdefault("PYGAME_HIDE_SUPPORT_PROMPT", "1")
    try:
        import pygame
    except ImportError:
        print("[hourglass] pygame is not installed.  Run:  pip install -r requirements.txt",
              file=sys.stderr)
        return 3
    pygame.init()
    try:
        app = App(pygame, cfg, args, args.config)
        app.run(max_frames=args.frames, screenshot=args.screenshot)
    except ConfigError as exc:
        print(f"[hourglass] error: {exc}", file=sys.stderr)
        return 2
    except KeyboardInterrupt:
        pass
    finally:
        pygame.quit()
    return 0


if __name__ == "__main__":
    sys.exit(main())
