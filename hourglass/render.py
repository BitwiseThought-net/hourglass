"""pygame renderer: background, shadows, glass, grains and HUD."""
from __future__ import annotations

import math

import numpy as np

from .config import parse_color

SS = 2                       # supersampling factor for the glass sprites
SHADE_LEVELS = 8
RADIUS_BINS = 4


def _shade(color, f):
    return tuple(int(min(max(c * f, 0), 255)) for c in color[:3])


class Renderer:
    def __init__(self, pg, cfg, geom, radii):
        self.pg = pg
        self.geom = geom
        ap = cfg["appearance"]
        self.ap = ap
        self.win = cfg["window"]
        self.bg = parse_color(ap["background_color"], "background_color")
        self.bg2 = parse_color(ap["background_color2"], "background_color2")
        self.outline = parse_color(ap["outline_color"], "outline_color")
        self.glass = parse_color(ap["glass_color"], "glass_color")
        self.cap_col = parse_color(ap["cap_color"], "cap_color") or self.outline
        self.grain = parse_color(ap["particle_color"], "particle_color")
        sh = ap["shadows"]
        self.shadow_on = sh["enabled"]
        self.shadow_col = parse_color(sh["color"], "shadows.color")
        self.shadow_alpha = int(255 * sh["opacity"])
        self.shadow_off = sh["offset"]
        self.shadow_blur = int(sh["blur"])
        self.shadow_grains = sh["particle_shadows"]
        self.hud_col = parse_color(self.win["hud_color"], "hud_color")
        if self.hud_col is None:
            lum = 0.299 * self.bg[0] + 0.587 * self.bg[1] + 0.114 * self.bg[2]
            self.hud_col = (40, 40, 52, 255) if lum > 140 else (200, 204, 214, 255)
        self.cap_h = ap["cap_height"]
        self.over = 18.0
        self.radii = radii
        self.r_mean = float(np.mean(radii)) if len(radii) else 1.0

        rng = np.random.default_rng(12345)
        n = len(radii)
        var = ap["particle_color_variation"]
        f = 1.0 + var * rng.uniform(-1, 1, n)
        self.shade_idx = np.clip(((f - (1 - var)) / max(2 * var, 1e-9) * (SHADE_LEVELS - 1)).round(),
                                 0, SHADE_LEVELS - 1).astype(int) if var > 0 else np.zeros(n, int)
        self.shade_factor = [1.0 + var * (2.0 * k / (SHADE_LEVELS - 1) - 1.0)
                             for k in range(SHADE_LEVELS)]
        if n:
            lo, hi = float(radii.min()), float(radii.max())
            span = max(hi - lo, 1e-9)
            self.rbin = np.clip(((radii - lo) / span * (RADIUS_BINS - 1)).round(),
                                0, RADIUS_BINS - 1).astype(int)
            self.rbin_r = [lo + span * k / (RADIUS_BINS - 1) for k in range(RADIUS_BINS)]
        else:
            self.rbin = np.zeros(0, int)
            self.rbin_r = [1.0] * RADIUS_BINS
        self.font = None
        self.size = (0, 0)
        self._rot_cache = {}

    # ------------------------------------------------------------------
    def resize(self, w, h, static_tilt_deg=0.0):
        pg = self.pg
        self.size = (w, h)
        g = self.geom
        ext_x = g.wm + self.over + 10
        ext_y = g.H / 2 + self.cap_h + 6
        th = math.radians(static_tilt_deg)
        bx = abs(math.cos(th)) * ext_x + abs(math.sin(th)) * ext_y
        by = abs(math.sin(th)) * ext_x + abs(math.cos(th)) * ext_y
        self.scale = min(w * 0.94 / (2 * bx), h * 0.94 / (2 * by))
        self.ext_x, self.ext_y = ext_x, ext_y
        self.sprite_size = (int(2 * ext_x * self.scale) + 2, int(2 * ext_y * self.scale) + 2)
        self._rot_cache.clear()
        self._build_background()
        self._build_glass_sprites()
        self._build_grain_sprites()
        fs = max(14, int(min(w, h) * 0.028))
        try:
            self.font = pg.font.Font(None, int(fs * 1.25))
        except Exception:                                  # pragma: no cover
            self.font = None

    def _to_px(self, x, y, ss=SS):
        s = self.scale * ss
        return ((x + self.ext_x) * s, (self.ext_y - y) * s)

    def _build_background(self):
        pg = self.pg
        w, h = self.size
        surf = pg.Surface((w, h))
        if self.bg2 is None:
            surf.fill(self.bg[:3])
        else:
            a, b = self.bg[:3], self.bg2[:3]
            for y in range(h):
                t = y / max(h - 1, 1)
                col = tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))
                pg.draw.line(surf, col, (0, y), (w, y))
        self.background = surf.convert() if hasattr(surf, "convert") else surf

    def _glass_polygon_px(self, ss=SS):
        return [self._to_px(x, y, ss) for x, y in self.geom.polygon]

    def _caps_rects(self, ss=SS):
        g = self.geom
        s = self.scale * ss
        wd = (g.wm + self.over) * 2 * s
        ch = self.cap_h * s
        x0, _ = self._to_px(-(g.wm + self.over), 0, ss)
        _, ytop = self._to_px(0, g.H / 2 + self.cap_h, ss)
        _, ybot = self._to_px(0, -g.H / 2, ss)
        return [(x0, ytop, wd, ch), (x0, ybot, wd, ch)]

    def _build_glass_sprites(self):
        pg = self.pg
        w, h = self.sprite_size
        big = (w * SS, h * SS)
        lw = max(1, int(round(self.ap["outline_width"] * self.scale * SS)))
        poly = self._glass_polygon_px()

        # interior fill (drawn behind the sand)
        back = pg.Surface(big, pg.SRCALPHA)
        a = int(255 * self.ap["glass_opacity"])
        pg.draw.polygon(back, self.glass[:3] + (a,), poly)
        self.glass_back = self._down(back, (w, h))

        # interior mask (used to clip grain shadows)
        mask = pg.Surface(big, pg.SRCALPHA)
        pg.draw.polygon(mask, (255, 255, 255, 255), poly)
        self.glass_mask = self._down(mask, (w, h))

        # front: highlights, outline, caps
        front = pg.Surface(big, pg.SRCALPHA)
        if self.ap["glass_highlights"]:
            g = self.geom
            ys = np.linspace(g.y_neck + g.hb * 0.08, g.H / 2 - g.hb * 0.05, 50)
            for ysign in (1, -1):
                pts = [self._to_px(-float(g.half_width(y)) * 0.86, ysign * y) for y in ys]
                pg.draw.lines(front, (255, 255, 255, 70), False, pts, max(2, lw))
        pg.draw.polygon(front, self.outline, poly, lw)
        for (x, y, rw, rh) in self._caps_rects():
            pg.draw.rect(front, self.cap_col[:3] + (255,), (int(x), int(y), int(rw), int(rh)),
                         0, border_radius=int(rh * 0.35))
        self.glass_front = self._down(front, (w, h))

        # silhouette for the drop shadow
        sil = pg.Surface(big, pg.SRCALPHA)
        sc = self.shadow_col[:3] + (255,)
        pg.draw.polygon(sil, sc, poly)
        pg.draw.polygon(sil, sc, poly, lw)
        for (x, y, rw, rh) in self._caps_rects():
            pg.draw.rect(sil, sc, (int(x), int(y), int(rw), int(rh)), 0)
        self.shadow_src = self._down(sil, (w, h))

    def _down(self, surf, size):
        out = self.pg.transform.smoothscale(surf, size)
        return out.convert_alpha() if hasattr(out, "convert_alpha") else out

    def _build_grain_sprites(self):
        pg = self.pg
        op = int(255 * self.ap["particle_opacity"])
        shading = self.ap["particle_shading"]
        self.grain_sprites = {}
        self.grain_half = {}
        self.shadow_sprites = {}
        for rb, r in enumerate(self.rbin_r):
            rp = max(r * self.scale, 0.6)
            d = int(math.ceil(rp * 2)) + 2
            for k, fac in enumerate(self.shade_factor):
                s = pg.Surface((d, d), pg.SRCALPHA)
                c = (d / 2.0, d / 2.0)
                base = _shade(self.grain, fac)
                if shading and rp >= 2.5:
                    pg.draw.circle(s, _shade(base, 0.62) + (op,), c, rp)
                    pg.draw.circle(s, base + (op,), (c[0] + rp * 0.06, c[1] + rp * 0.06), rp * 0.86)
                    pg.draw.circle(s, _shade(base, 1.35) + (op,),
                                   (c[0] - rp * 0.28, c[1] - rp * 0.28), max(rp * 0.30, 0.8))
                else:
                    pg.draw.circle(s, base + (op,), c, rp)
                self.grain_sprites[(rb, k)] = s.convert_alpha() if hasattr(s, "convert_alpha") else s
            self.grain_half[rb] = d / 2.0
            sh = pg.Surface((d, d), pg.SRCALPHA)
            pg.draw.circle(sh, self.shadow_col[:3] + (self.shadow_alpha,), (d / 2.0, d / 2.0), rp)
            self.shadow_sprites[rb] = sh

    # ------------------------------------------------------------------
    def _rotated(self, key, surf, angle):
        ck = (key, round(angle * 4))
        got = self._rot_cache.get(ck)
        if got is None:
            if abs(angle) < 1e-3:
                got = surf
            else:
                got = self.pg.transform.rotozoom(surf, angle, 1.0)
            if len(self._rot_cache) > 400:
                self._rot_cache.clear()
            self._rot_cache[ck] = got
        return got

    def _blurred_shadow(self, angle):
        ck = ("shadow", round(angle * 4))
        got = self._rot_cache.get(ck)
        if got is None:
            rot = self._rotated("sil", self.shadow_src, angle)
            f = max(1, self.shadow_blur)
            if f > 1:
                w, h = rot.get_size()
                small = self.pg.transform.smoothscale(rot, (max(w // f, 1), max(h // f, 1)))
                small = self.pg.transform.smoothscale(small, (max(w // (f * 2), 1), max(h // (f * 2), 1)))
                rot = self.pg.transform.smoothscale(small, (w, h))
            rot = rot.copy()
            rot.fill((255, 255, 255, self.shadow_alpha), special_flags=self.pg.BLEND_RGBA_MULT)
            self._rot_cache[ck] = rot
            got = rot
        return got

    def draw(self, screen, pos, tilt_ccw_deg, shake=(0.0, 0.0), hud=None, hint=None):
        pg = self.pg
        w, h = self.size
        screen.blit(self.background, (0, 0))
        cx = w / 2.0 + shake[0]
        cy = h / 2.0 + shake[1]

        if self.shadow_on:
            sh = self._blurred_shadow(tilt_ccw_deg)
            rw, rh = sh.get_size()
            screen.blit(sh, (cx - rw / 2 + self.shadow_off[0], cy - rh / 2 + self.shadow_off[1]))

        back = self._rotated("back", self.glass_back, tilt_ccw_deg)
        rw, rh = back.get_size()
        origin = (cx - rw / 2, cy - rh / 2)
        screen.blit(back, origin)

        n = len(pos)
        if n:
            th = math.radians(tilt_ccw_deg)
            c, s = math.cos(th), math.sin(th)
            sx = cx + self.scale * (pos[:, 0] * c - pos[:, 1] * s)
            sy = cy - self.scale * (pos[:, 0] * s + pos[:, 1] * c)
            rbin = self.rbin[:n]
            shade = self.shade_idx[:n]
            if self.shadow_on and self.shadow_grains:
                layer = pg.Surface((rw, rh), pg.SRCALPHA)
                ox = self.shadow_off[0] * 0.35
                oy = self.shadow_off[1] * 0.35
                lx = (sx - origin[0] + ox).tolist()
                ly = (sy - origin[1] + oy).tolist()
                rb = rbin.tolist()
                seq = [(self.shadow_sprites[b], (x - self.grain_half[b], y - self.grain_half[b]))
                       for x, y, b in zip(lx, ly, rb)]
                layer.blits(seq, False)
                mask = self._rotated("mask", self.glass_mask, tilt_ccw_deg)
                layer.blit(mask, (0, 0), special_flags=pg.BLEND_RGBA_MIN)
                screen.blit(layer, origin)
            xs = sx.tolist()
            ys = sy.tolist()
            rb = rbin.tolist()
            sd = shade.tolist()
            sprites = self.grain_sprites
            half = self.grain_half
            seq = [(sprites[(b, k)], (x - half[b], y - half[b]))
                   for x, y, b, k in zip(xs, ys, rb, sd)]
            screen.blits(seq, False)

        front = self._rotated("front", self.glass_front, tilt_ccw_deg)
        screen.blit(front, origin)

        if hud and self.font:
            self._draw_text(screen, hud, hint)

    def _draw_text(self, screen, lines, hint):
        y = 10
        for i, line in enumerate(lines):
            img = self.font.render(line, True, self.hud_col[:3])
            screen.blit(img, (12, y))
            y += img.get_height() + 2
        if hint:
            hint = [hint] if isinstance(hint, str) else list(hint)
            imgs = [self.font.render(t, True, self.hud_col[:3]) for t in hint]
            y = self.size[1] - sum(i.get_height() + 2 for i in imgs) - 6
            for img in imgs:
                screen.blit(img, (12, y))
                y += img.get_height() + 2
