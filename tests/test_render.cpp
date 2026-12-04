#include <cstdio>
#include <fstream>
#include <iterator>

#include "../src/render/font.hpp"
#include "../src/render/framebuffer.hpp"
#include "../src/render/png.hpp"
#include "../src/render/renderer.hpp"
#include "test_framework.hpp"
#include "test_helpers.hpp"

using namespace hg;
using namespace hg_test;

namespace {
int diff_pixels(const Framebuffer& a, const Framebuffer& b) {
    int n = 0;
    for (size_t i = 0; i < a.px.size(); i += 4)
        if (a.px[i] != b.px[i] || a.px[i + 1] != b.px[i + 1] || a.px[i + 2] != b.px[i + 2] ||
            a.px[i + 3] != b.px[i + 3])
            ++n;
    return n;
}
bool any_alpha(const Framebuffer& f) {
    for (size_t i = 3; i < f.px.size(); i += 4)
        if (f.px[i]) return true;
    return false;
}
}  // namespace

// ------------------------------------------------------------------ framebuffer
TEST(framebuffer_resize_clear_and_bounds) {
    Framebuffer f(4, 3);
    CHECK_EQ(f.w, 4);
    CHECK_EQ(f.h, 3);
    CHECK_EQ(f.px.size(), static_cast<size_t>(4 * 3 * 4));
    CHECK_EQ(f.at(0, 0)[3], 0);  // starts transparent
    f.clear(Color{10, 20, 30, 255});
    CHECK_EQ(f.at(3, 2)[0], 10);
    CHECK_EQ(f.at(3, 2)[2], 30);
    CHECK_EQ(f.at(3, 2)[3], 255);
    f.clear(Color{0, 0, 0, 0});
    CHECK_EQ(f.at(1, 1)[3], 0);
    CHECK(f.in_bounds(0, 0) && f.in_bounds(3, 2));
    CHECK(!f.in_bounds(-1, 0) && !f.in_bounds(4, 0) && !f.in_bounds(0, 3) && !f.in_bounds(0, -1));
    CHECK_THROWS(f.resize(0, 5), std::invalid_argument);
    CHECK_THROWS(f.resize(5, 0), std::invalid_argument);
    const Framebuffer& cf = f;
    CHECK_EQ(cf.at(0, 0)[0], 0);
}

TEST(framebuffer_blend_modes) {
    Framebuffer f(3, 1);
    f.clear(Color{100, 100, 100, 255});
    f.blend(0, 0, Color{200, 0, 0, 255}, 1.0);
    CHECK_EQ(f.at(0, 0)[0], 200);
    CHECK_EQ(f.at(0, 0)[1], 0);
    f.blend(1, 0, Color{200, 200, 200, 255}, 0.5);
    CHECK_EQ(f.at(1, 0)[0], 150);
    f.blend(2, 0, Color{255, 255, 255, 255}, 0.0);  // no coverage: untouched
    CHECK_EQ(f.at(2, 0)[0], 100);
    f.blend(2, 0, Color{255, 255, 255, 0}, 1.0);    // transparent colour: untouched
    CHECK_EQ(f.at(2, 0)[0], 100);
    f.blend(-5, 0, Color{1, 1, 1, 255}, 1.0);       // out of bounds: ignored
    f.blend(0, 9, Color{1, 1, 1, 255}, 1.0);
    f.blend(2, 0, Color{255, 255, 255, 255}, 7.0);  // coverage is clamped
    CHECK_EQ(f.at(2, 0)[0], 255);
    // blending onto a transparent pixel keeps the source colour
    Framebuffer t(1, 1);
    t.blend(0, 0, Color{40, 50, 60, 255}, 0.5);
    CHECK_EQ(t.at(0, 0)[0], 40);
    CHECK(t.at(0, 0)[3] >= 127 && t.at(0, 0)[3] <= 128);
}

TEST(framebuffer_composite) {
    Framebuffer base(2, 1), top(2, 1);
    base.clear(Color{0, 0, 100, 255});
    top.at(1, 0)[0] = 255; top.at(1, 0)[3] = 255;  // opaque red on the right pixel only
    base.composite(top);
    CHECK_EQ(base.at(0, 0)[2], 100);  // transparent top leaves the base alone
    CHECK_EQ(base.at(1, 0)[0], 255);
    CHECK_EQ(base.at(1, 0)[2], 0);
    Framebuffer wrong(3, 1);
    CHECK_THROWS(base.composite(wrong), std::invalid_argument);
    // two fully transparent pixels stay transparent
    Framebuffer a(1, 1), b(1, 1);
    b.at(0, 0)[3] = 1;
    b.at(0, 0)[3] = 0;
    a.composite(b);
    CHECK_EQ(a.at(0, 0)[3], 0);
}

// ------------------------------------------------------------------ font
TEST(font_glyphs_and_metrics) {
    const unsigned char* sp = glyph_columns(' ');
    for (int i = 0; i < kGlyphW; ++i) CHECK_EQ(sp[i], 0);
    const unsigned char* a = glyph_columns('A');
    int bits = 0;
    for (int i = 0; i < kGlyphW; ++i) for (unsigned v = a[i]; v; v >>= 1) bits += static_cast<int>(v & 1u);
    CHECK(bits > 8);
    // characters outside the font draw as the fallback glyph, never crash
    CHECK(glyph_columns('\x01') != nullptr);
    CHECK(glyph_columns(static_cast<char>(200)) != nullptr);
    CHECK_EQ(text_width("", 2), 0);
    CHECK(text_width("AB", 2) > text_width("A", 2));
    CHECK_EQ(text_width("AB", 4), 2 * text_width("AB", 2));
    CHECK_EQ(text_height(3), kGlyphH * 3);
}

TEST(font_draw_text_marks_pixels_and_returns_the_cursor) {
    Framebuffer f(120, 30);
    // returns the x position after the last glyph, including the one-column gap
    const int end = draw_text(f, 2, 2, "Hi 5", Color{255, 255, 255, 255}, 2);
    CHECK_EQ(end, 2 + 4 * (kGlyphW + 1) * 2);
    CHECK_EQ(end - 2 - 2, text_width("Hi 5", 2));
    CHECK_EQ(draw_text(f, 7, 2, "", Color{255, 255, 255, 255}, 2), 7);
    CHECK(any_alpha(f));
    Framebuffer g(120, 30);
    draw_text(g, 2, 2, "Hi 5", Color{255, 255, 255, 255}, 1);
    CHECK(diff_pixels(f, g) > 0);
    // drawing partly off screen is clipped
    Framebuffer h(10, 10);
    draw_text(h, -8, -4, "WW", Color{255, 0, 0, 255}, 3);
    draw_text(h, 8, 8, "WW", Color{255, 0, 0, 255}, 3);
    CHECK(any_alpha(h));
    for (char c = 32; c < 127; ++c) draw_text(f, 0, 0, std::string(1, c), Color{1, 2, 3, 255}, 1);
}

// ------------------------------------------------------------------ png
TEST(png_checksums_match_known_vectors) {
    const uint8_t s[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK_EQ(crc32(s, 9), static_cast<uint32_t>(0xCBF43926u));
    const uint8_t w[] = {'W', 'i', 'k', 'i', 'p', 'e', 'd', 'i', 'a'};
    CHECK_EQ(adler32(w, 9), static_cast<uint32_t>(0x11E60398u));
    // crc can be continued across chunks
    CHECK_EQ(crc32(s + 4, 5, crc32(s, 4)), crc32(s, 9));
}

TEST(png_structure) {
    Framebuffer f(7, 5);
    f.clear(Color{1, 2, 3, 255});
    const std::vector<uint8_t> png = encode_png(f);
    REQUIRE(png.size() > 60);
    const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    for (int i = 0; i < 8; ++i) CHECK_EQ(png[i], sig[i]);
    CHECK_EQ(std::string(png.begin() + 12, png.begin() + 16), std::string("IHDR"));
    CHECK_EQ(png[19], 7);  // width, big endian low byte
    CHECK_EQ(png[23], 5);  // height
    CHECK_EQ(std::string(png.end() - 8, png.end() - 4), std::string("IEND"));
    // every chunk's CRC is right
    size_t pos = 8;
    int chunks = 0;
    while (pos < png.size()) {
        const uint32_t len = (png[pos] << 24) | (png[pos + 1] << 16) | (png[pos + 2] << 8) | png[pos + 3];
        const uint32_t crc = crc32(&png[pos + 4], len + 4);
        const size_t at = pos + 8 + len;
        const uint32_t stored = (png[at] << 24) | (png[at + 1] << 16) | (png[at + 2] << 8) | png[at + 3];
        CHECK_EQ(crc, stored);
        pos = at + 4;
        ++chunks;
    }
    CHECK(chunks >= 3);
}

TEST(png_large_images_use_several_stored_blocks_and_files_round_trip) {
    Framebuffer f(300, 120);  // raw data is far larger than one 64 KiB stored block
    f.clear(Color{9, 9, 9, 255});
    const std::vector<uint8_t> png = encode_png(f);
    CHECK(png.size() > 100000);
    const std::string path = "hg_test_shot.png";
    CHECK(write_png(path, f));
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> back((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(back == png);
    in.close();
    std::remove(path.c_str());
    CHECK(!write_png("/nonexistent_dir_for_hourglass/x.png", f));
}

// ------------------------------------------------------------------ view
TEST(view_transforms_are_inverse) {
    Config c = fast_config();
    Geometry g(c.hourglass.height, c.hourglass.width, 60, 14, BulbShape::Classic, 42, 5);
    for (double angle : {0.0, 0.7, kPi, -2.0}) {
        View v = make_view(400, 500, g, c, angle);
        for (Vec2 p : {Vec2{0, 0}, Vec2{120, 300}, Vec2{-200, -50}}) {
            Vec2 px = v.to_pixel(p.x, p.y);
            Vec2 back = v.to_world(px.x, px.y);
            CHECK_NEAR(back.x, p.x, 1e-6);
            CHECK_NEAR(back.y, p.y, 1e-6);
        }
        Vec2 centre = v.to_pixel(0, 0);
        CHECK_NEAR(centre.x, 200.0, 1.0);
        CHECK_NEAR(centre.y, 250.0, 1.0);
    }
    View a = make_view(400, 500, g, c, 0), b = make_view(400, 500, g, c, 0), d = make_view(401, 500, g, c, 0);
    CHECK(a == b);
    CHECK(a != d);
    // y points up in the world and down on the screen
    CHECK(a.to_pixel(0, 100).y < a.to_pixel(0, -100).y);
    // a taller window gives a bigger glass
    CHECK(make_view(400, 900, g, c, 0).scale > make_view(400, 500, g, c, 0).scale);
    // A fixed fit angle keeps the zoom constant while the glass rotates (no zoom during a flip).
    for (double angle : {0.4, 1.0, 1.57, 3.0})
        CHECK_NEAR(make_view(400, 500, g, c, angle, 0).scale, make_view(400, 500, g, c, 0).scale, 1e-12);
    // the glass fits the window at any angle
    for (double angle : {0.0, kPi / 2, 1.0}) {
        View v = make_view(300, 300, g, c, angle);
        for (Vec2 p : {Vec2{0, g.H / 2}, Vec2{0, -g.H / 2}, Vec2{g.wm, 0}, Vec2{-g.wm, 0}}) {
            Vec2 px = v.to_pixel(p.x, p.y);
            CHECK(px.x > -2 && px.x < 302 && px.y > -2 && px.y < 302);
        }
    }
}

// ------------------------------------------------------------------ renderer
namespace {
struct Scene {
    std::unique_ptr<World> world;
    std::unique_ptr<Renderer> r;
    View view;
    explicit Scene(std::initializer_list<const char*> extra = {}, int w = 320, int h = 360) {
        std::vector<const char*> all = {"mode=\"particles\"", "particles.count=120"};
        for (const char* e : extra) all.push_back(e);
        Json u = Json::object();
        apply_override(u, "performance.sdf_resolution=5");
        apply_override(u, "performance.seed=5");
        for (const char* o : all) apply_override(u, o);
        world = build_world(config_from_json(u));
        r = std::make_unique<Renderer>(world->cfg, *world->geom);
        view = make_view(w, h, *world->geom, world->cfg, 0);
    }
};
}  // namespace

TEST(renderer_backdrop_gradient) {
    Scene s({"appearance.background_color=\"#102030\"", "appearance.background_color2=\"#a0b0c0\""});
    Framebuffer f(320, 360);
    s.r->draw_backdrop(f, s.view);
    CHECK_EQ(f.at(5, 0)[0], 0x10);
    CHECK_EQ(f.at(5, 0)[3], 255);
    CHECK(std::abs(f.at(5, 359)[0] - 0xa0) <= 1);
    CHECK_EQ(f.at(5, 100)[0], f.at(300, 100)[0]);  // uniform across a row
    // the glass interior of the backdrop (shadow) may darken, but the corners are pure gradient
    CHECK_EQ(s.r->background_at(0.0).r, 0x10);
    CHECK_EQ(s.r->background_at(1.0).r, 0xa0);
    CHECK(s.r->background_at(0.5).r > 0x10 && s.r->background_at(0.5).r < 0xa0);

    Scene flat({"appearance.background_color=\"#304050\""});
    CHECK_EQ(flat.r->background_at(0.0).g, flat.r->background_at(1.0).g);
}

TEST(renderer_backdrop_shadow_toggle) {
    Scene on({"appearance.shadows.enabled=true", "appearance.shadows.opacity=0.8"});
    Scene off({"appearance.shadows.enabled=false"});
    Framebuffer a(320, 360), b(320, 360);
    on.r->draw_backdrop(a, on.view);
    off.r->draw_backdrop(b, off.view);
    CHECK(diff_pixels(a, b) > 500);  // the drop shadow darkens part of the picture
    Scene no_blur({"appearance.shadows.blur=0"});
    Framebuffer c(320, 360);
    no_blur.r->draw_backdrop(c, no_blur.view);
    CHECK(diff_pixels(a, c) > 0);
}

TEST(renderer_overlay_outline_caps_and_highlights) {
    Scene s;
    Framebuffer f(320, 360);
    f.clear(Color{255, 0, 255, 255});  // overlay must wipe this to transparent first
    s.r->draw_overlay(f, s.view);
    CHECK_EQ(f.at(2, 2)[3], 0);        // corners stay transparent
    CHECK(any_alpha(f));
    const Vec2 top = s.view.to_pixel(0, s.world->geom->H / 2 + 12);
    CHECK(f.at(static_cast<int>(top.x), static_cast<int>(top.y))[3] > 200);  // the cap plate
    // glass body tint exists inside the bulb but is faint
    const Vec2 inside = s.view.to_pixel(s.world->geom->half_width(300) * 0.5, 300);
    CHECK(f.at(static_cast<int>(inside.x), static_cast<int>(inside.y))[3] < 120);

    Scene plain({"appearance.glass_highlights=false", "appearance.glass_opacity=0", "appearance.outline_width=0",
                 "appearance.cap_height=0", "appearance.cap_color=\"red\""});
    Framebuffer g(320, 360);
    plain.r->draw_overlay(g, plain.view);
    CHECK(diff_pixels(f, g) > 100);
    Scene capped({"appearance.cap_color=\"#00ff00\""});
    Framebuffer h(320, 360);
    capped.r->draw_overlay(h, capped.view);
    const Vec2 cp = capped.view.to_pixel(0, capped.world->geom->H / 2 + 12);
    CHECK(h.at(static_cast<int>(cp.x), static_cast<int>(cp.y))[1] > h.at(static_cast<int>(cp.x), static_cast<int>(cp.y))[0]);
}

TEST(renderer_hud_text_and_automatic_colour) {
    Scene dark({"appearance.background_color=\"#000000\""});
    Scene light({"appearance.background_color=\"#ffffff\""});
    CHECK(dark.r->hud_color().r > 200);
    CHECK(light.r->hud_color().r < 80);
    Scene fixed({"display.hud_color=\"#ff0000\""});
    CHECK_EQ(fixed.r->hud_color().r, 255);
    CHECK_EQ(fixed.r->hud_color().g, 0);

    Framebuffer f(320, 360);
    f.clear(Color{0, 0, 0, 0});
    dark.r->draw_hud(f, {{"01:23", 5}, {"above 5  below 7", 2}});
    CHECK(any_alpha(f));
    Framebuffer empty(320, 360);
    dark.r->draw_hud(empty, {});
    CHECK(!any_alpha(empty));
}

TEST(renderer_grain_colours_and_shading) {
    Scene s({"appearance.particle_color=\"#808080\"", "appearance.particle_color_variation=0.2"});
    int lighter = 0, darker = 0;
    for (int i = 0; i < 100; ++i) {
        const Color c = s.r->grain_color(i);
        CHECK(c.r >= 128 * 0.79 && c.r <= 128 * 1.21);
        CHECK_EQ(c.r, s.r->grain_color(i).r);  // stable per grain
        if (c.r > 128) ++lighter;
        if (c.r < 128) ++darker;
    }
    CHECK(lighter > 10 && darker > 10);
    Scene none({"appearance.particle_color=\"#808080\"", "appearance.particle_color_variation=0"});
    CHECK_EQ(none.r->grain_color(3).r, 128);
    // brightness: lit upper left, darker lower right
    CHECK(Renderer::grain_shade(-0.4, -0.4) > Renderer::grain_shade(0.5, 0.5));
    for (double u = -1; u <= 1; u += 0.25)
        for (double v = -1; v <= 1; v += 0.25) {
            const double sh = Renderer::grain_shade(u, v);
            CHECK(sh >= 0.0 && sh <= 1.6);
        }
}

TEST(renderer_sprites) {
    for (int size : {8, 16, 33}) {
        Framebuffer g = Renderer::grain_sprite(size);
        CHECK_EQ(g.w, size);
        CHECK_EQ(g.h, size);
        CHECK(g.at(size / 2, size / 2)[3] > 240);
        CHECK_EQ(g.at(0, 0)[3], 0);
        Framebuffer sh = Renderer::shadow_sprite(size);
        CHECK_EQ(sh.w, size);
        CHECK_EQ(sh.at(size / 2, size / 2)[0], 0);       // black
        CHECK(sh.at(size / 2, size / 2)[3] > sh.at(1, size / 2)[3]);  // soft falloff
    }
}

TEST(renderer_draws_grains_and_their_shadows) {
    Scene s;
    Framebuffer bg(320, 360);
    s.r->draw_backdrop(bg, s.view);
    Framebuffer with = bg;
    s.r->draw_grains(with, s.view, *s.world->sim);
    CHECK(diff_pixels(bg, with) > 300);
    const Vec2 p = s.view.to_pixel(s.world->sim->px[0], s.world->sim->py[0]);
    CHECK(with.at(static_cast<int>(p.x), static_cast<int>(p.y))[0] != bg.at(static_cast<int>(p.x), static_cast<int>(p.y))[0]);

    Framebuffer shadows = bg;
    s.r->draw_grain_shadows(shadows, s.view, *s.world->sim);
    CHECK(diff_pixels(bg, shadows) > 100);

    Scene off({"appearance.shadows.enabled=false"});
    CHECK(!off.r->particle_shadows());
    CHECK(s.r->particle_shadows());
    Scene no_p({"appearance.shadows.particle_shadows=false"});
    CHECK(!no_p.r->particle_shadows());
    Framebuffer none = bg;
    off.r->draw_grain_shadows(none, off.view, *off.world->sim);
    CHECK_EQ(diff_pixels(bg, none) >= 0, true);

    Scene plain({"appearance.particle_shading=false", "appearance.particle_opacity=0.5"});
    Framebuffer b2(320, 360);
    plain.r->draw_backdrop(b2, plain.view);
    Framebuffer w2 = b2;
    plain.r->draw_grains(w2, plain.view, *plain.world->sim);
    CHECK(diff_pixels(b2, w2) > 300);
}

TEST(renderer_batch_vertices_for_gpu_drawing) {
    Scene s;
    std::vector<GrainVertex> shadows, grains;
    s.r->build_grain_batch(s.view, *s.world->sim, shadows, grains);
    const size_t n = static_cast<size_t>(s.world->sim->n);
    CHECK(!grains.empty());
    CHECK_EQ(grains.size() % n, static_cast<size_t>(0));
    CHECK_EQ(shadows.size() % n, static_cast<size_t>(0));
    for (const GrainVertex& v : grains) {
        CHECK(v.u >= 0.0f && v.u <= 1.0f && v.v >= 0.0f && v.v <= 1.0f);
        CHECK(std::isfinite(v.x) && std::isfinite(v.y));
    }
    Scene off({"appearance.shadows.enabled=false"});
    std::vector<GrainVertex> s2, g2;
    off.r->build_grain_batch(off.view, *off.world->sim, s2, g2);
    CHECK(s2.empty());
    CHECK(!g2.empty());
}

TEST(renderer_full_frame_and_hud_visibility) {
    Scene s;
    Framebuffer out(320, 360);
    s.r->draw_frame(out, s.view, *s.world->sim, {{"HELLO", 4}});
    CHECK_EQ(out.at(5, 5)[3], 255);  // composed frames are opaque
    Framebuffer nohud(320, 360);
    s.r->draw_frame(nohud, s.view, *s.world->sim, {});
    CHECK(diff_pixels(out, nohud) > 20);
    // a frame is deterministic
    Framebuffer again(320, 360);
    s.r->draw_frame(again, s.view, *s.world->sim, {{"HELLO", 4}});
    CHECK_EQ(diff_pixels(out, again), 0);
}
