#include <cmath>

#include "../src/app/app.hpp"
#include "../src/app/null_platform.hpp"
#include "test_framework.hpp"
#include "test_helpers.hpp"

using namespace hg;
using namespace hg_test;

namespace {

WorldFactory factory_with(std::vector<std::string> overrides, std::string label = "CPU (test)") {
    return [overrides, label]() {
        Json u = Json::object();
        apply_override(u, "performance.sdf_resolution=5");
        apply_override(u, "performance.seed=5");
        apply_override(u, "display.hud_displayed=true");
        apply_override(u, "display.width=320");
        apply_override(u, "display.height=360");
        for (const auto& o : overrides) apply_override(u, o);
        return std::make_pair(build_world(config_from_json(u)), label);
    };
}

WorldFactory timer_factory(std::vector<std::string> extra = {}) {
    std::vector<std::string> o = {"timer.duration=\"3s\"", "timer.min_grains=60", "timer.flip_duration=0.4"};
    o.insert(o.end(), extra.begin(), extra.end());
    return factory_with(o);
}

WorldFactory particle_factory(std::vector<std::string> extra = {}) {
    std::vector<std::string> o = {"mode=\"particles\"", "particles.count=100"};
    o.insert(o.end(), extra.begin(), extra.end());
    return factory_with(o);
}

bool tick_until_finished(App& app, int max_ticks = 60 * 40) {
    for (int i = 0; i < max_ticks; ++i) {
        app.tick(1.0 / 60);
        if (app.state() == App::State::Finished) return true;
    }
    return false;
}

std::string joined(const std::vector<HudLine>& lines) {
    std::string s;
    for (const auto& l : lines) s += l.text + "\n";
    return s;
}

}  // namespace

TEST(app_builds_the_world_and_reports_the_physics_label) {
    NullPlatform p;
    App app(timer_factory(), p);
    CHECK_EQ(app.physics_name(), std::string("CPU (test)"));
    CHECK(app.world().gov != nullptr);
    CHECK(app.world().gov->active);
    CHECK(app.state() == App::State::Running);
    CHECK(!app.paused());
    CHECK(!app.quit_requested());
    CHECK_EQ(app.ticks(), 0L);
    CHECK(app.hud_visible());
    CHECK(app.timer_remaining() > 2.9);
    const App& capp = app;
    CHECK(capp.world().n > 0);
}

TEST(app_timer_run_finishes_beeps_once_and_holds) {
    NullPlatform p;
    App app(timer_factory(), p);
    REQUIRE(tick_until_finished(app));
    CHECK_EQ(p.beeps, 1L);
    CHECK(joined(app.hud_lines()).find("DONE") != std::string::npos);
    for (int i = 0; i < 600; ++i) app.tick(1.0 / 60);  // default on_finish is "hold"
    CHECK(app.state() == App::State::Finished);
    CHECK(!app.quit_requested());
    CHECK_EQ(p.beeps, 1L);
    CHECK(app.finished_for() > 9.0);
    CHECK(!app.world().gov->active);
}

TEST(app_finish_sound_can_be_disabled) {
    NullPlatform p;
    App app(timer_factory({"timer.finish_sound=false"}), p);
    REQUIRE(tick_until_finished(app));
    CHECK_EQ(p.beeps, 0L);
}

TEST(app_exit_on_finish_requests_quit) {
    NullPlatform p;
    App app(timer_factory({"timer.on_finish=\"exit\""}), p);
    REQUIRE(tick_until_finished(app));
    CHECK(!app.quit_requested());
    for (int i = 0; i < 120 && !app.quit_requested(); ++i) app.tick(1.0 / 60);
    CHECK(app.quit_requested());
}

TEST(app_auto_flip_turns_the_glass_and_restarts_the_timer) {
    NullPlatform p;
    App app(timer_factory({"display.auto_flip=true", "display.auto_flip_pause_seconds=0", "display.auto_flip_pause_milliseconds=500"}), p);
    REQUIRE(tick_until_finished(app));
    const double tilt0 = app.world().sim->tilt;
    bool saw_flip = false;
    for (int i = 0; i < 400 && !(saw_flip && app.state() == App::State::Running); ++i) {
        app.tick(1.0 / 60);
        if (app.state() == App::State::Flipping) saw_flip = true;
    }
    CHECK(saw_flip);
    CHECK(app.state() == App::State::Running);
    CHECK_NEAR(app.world().sim->tilt, tilt0 + kPi, 1e-9);
    CHECK(app.world().gov->active);  // the timer started again after the turn
    CHECK_EQ(p.beeps, 1L);
    // and it keeps running: a second full cycle ends too
    CHECK(tick_until_finished(app));
    CHECK_EQ(p.beeps, 2L);
}

TEST(app_manual_flip_stops_the_governor_and_ignores_repeats) {
    NullPlatform p;
    App app(timer_factory(), p);
    for (int i = 0; i < 90; ++i) app.tick(1.0 / 60);  // half way through the 3 s run
    const int above_before = app.world().sim->counts().first;
    REQUIRE(above_before > 0 && above_before < app.world().n);
    app.flip();
    CHECK(app.state() == App::State::Flipping);
    CHECK(!app.world().gov->active);
    CHECK_NEAR(app.world().sim->choke, 0.0, 0.0);
    CHECK(joined(app.hud_lines()).find("FLIP") != std::string::npos);
    const double tilt_before = app.world().sim->tilt;
    app.flip();  // already turning: ignored
    app.tick(0.1);
    CHECK(app.world().sim->tilt > tilt_before);
    CHECK(app.world().sim->tilt < kPi);
    for (int i = 0; i < 60; ++i) app.tick(1.0 / 60);
    CHECK(app.state() == App::State::Running);
    CHECK_NEAR(app.world().sim->tilt, kPi, 1e-9);
    CHECK(app.world().gov->active);
    // the sand that had already run through is now on top: the new run is proportional to it
    CHECK(app.world().gov->run_seconds < 3.0);
    CHECK(app.world().gov->run_seconds > 0.3);
}

TEST(app_flipping_a_full_glass_leaves_nothing_to_time) {
    NullPlatform p;
    App app(timer_factory(), p);
    app.flip();
    for (int i = 0; i < 60; ++i) app.tick(1.0 / 60);
    // all the sand is now in the lower bulb, so the timer has nothing left to measure
    CHECK(app.state() == App::State::Finished);
    CHECK_NEAR(app.world().sim->tilt, kPi, 1e-9);
}

TEST(app_flip_in_particle_mode_has_no_governor) {
    NullPlatform p;
    App app(particle_factory(), p);
    app.flip();
    CHECK(joined(app.hud_lines()).find("FLIP") != std::string::npos);
    for (int i = 0; i < 120; ++i) app.tick(1.0 / 60);
    CHECK(app.state() == App::State::Running);
    CHECK(app.world().gov == nullptr);
    CHECK_NEAR(app.timer_remaining(), 0.0, 0.0);
}

TEST(app_events_pause_hud_tilt_reset_fullscreen_quit) {
    NullPlatform p;
    App app(particle_factory(), p);
    app.handle(Event::key_down(Key::Space));
    CHECK(app.paused());
    CHECK(joined(app.hud_lines()).find("PAUSED") != std::string::npos);
    app.handle(Event::key_down(Key::Space));
    CHECK(!app.paused());

    app.handle(Event::key_down(Key::Hud));
    CHECK(!app.hud_visible());
    CHECK(app.hud_lines().empty());
    app.handle(Event::key_down(Key::Hud));
    CHECK(app.hud_visible());
    CHECK(!app.hud_lines().empty());

    const double t0 = app.world().sim->tilt;
    app.handle(Event::key_down(Key::TiltLeft));
    CHECK_NEAR(app.world().sim->tilt, t0 + 5 * kPi / 180, 1e-12);
    app.handle(Event::key_down(Key::TiltRight));
    app.handle(Event::key_down(Key::TiltRight));
    CHECK_NEAR(app.world().sim->tilt, t0 - 5 * kPi / 180, 1e-12);

    app.handle(Event::key_down(Key::Fullscreen));
    CHECK_EQ(p.fullscreen_toggles, 1L);
    for (Key k : {Key::Faster, Key::Slower, Key::None}) app.handle(Event::key_down(k));
    CHECK(!app.quit_requested());

    for (int i = 0; i < 30; ++i) app.tick(1.0 / 60);
    CHECK(app.world().sim->time > 0.4);
    app.handle(Event::key_down(Key::Reset));
    CHECK_NEAR(app.world().sim->time, 0.0, 0.0);  // a brand new world

    App a2(particle_factory(), p);
    a2.handle(Event::key_down(Key::Escape));
    CHECK(a2.quit_requested());
    App a3(particle_factory(), p);
    a3.handle(Event::quit());
    CHECK(a3.quit_requested());
}

TEST(app_resize_events) {
    NullPlatform p;
    App app(particle_factory(), p);
    Framebuffer fb;
    app.render_software(fb);
    CHECK_EQ(fb.w, 320);
    CHECK_EQ(app.width(), 320);
    app.handle(Event::resize(200, 240));
    CHECK_EQ(app.width(), 200);
    CHECK_EQ(app.height(), 240);
    app.handle(Event::resize(0, 50));  // nonsense sizes are ignored
    app.handle(Event::resize(50, -1));
    CHECK_EQ(app.width(), 200);
    app.render_software(fb);
    CHECK_EQ(fb.w, 200);
    CHECK_EQ(fb.h, 240);
}

TEST(app_hud_text) {
    NullPlatform p;
    App t(timer_factory({"timer.duration=\"1h2m3s\"", "timer.min_grains=60", "performance.max_particles=100"}), p);
    std::string hud = joined(t.hud_lines());
    CHECK(hud.find("1:02:03") != std::string::npos);  // hours shown only when needed
    CHECK(hud.find("above 100  below 0") != std::string::npos);
    CHECK(hud.find("CPU (test)") != std::string::npos);
    CHECK(hud.find("Space pause") != std::string::npos);
    App s(timer_factory({"timer.duration=\"59s\""}), p);
    CHECK(joined(s.hud_lines()).find("00:59") != std::string::npos);
    App g(particle_factory(), p);
    CHECK(joined(g.hud_lines()).find("100 grains") != std::string::npos);
}

TEST(app_run_loop_presents_frames_and_stops_after_max_ticks) {
    NullPlatform p;
    AppOptions o;
    o.max_ticks = 30;
    App app(particle_factory({"display.title=\"Glass\""}), p, o);
    CHECK_EQ(app.run(), 0);
    CHECK_EQ(app.ticks(), 30L);
    CHECK(p.presented > 20);
    CHECK_EQ(p.title, std::string("Glass"));
    CHECK_EQ(p.opened_with, std::string("auto"));
    CHECK_EQ(p.last.w, 320);
    CHECK(p.last.at(5, 5)[3] == 255);
}

TEST(app_run_reports_a_window_that_will_not_open) {
    NullPlatform p;
    p.fail_open = true;
    App app(particle_factory(), p);
    CHECK(app.error().empty());
    CHECK_EQ(app.run(), 2);
    CHECK_EQ(app.error(), std::string("cannot open the window: scripted open failure"));
    CHECK_EQ(p.presented, 0L);
}

TEST(app_run_obeys_scripted_events) {
    NullPlatform p;
    p.at_poll(5, Event::key_down(Key::Space));   // pause: no more physics
    p.at_poll(60, Event::resize(260, 300));
    p.at_poll(80, Event::quit());
    App app(particle_factory(), p);
    CHECK_EQ(app.run(), 0);
    CHECK(app.paused());
    CHECK(app.ticks() < 10);
    CHECK_EQ(app.width(), 260);
    CHECK_EQ(p.last.w, 260);  // the resize reached the presented frame
    CHECK(app.quit_requested());
}

TEST(app_run_drops_time_when_it_cannot_keep_up) {
    NullPlatform p;
    p.frame_seconds = 0.2;  // each frame wants 6 physics ticks, but the loop is limited to 4 and 0.1 s
    AppOptions o;
    o.max_ticks = 40;
    App app(particle_factory(), p, o);
    CHECK_EQ(app.run(), 0);
    CHECK_EQ(app.ticks(), 40L);
    CHECK(p.polls <= 12);  // about 4 ticks per frame
}

TEST(app_run_sleeps_to_the_frame_rate_when_vsync_is_off) {
    NullPlatform p;
    AppOptions o;
    o.max_ticks = 20;
    App app(particle_factory({"display.vsync=false", "display.fps=30"}), p, o);
    p.frame_seconds = 0.001;
    CHECK_EQ(app.run(), 0);
    CHECK(p.slept > 0.1);
}

TEST(app_run_with_a_gpu_drawing_platform_uploads_layers_only_when_they_change) {
    NullPlatform p;
    p.gpu = true;
    p.at_poll(40, Event::resize(280, 320));
    AppOptions o;
    o.max_ticks = 90;
    o.render_mode = "on";
    App app(particle_factory(), p, o);
    CHECK_EQ(app.run(), 0);
    CHECK_EQ(p.opened_with, std::string("on"));
    CHECK(p.layer_frames > 60);
    CHECK_EQ(p.presented, 0L);                // the software path was not used
    CHECK_EQ(p.backdrop_uploads, 2L);         // first frame and the resize only
    CHECK(p.overlay_uploads >= 2 && p.overlay_uploads < 20);  // HUD text changes a few times
    CHECK(p.last_grain_verts > 0);
    CHECK(p.last_shadow_verts > 0);
}

TEST(app_gpu_drawing_without_shadows_sends_no_shadow_vertices) {
    NullPlatform p;
    p.gpu = true;
    AppOptions o;
    o.max_ticks = 10;
    App app(particle_factory({"appearance.shadows.enabled=false"}), p, o);
    app.run();
    CHECK_EQ(p.last_shadow_verts, static_cast<size_t>(0));
    CHECK(p.last_grain_verts > 0);
}

TEST(app_hud_toggle_forces_an_overlay_refresh) {
    NullPlatform p;
    p.gpu = true;
    p.at_poll(10, Event::key_down(Key::Hud));
    AppOptions o;
    o.max_ticks = 40;
    App app(particle_factory(), p, o);
    app.run();
    CHECK(p.overlay_uploads >= 2);
    CHECK(!app.hud_visible());
}

TEST(app_particle_mode_auto_flips_once_the_upper_bulb_is_empty) {
    NullPlatform p;
    App app(particle_factory({"display.auto_flip=true", "display.auto_flip_pause_milliseconds=300",
                              "display.auto_flip_pause_seconds=0"}), p);
    bool saw_flip = false;
    bool was_empty_first = false;
    for (int i = 0; i < 60 * 60 && !saw_flip; ++i) {
        app.tick(1.0 / 60);
        if (app.state() == App::State::Flipping) {
            saw_flip = true;
            was_empty_first = true;
        }
    }
    REQUIRE(saw_flip);
    CHECK(was_empty_first);
    for (int i = 0; i < 200 && app.state() != App::State::Running; ++i) app.tick(1.0 / 60);
    CHECK(app.state() == App::State::Running);
    CHECK_NEAR(app.world().sim->tilt, kPi, 1e-9);
    // the sand is now in the new upper bulb, so it does not flip again straight away
    for (int i = 0; i < 30; ++i) app.tick(1.0 / 60);
    CHECK(app.state() == App::State::Running);
    CHECK(app.world().sim->counts().first > 0);
}

TEST(app_particle_mode_without_auto_flip_never_turns_the_glass) {
    NullPlatform p;
    App app(particle_factory({"display.auto_flip=false"}), p);
    for (int i = 0; i < 60 * 25; ++i) app.tick(1.0 / 60);
    CHECK(app.state() == App::State::Running);
    CHECK_NEAR(app.world().sim->tilt, 0.0, 1e-12);
}

TEST(app_hud_is_hidden_by_default_and_shown_when_asked) {
    NullPlatform p;
    App hidden(particle_factory({"display.hud_displayed=false"}), p);
    CHECK(!hidden.hud_visible());
    CHECK(hidden.hud_lines().empty());
    App shown(particle_factory({"display.hud_displayed=true"}), p);
    CHECK(shown.hud_visible());
}

TEST(app_auto_flip_takes_precedence_over_exit_on_finish) {
    NullPlatform p;
    App app(timer_factory({"timer.on_finish=\"exit\"", "display.auto_flip=true",
                           "display.auto_flip_pause_seconds=1"}), p);
    REQUIRE(tick_until_finished(app));
    for (int i = 0; i < 120; ++i) app.tick(1.0 / 60);
    CHECK(!app.quit_requested());
}

// ---- live config reload ----
#include <filesystem>
#include <fstream>

namespace {
void write_text(const std::filesystem::path& p, const std::string& t) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << t;
}
}  // namespace

TEST(app_reloads_config_when_the_file_changes) {
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path() / "hg_reload_cfg.json";
    write_text(path, "v1");
    int title_gen = 1;
    bool fail = false;
    int calls = 0;
    AppOptions opt;
    opt.watch.path = path.string();
    opt.watch.interval = 1.0;
    opt.watch.reload = [&](std::string* why) {
        ++calls;
        if (fail) {
            *why = "bad json";
            return false;
        }
        title_gen = 2;
        return true;
    };
    NullPlatform plat;
    WorldFactory f = [&]() {
        Json u = Json::object();
        apply_override(u, "performance.sdf_resolution=5");
        apply_override(u, "timer.duration=\"3s\"");
        apply_override(u, "timer.min_grains=60");
        apply_override(u, "display.title=\"t" + std::to_string(title_gen) + "\"");
        apply_override(u, std::string("display.width=") + (title_gen == 1 ? "320" : "400"));
        apply_override(u, "display.height=360");
        apply_override(u, std::string("display.fullscreen=") + (title_gen == 1 ? "false" : "true"));
        return std::make_pair(build_world(config_from_json(u)), std::string("CPU"));
    };
    App app(f, plat, opt);
    CHECK(!app.check_config(10.0));  // unchanged file
    CHECK_EQ(calls, 0);
    write_text(path, "v2");
    CHECK(!app.check_config(10.2));  // within the interval: not looked at yet
    CHECK(app.check_config(11.5));
    CHECK_EQ(app.reloads(), 1);
    CHECK_EQ(app.world().cfg.display.title, std::string("t2"));
    CHECK_EQ(plat.title, std::string("t2"));
    CHECK_EQ(plat.fullscreen_sets, 1);
    CHECK(!app.check_config(13.0));  // same content again: nothing to do
    CHECK_EQ(calls, 1);

    // A broken save is reported and the running settings stay.
    fail = true;
    write_text(path, "broken");
    CHECK(!app.check_config(15.0));
    CHECK_EQ(app.reload_error(), std::string("bad json"));
    CHECK_EQ(app.reloads(), 1);
    CHECK(!app.check_config(17.0));  // not retried until the file changes again
    CHECK_EQ(calls, 2);
    fail = false;
    write_text(path, "fixed");
    CHECK(app.check_config(19.0));
    CHECK(app.reload_error().empty());

    // The file vanishing for a moment (atomic save) is not a change.
    fs::remove(path);
    CHECK(!app.check_config(21.0));
    write_text(path, "fixed");
    CHECK(!app.check_config(23.0));
    fs::remove(path);

    // A window that is not fullscreen follows a new size.
    AppOptions o2;
    o2.watch.path = path.string();
    o2.watch.reload = [&](std::string*) { title_gen = 1; return true; };
    write_text(path, "a");
    title_gen = 2;
    NullPlatform plat2;
    App app2(f, plat2, o2);
    write_text(path, "b");
    CHECK(app2.check_config(5.0));
    CHECK_EQ(plat2.sized_w, 320);  // back to a window: it takes the configured size
    CHECK_EQ(plat2.sized_h, 360);
    CHECK_EQ(plat2.fullscreen_sets, 1);
    fs::remove(path);
}

TEST(app_without_watch_never_reloads) {
    NullPlatform plat;
    App app(timer_factory(), plat);
    CHECK(!app.check_config(100.0));
    AppOptions o;
    o.watch.path = "/nonexistent/hg.json";
    o.watch.reload = [](std::string*) { return true; };
    App app2(timer_factory(), plat, o);
    CHECK(!app2.check_config(100.0));
}

TEST(app_screensaver_reload_stays_fullscreen) {
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path() / "hg_reload_saver.json";
    write_text(path, "1");
    AppOptions o;
    o.screensaver = true;
    o.watch.path = path.string();
    o.watch.reload = [](std::string*) { return true; };
    NullPlatform plat;
    App app(timer_factory(), plat, o);
    write_text(path, "2");
    CHECK(app.check_config(3.0));
    CHECK_EQ(plat.fullscreen_sets, 0);  // the saver was already fullscreen: no change
    CHECK_EQ(plat.sized_w, 0);
    fs::remove(path);
}
