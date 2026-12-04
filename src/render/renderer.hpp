// Draws the hourglass.  Layers (bottom to top):
//   backdrop        background, glass shadow, glass fill          (changes only when the view changes)
//   grain shadows   soft discs under the grains
//   grains          shaded discs
//   overlay         outline, caps, glass highlights, text         (changes only when the view or text changes)
// The same layers can be drawn in software into a Framebuffer or, on the GPU path,
// as sprite quads (build_grain_batch) on top of cached backdrop/overlay textures.
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "../core/config.hpp"
#include "../core/geometry.hpp"
#include "../core/physics.hpp"
#include "framebuffer.hpp"

namespace hg {

// Glass frame -> pixels.  angle is the counter-clockwise rotation of the glass on screen.
struct View {
    int w = 0, h = 0;
    double scale = 1, cx = 0, cy = 0, angle = 0;
    Vec2 to_pixel(double x, double y) const;
    Vec2 to_world(double px, double py) const;
    bool operator==(const View& o) const {
        return w == o.w && h == o.h && scale == o.scale && cx == o.cx && cy == o.cy && angle == o.angle;
    }
    bool operator!=(const View& o) const { return !(*this == o); }
};

// Fits the (possibly rotated) glass into a w x h window.
// fit_angle (default: angle) sets the zoom; pass a fixed value to keep the scale constant while rotating.
View make_view(int w, int h, const Geometry& geom, const Config& cfg, double angle,
               double fit_angle = std::nan(""));

struct GrainVertex {
    float x, y, u, v;
    uint8_t r, g, b, a;
};

struct HudLine {
    std::string text;
    int scale = 2;
};

class Renderer {
public:
    Renderer(const Config& cfg, const Geometry& geom);

    void draw_backdrop(Framebuffer& fb, const View& view) const;
    void draw_overlay(Framebuffer& fb, const View& view) const;  // fb is cleared to transparent first
    void draw_hud(Framebuffer& fb, const std::vector<HudLine>& lines) const;
    void draw_grain_shadows(Framebuffer& fb, const View& view, const Simulation& sim) const;
    void draw_grains(Framebuffer& fb, const View& view, const Simulation& sim) const;
    // Convenience: every layer into `out` (used for screenshots and the software path).
    void draw_frame(Framebuffer& out, const View& view, const Simulation& sim,
                    const std::vector<HudLine>& hud) const;

    // GPU path: two triangle batches (shadows first, then grains) sharing one sprite sheet
    // layout: sprite texture = grain_sprite(), shadow texture = shadow_sprite().
    void build_grain_batch(const View& view, const Simulation& sim, std::vector<GrainVertex>& shadow_verts,
                           std::vector<GrainVertex>& grain_verts) const;
    static Framebuffer grain_sprite(int size);   // white shading, alpha = coverage
    static Framebuffer shadow_sprite(int size);  // black, soft alpha

    Color grain_color(int index) const;  // base colour with per-grain brightness jitter
    Color hud_color() const;
    Color background_at(double t) const;  // t = 0 top .. 1 bottom
    bool particle_shadows() const { return cfg_.appearance.shadows.enabled && cfg_.appearance.shadows.particle_shadows; }

    // Shading of a unit sphere lit from the top left: u, v in [-1, 1] (v down).  Returns 0..1.
    static double grain_shade(double u, double v);

private:
    const Config cfg_;
    const Geometry& geom_;
    Color bg_, bg2_, outline_, glass_, cap_, particle_, shadow_;
    bool has_bg2_ = false;
    double plate_half_width_() const;
    void silhouette(std::vector<float>& mask, const View& view, int slack) const;
};

}  // namespace hg
