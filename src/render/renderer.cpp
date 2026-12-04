#include "renderer.hpp"

#include <algorithm>
#include <cmath>

#include "font.hpp"

namespace hg {

Vec2 View::to_pixel(double x, double y) const {
    const double c = std::cos(angle), s = std::sin(angle);
    const double xr = x * c - y * s, yr = x * s + y * c;
    return {cx + xr * scale, cy - yr * scale};
}

Vec2 View::to_world(double px, double py) const {
    const double c = std::cos(angle), s = std::sin(angle);
    const double xr = (px - cx) / scale, yr = (cy - py) / scale;
    return {xr * c + yr * s, -xr * s + yr * c};
}

View make_view(int w, int h, const Geometry& geom, const Config& cfg, double angle,
              double fit_angle) {
    if (std::isnan(fit_angle)) fit_angle = angle;  // scale follows the angle unless told otherwise
    const double ow = cfg.appearance.outline_width;
    const double hw = geom.wm + ow + 12.0;
    const double hh = geom.H / 2 + cfg.appearance.cap_height + 2.0;
    const double ex = std::fabs(std::cos(fit_angle)) * hw + std::fabs(std::sin(fit_angle)) * hh;
    const double ey = std::fabs(std::sin(fit_angle)) * hw + std::fabs(std::cos(fit_angle)) * hh;
    const double margin = 0.05 * std::min(w, h);
    View v;
    v.w = w;
    v.h = h;
    v.scale = std::max(0.01, std::min((w - 2 * margin) / (2 * ex), (h - 2 * margin) / (2 * ey)));
    v.cx = w / 2.0;
    v.cy = h / 2.0;
    v.angle = angle;
    return v;
}

namespace {

inline double smooth(double t) {
    t = clampd(t, 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

// Signed distance to a rounded box centred at (cx, cy); negative inside.
inline double rounded_box(double x, double y, double cx, double cy, double hx, double hy, double rad) {
    const double qx = std::fabs(x - cx) - (hx - rad), qy = std::fabs(y - cy) - (hy - rad);
    const double ox = std::max(qx, 0.0), oy = std::max(qy, 0.0);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0) - rad;
}

inline double hash01(unsigned x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return (x & 0xFFFFFF) / 16777216.0;
}

Color mix(const Color& a, const Color& b, double t) {
    auto m = [&](int x, int y) { return static_cast<int>(std::lround(x + (y - x) * t)); };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}

// Pixel bounds of the rotated glass (plus slack), clipped to the image.
struct Box { int x0, y0, x1, y1; };
Box glass_box(const View& v, const Geometry& g, const Config& cfg, int slack) {
    const double hw = g.wm + cfg.appearance.outline_width + 14.0;
    const double hh = g.H / 2 + cfg.appearance.cap_height + 4.0;
    double minx = 1e30, miny = 1e30, maxx = -1e30, maxy = -1e30;
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sy = -1; sy <= 1; sy += 2) {
            const Vec2 p = v.to_pixel(sx * hw, sy * hh);
            minx = std::min(minx, p.x); maxx = std::max(maxx, p.x);
            miny = std::min(miny, p.y); maxy = std::max(maxy, p.y);
        }
    return {std::max(0, static_cast<int>(std::floor(minx)) - slack),
            std::max(0, static_cast<int>(std::floor(miny)) - slack),
            std::min(v.w, static_cast<int>(std::ceil(maxx)) + slack),
            std::min(v.h, static_cast<int>(std::ceil(maxy)) + slack)};
}

}  // namespace

Renderer::Renderer(const Config& cfg, const Geometry& geom) : cfg_(cfg), geom_(geom) {
    const AppearanceCfg& a = cfg.appearance;
    bg_ = color_of(a.background_color, "appearance.background_color");
    has_bg2_ = !a.background_color2.empty();
    bg2_ = has_bg2_ ? color_of(a.background_color2, "appearance.background_color2") : bg_;
    outline_ = color_of(a.outline_color, "appearance.outline_color");
    glass_ = color_of(a.glass_color, "appearance.glass_color");
    cap_ = a.cap_color.empty() ? outline_ : color_of(a.cap_color, "appearance.cap_color");
    particle_ = color_of(a.particle_color, "appearance.particle_color");
    shadow_ = color_of(a.shadows.color, "appearance.shadows.color");
}

Color Renderer::background_at(double t) const { return mix(bg_, bg2_, clampd(t, 0.0, 1.0)); }

Color Renderer::hud_color() const {
    if (!cfg_.display.hud_color.empty()) return color_of(cfg_.display.hud_color, "display.hud_color");
    const Color mid = mix(bg_, bg2_, 0.5);
    const double lum = 0.2126 * mid.r + 0.7152 * mid.g + 0.0722 * mid.b;
    return lum > 140 ? Color{20, 22, 28, 235} : Color{235, 238, 245, 235};
}

Color Renderer::grain_color(int i) const {
    const double var = cfg_.appearance.particle_color_variation;
    const double j = 1.0 + var * (hash01(static_cast<unsigned>(i) * 2654435761u + 17u) * 2 - 1);
    auto ch = [&](int c) { return static_cast<int>(clampd(std::lround(c * j), 0, 255)); };
    return {ch(particle_.r), ch(particle_.g), ch(particle_.b),
            static_cast<int>(std::lround(clampd(cfg_.appearance.particle_opacity, 0, 1) * particle_.a))};
}

double Renderer::grain_shade(double u, double v) {
    const double rho2 = u * u + v * v;
    if (rho2 >= 1.0) return 0.0;
    const double nz = std::sqrt(1.0 - rho2);
    // light direction (-0.45, -0.55, 0.70), pre-normalised
    const double len = std::sqrt(0.45 * 0.45 + 0.55 * 0.55 + 0.70 * 0.70);
    const double diff = std::max(0.0, (-0.45 * u + -0.55 * v + 0.70 * nz) / len);
    const double s = (0.62 + 0.38 * diff) * (0.85 + 0.15 * nz);
    return clampd(s, 0.0, 1.0);
}

// ------------------------------------------------------------------ backdrop
void Renderer::silhouette(std::vector<float>& mask, const View& view, int slack) const {
    const double ow = cfg_.appearance.outline_width, ch = cfg_.appearance.cap_height;
    const double ph = plate_half_width_();
    mask.assign(static_cast<size_t>(view.w) * view.h, 0.0f);
    const Box b = glass_box(view, geom_, cfg_, slack);
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            const Vec2 p = view.to_world(x + 0.5, y + 0.5);
            const double d = geom_.sample(p.x, p.y).d;
            double cov = clampd((d + ow) * view.scale + 0.5, 0.0, 1.0);
            if (ch > 0) {
                for (int sgn = -1; sgn <= 1; sgn += 2) {
                    const double sd = rounded_box(p.x, p.y, 0, sgn * (geom_.H / 2 + ch / 2), ph,
                                                  ch / 2 + 1.0, std::min(8.0, ch / 2));
                    cov = std::max(cov, clampd(-sd * view.scale + 0.5, 0.0, 1.0));
                }
            }
            mask[static_cast<size_t>(y) * view.w + x] = static_cast<float>(cov);
        }
    }
}

double Renderer::plate_half_width_() const { return geom_.wm + cfg_.appearance.outline_width + 10.0; }

void Renderer::draw_backdrop(Framebuffer& fb, const View& view) const {
    for (int y = 0; y < fb.h; ++y) {
        const Color c = background_at(fb.h > 1 ? static_cast<double>(y) / (fb.h - 1) : 0.0);
        for (int x = 0; x < fb.w; ++x) {
            uint8_t* p = fb.at(x, y);
            p[0] = static_cast<uint8_t>(c.r);
            p[1] = static_cast<uint8_t>(c.g);
            p[2] = static_cast<uint8_t>(c.b);
            p[3] = 255;
        }
    }
    const ShadowCfg& sh = cfg_.appearance.shadows;
    if (sh.enabled && sh.opacity > 0) {
        std::vector<float> mask, tmp;
        const int rad = sh.blur;
        const Box bb = glass_box(view, geom_, cfg_, 2 * rad + 4);
        silhouette(mask, view, 2 * rad + 4);
        tmp.assign(mask.size(), 0.0f);
        // box blur with running sums, only inside the glass bounding box
        auto blur_pass = [&](bool horizontal) {
            const int n = horizontal ? bb.x1 - bb.x0 : bb.y1 - bb.y0;
            const int lines = horizontal ? bb.y1 - bb.y0 : bb.x1 - bb.x0;
            std::vector<float> pre(static_cast<size_t>(n) + 1);
            for (int l = 0; l < lines; ++l) {
                auto idx = [&](int k) {
                    return horizontal ? static_cast<size_t>(bb.y0 + l) * view.w + (bb.x0 + k)
                                      : static_cast<size_t>(bb.y0 + k) * view.w + (bb.x0 + l);
                };
                pre[0] = 0;
                for (int k = 0; k < n; ++k) pre[static_cast<size_t>(k) + 1] = pre[static_cast<size_t>(k)] + mask[idx(k)];
                for (int k = 0; k < n; ++k) {
                    const int lo = std::max(0, k - rad), hi = std::min(n - 1, k + rad);
                    tmp[idx(k)] = (pre[static_cast<size_t>(hi) + 1] - pre[static_cast<size_t>(lo)]) /
                                  static_cast<float>(2 * rad + 1);
                }
            }
            mask.swap(tmp);
        };
        if (rad > 0) {
            blur_pass(true);
            blur_pass(false);
            blur_pass(true);
            blur_pass(false);
        }
        const int ox = static_cast<int>(std::lround(sh.offset_x)), oy = static_cast<int>(std::lround(sh.offset_y));
        for (int y = 0; y < fb.h; ++y) {
            for (int x = 0; x < fb.w; ++x) {
                const int sx = x - ox, sy = y - oy;
                if (sx < 0 || sy < 0 || sx >= view.w || sy >= view.h) continue;
                const float m = mask[static_cast<size_t>(sy) * view.w + sx];
                if (m > 0.0f) fb.blend(x, y, shadow_, m * sh.opacity);
            }
        }
    }
    // glass fill
    const Box b = glass_box(view, geom_, cfg_, 2);
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            const Vec2 p = view.to_world(x + 0.5, y + 0.5);
            const double d = geom_.sample(p.x, p.y).d;
            const double cov = clampd(d * view.scale + 0.5, 0.0, 1.0);
            if (cov > 0) fb.blend(x, y, glass_, cov * cfg_.appearance.glass_opacity);
        }
    }
}

// ------------------------------------------------------------------- overlay
void Renderer::draw_overlay(Framebuffer& fb, const View& view) const {
    fb.clear({0, 0, 0, 0});
    const AppearanceCfg& a = cfg_.appearance;
    const double ow = a.outline_width, ch = a.cap_height;
    const double ph = plate_half_width_();
    const Box b = glass_box(view, geom_, cfg_, 2);
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            const Vec2 p = view.to_world(x + 0.5, y + 0.5);
            const SdfSample s = geom_.sample(p.x, p.y);
            if (a.glass_highlights && s.d > 0) {
                // soft streak along the wall that faces the light (left side of the glass frame)
                const double facing = smooth((s.nx - 0.25) / 0.5);
                const double band = 1.0 - std::fabs(s.d - 20.0) / 7.0;
                const double fade = clampd(1.0 - std::fabs(p.y) / (geom_.H / 2), 0.0, 1.0);
                const double hl = facing * clampd(band, 0.0, 1.0) * fade;
                if (hl > 0) fb.blend(x, y, {255, 255, 255, 255}, 0.30 * hl);
            }
            if (ow > 0) {
                const double t = -s.d;  // distance outside the inner wall
                const double cov = clampd(t * view.scale + 0.5, 0.0, 1.0) *
                                   clampd((ow - t) * view.scale + 0.5, 0.0, 1.0);
                if (cov > 0) fb.blend(x, y, outline_, cov);
            }
            if (ch > 0) {
                for (int sgn = -1; sgn <= 1; sgn += 2) {
                    const double sd = rounded_box(p.x, p.y, 0, sgn * (geom_.H / 2 + ch / 2), ph,
                                                  ch / 2 + 1.0, std::min(8.0, ch / 2));
                    const double cov = clampd(-sd * view.scale + 0.5, 0.0, 1.0);
                    if (cov > 0) fb.blend(x, y, cap_, cov);
                }
            }
        }
    }
}

void Renderer::draw_hud(Framebuffer& fb, const std::vector<HudLine>& lines) const {
    const Color c = hud_color();
    int y = 12;
    for (const HudLine& l : lines) {
        draw_text(fb, 14, y, l.text, c, l.scale);
        y += text_height(l.scale) + 6;
    }
}

// -------------------------------------------------------------------- grains
void Renderer::draw_grain_shadows(Framebuffer& fb, const View& view, const Simulation& sim) const {
    if (!particle_shadows()) return;
    const ShadowCfg& sh = cfg_.appearance.shadows;
    const double ox = sh.offset_x * 0.35, oy = sh.offset_y * 0.35;
    for (int i = 0; i < sim.n; ++i) {
        const Vec2 c = view.to_pixel(sim.px[i], sim.py[i]);
        const double rad = sim.r[i] * view.scale * 1.15;
        const double cx = c.x + ox, cy = c.y + oy;
        const int x0 = static_cast<int>(std::floor(cx - rad)), x1 = static_cast<int>(std::ceil(cx + rad));
        const int y0 = static_cast<int>(std::floor(cy - rad)), y1 = static_cast<int>(std::ceil(cy + rad));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const double rho = std::hypot(x + 0.5 - cx, y + 0.5 - cy) / rad;
                if (rho >= 1.0) continue;
                fb.blend(x, y, shadow_, smooth(1.0 - rho) * sh.opacity * 0.55);
            }
        }
    }
}

void Renderer::draw_grains(Framebuffer& fb, const View& view, const Simulation& sim) const {
    const bool shading = cfg_.appearance.particle_shading;
    for (int i = 0; i < sim.n; ++i) {
        const Vec2 c = view.to_pixel(sim.px[i], sim.py[i]);
        const double rad = sim.r[i] * view.scale;
        const Color base = grain_color(i);
        const int x0 = static_cast<int>(std::floor(c.x - rad - 1)), x1 = static_cast<int>(std::ceil(c.x + rad + 1));
        const int y0 = static_cast<int>(std::floor(c.y - rad - 1)), y1 = static_cast<int>(std::ceil(c.y + rad + 1));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const double dx = x + 0.5 - c.x, dy = y + 0.5 - c.y;
                const double dist = std::hypot(dx, dy);
                const double cov = clampd(rad - dist + 0.5, 0.0, 1.0);
                if (cov <= 0) continue;
                const double s = shading ? grain_shade(clampd(dx / rad, -0.999, 0.999) * 0.999,
                                                      clampd(dy / rad, -0.999, 0.999) * 0.999)
                                         : 1.0;
                // edge pixels outside the unit disc still get the rim shade
                const double shade = shading ? std::max(s, 0.55) : 1.0;
                const Color col = {static_cast<int>(std::lround(base.r * shade)),
                                   static_cast<int>(std::lround(base.g * shade)),
                                   static_cast<int>(std::lround(base.b * shade)), base.a};
                fb.blend(x, y, col, cov);
            }
        }
    }
}

void Renderer::draw_frame(Framebuffer& out, const View& view, const Simulation& sim,
                          const std::vector<HudLine>& hud) const {
    draw_backdrop(out, view);
    draw_grain_shadows(out, view, sim);
    draw_grains(out, view, sim);
    Framebuffer overlay(out.w, out.h);
    draw_overlay(overlay, view);
    draw_hud(overlay, hud);
    out.composite(overlay);
}

// ------------------------------------------------------------------ GPU batch
Framebuffer Renderer::grain_sprite(int size) {
    Framebuffer fb(size, size);
    const double rad = size / 2.0 - 1.0, c = size / 2.0;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const double dx = x + 0.5 - c, dy = y + 0.5 - c;
            const double dist = std::hypot(dx, dy);
            const double cov = clampd(rad - dist + 0.5, 0.0, 1.0);
            const double s = std::max(grain_shade(clampd(dx / rad, -0.999, 0.999) * 0.999,
                                                  clampd(dy / rad, -0.999, 0.999) * 0.999),
                                      0.55);
            uint8_t* p = fb.at(x, y);
            p[0] = p[1] = p[2] = static_cast<uint8_t>(std::lround(255.0 * s));
            p[3] = static_cast<uint8_t>(std::lround(255.0 * cov));
        }
    }
    return fb;
}

Framebuffer Renderer::shadow_sprite(int size) {
    Framebuffer fb(size, size);
    const double rad = size / 2.0, c = size / 2.0;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const double rho = std::hypot(x + 0.5 - c, y + 0.5 - c) / rad;
            uint8_t* p = fb.at(x, y);
            p[0] = p[1] = p[2] = 0;
            p[3] = static_cast<uint8_t>(std::lround(255.0 * (rho >= 1.0 ? 0.0 : smooth(1.0 - rho))));
        }
    }
    return fb;
}

void Renderer::build_grain_batch(const View& view, const Simulation& sim,
                                 std::vector<GrainVertex>& shadow_verts,
                                 std::vector<GrainVertex>& grain_verts) const {
    shadow_verts.clear();
    grain_verts.clear();
    const ShadowCfg& sh = cfg_.appearance.shadows;
    auto quad = [](std::vector<GrainVertex>& out, double cx, double cy, double half, const Color& c) {
        const uint8_t r = static_cast<uint8_t>(c.r), g = static_cast<uint8_t>(c.g),
                      b = static_cast<uint8_t>(c.b), a = static_cast<uint8_t>(c.a);
        const float x0 = static_cast<float>(cx - half), x1 = static_cast<float>(cx + half);
        const float y0 = static_cast<float>(cy - half), y1 = static_cast<float>(cy + half);
        // two triangles per grain: (tl, tr, bl) and (tr, br, bl)
        out.push_back({x0, y0, 0, 0, r, g, b, a});
        out.push_back({x1, y0, 1, 0, r, g, b, a});
        out.push_back({x0, y1, 0, 1, r, g, b, a});
        out.push_back({x1, y0, 1, 0, r, g, b, a});
        out.push_back({x1, y1, 1, 1, r, g, b, a});
        out.push_back({x0, y1, 0, 1, r, g, b, a});
    };
    const bool shadows = particle_shadows();
    const double ox = sh.offset_x * 0.35, oy = sh.offset_y * 0.35;
    const int shadow_alpha = static_cast<int>(std::lround(255.0 * clampd(sh.opacity * 0.55, 0.0, 1.0)));
    for (int i = 0; i < sim.n; ++i) {
        const Vec2 c = view.to_pixel(sim.px[i], sim.py[i]);
        const double rad = sim.r[i] * view.scale;
        if (shadows) quad(shadow_verts, c.x + ox, c.y + oy, rad * 1.15, {shadow_.r, shadow_.g, shadow_.b, shadow_alpha});
        // the sprite keeps a one texel margin: size 32 -> disc radius 15
        quad(grain_verts, c.x, c.y, rad * 16.0 / 15.0, grain_color(i));
    }
}

}  // namespace hg
