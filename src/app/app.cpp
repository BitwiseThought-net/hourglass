#include "app.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <sstream>

namespace hg {

App::App(WorldFactory factory, Platform& platform, AppOptions options)
    : factory_(std::move(factory)), platform_(platform), opt_(std::move(options)) {
    build_world();
    applied_ = world_->cfg.display;
    if (opt_.screensaver) applied_.fullscreen = !opt_.embedded;
    saver_.start(platform_.now());
    if (!opt_.watch.path.empty()) watch_known_ = read_watched(&watch_hash_);
}

bool App::read_watched(std::size_t* hash) const {
    std::ifstream in(opt_.watch.path, std::ios::binary);
    if (!in) return false;  // missing for a moment (editors replace files on save): not a change
    std::ostringstream ss;
    ss << in.rdbuf();
    *hash = std::hash<std::string>{}(ss.str());
    return true;
}

bool App::check_config(double now) {
    if (opt_.watch.path.empty() || !opt_.watch.reload) return false;
    if (now - watch_last_ < opt_.watch.interval) return false;
    watch_last_ = now;
    std::size_t h = 0;
    if (!read_watched(&h)) return false;
    if (watch_known_ && h == watch_hash_) return false;
    watch_known_ = true;
    watch_hash_ = h;
    std::string why;
    if (!opt_.watch.reload(&why)) {
        reload_error_ = why;
        std::fprintf(stderr, "[hourglass] config reload failed, keeping current settings: %s\n", why.c_str());
        return false;
    }
    reload_error_.clear();
    build_world();
    apply_display();
    ++reloads_;
    return true;
}

// Applies the display settings that can change on a live window.  The window size follows the file
// unless the glass is fullscreen; gpu.render and vsync only take effect on the next start.
void App::apply_display() {
    DisplayCfg d = world_->cfg.display;
    if (opt_.screensaver) d.fullscreen = !opt_.embedded;  // a screensaver always fills the screen
    if (d.title != applied_.title) platform_.set_title(d.title);
    if (d.fullscreen != applied_.fullscreen) platform_.set_fullscreen(d.fullscreen);
    if (!d.fullscreen && !opt_.embedded && (d.width != applied_.width || d.height != applied_.height))
        platform_.set_window_size(d.width, d.height);
    applied_ = d;
}

void App::build_world() {
    auto made = factory_();
    world_ = std::move(made.first);
    physics_name_ = made.second;
    renderer_ = std::make_unique<Renderer>(world_->cfg, *world_->geom);
    hud_on_ = world_->cfg.display.hud_displayed;
    state_ = State::Running;
    beeped_ = false;
    finished_clock_ = 0;
    empty_clock_ = 0;
    have_backdrop_ = false;
    cached_hud_.clear();
    hud_tick_ = -100;
    if (world_->gov) start_timer_run();
}

void App::start_timer_run() {
    world_->gov->start_run(world_->sim->counts().first, world_->sim->n);
}

double App::timer_remaining() const {
    if (!world_->gov) return 0.0;
    return world_->gov->remaining();
}

void App::reset() { build_world(); }

// Zoom reference: constant for the whole flip (a half turn fits the same as its start).
double App::fit_angle() const {
    return state_ == State::Flipping ? flip_from_ : world_->sim->tilt;
}

void App::flip() {
    if (state_ == State::Flipping) return;
    if (world_->gov) world_->gov->stop_run();  // sand flows freely while the glass turns
    state_ = State::Flipping;
    flip_t_ = 0;
    flip_from_ = world_->sim->tilt;
    beeped_ = false;
    finished_clock_ = 0;
    empty_clock_ = 0;
}

void App::finish() {
    state_ = State::Finished;
    finished_clock_ = 0;
    if (world_->gov) world_->gov->stop_run();
    if (world_->cfg.timer.finish_sound && !beeped_) {
        platform_.beep();
        beeped_ = true;
    }
}

void App::tick(double dt) {
    Simulation& sim = *world_->sim;
    if (state_ == State::Flipping) {
        flip_t_ += dt;
        const double t = std::min(flip_t_ / world_->cfg.timer.flip_duration, 1.0);
        const double eased = t * t * (3 - 2 * t);
        sim.tilt = flip_from_ + kPi * eased;
        if (t >= 1.0) {
            sim.tilt = flip_from_ + kPi;
            state_ = State::Running;
            if (world_->gov) start_timer_run();
        }
    }
    sim.step(dt);
    ++ticks_;

    if (state_ == State::Running && world_->gov && world_->gov->active) {
        const int up = sim.counts().first;
        world_->gov->update(dt, up);
        // done once the upper bulb is empty, or a little after the clock has run out
        if (up == 0 || (world_->gov->finished && world_->gov->clock > world_->gov->run_seconds + 8.0 * world_->cfg.timer.time_scale))
            finish();
    } else if (state_ == State::Finished) {
        finished_clock_ += dt;
        const TimerCfg& t = world_->cfg.timer;
        const DisplayCfg& d = world_->cfg.display;
        if (d.auto_flip && finished_clock_ >= d.auto_flip_pause) flip();
        else if (!d.auto_flip && t.on_finish == "exit" && finished_clock_ >= 1.5) quit_ = true;
    } else if (state_ == State::Running && !world_->gov) {
        // Particle mode: the sand has run out once nothing is left in the upper bulb.
        const DisplayCfg& d = world_->cfg.display;
        if (sim.counts().first == 0) {
            empty_clock_ += dt;
            if (d.auto_flip && empty_clock_ >= d.auto_flip_pause) flip();
        } else {
            empty_clock_ = 0;
        }
    }
}

void App::handle(const Event& e) {
    if (opt_.screensaver) {
        // Any real input ends a screensaver; the usual keys are not active in this mode.
        const double now = platform_.now();
        bool dismiss = false;
        switch (e.type) {
            case Event::KeyDown:
            case Event::MouseButton: dismiss = saver_.on_activity(now); break;
            case Event::MouseMove: dismiss = saver_.on_motion(e.w, e.h, now); break;
            case Event::Quit:
            case Event::Resize: break;
        }
        if (dismiss) quit_ = true;
        if (e.type == Event::KeyDown || e.type == Event::MouseMove || e.type == Event::MouseButton) return;
    }
    switch (e.type) {
        case Event::Quit: quit_ = true; break;
        case Event::Resize:
            if (e.w > 0 && e.h > 0) {
                w_ = e.w;
                h_ = e.h;
                have_backdrop_ = false;
            }
            break;
        case Event::MouseMove:
        case Event::MouseButton: break;
        case Event::KeyDown:
            switch (e.key) {
                case Key::Escape: quit_ = true; break;
                case Key::Space: paused_ = !paused_; cached_hud_ = "\x01"; break;
                case Key::Flip: flip(); break;
                case Key::Reset: reset(); break;
                case Key::Hud: hud_on_ = !hud_on_; cached_hud_ = "\x01"; break;
                case Key::Fullscreen: platform_.toggle_fullscreen(); break;
                case Key::TiltLeft: world_->sim->tilt += 5.0 * kPi / 180.0; break;
                case Key::TiltRight: world_->sim->tilt -= 5.0 * kPi / 180.0; break;
                case Key::Faster:
                case Key::Slower:
                case Key::None: break;
            }
            break;
    }
}

std::string App::clock_text(double seconds) {
    long s = static_cast<long>(std::ceil(seconds - 1e-9));
    if (s < 0) s = 0;
    char buf[32];
    if (s >= 3600) std::snprintf(buf, sizeof buf, "%ld:%02ld:%02ld", s / 3600, (s % 3600) / 60, s % 60);
    else std::snprintf(buf, sizeof buf, "%02ld:%02ld", s / 60, s % 60);
    return buf;
}

std::vector<HudLine> App::hud_lines() const {
    std::vector<HudLine> lines;
    if (!hud_on_) return lines;
    const auto c = world_->sim->counts();
    if (world_->gov) {
        if (state_ == State::Finished) lines.push_back({"DONE", 5});
        else if (state_ == State::Flipping) lines.push_back({"FLIP", 5});
        else lines.push_back({clock_text(timer_remaining()), 5});
    } else {
        lines.push_back({state_ == State::Flipping ? "FLIP" : std::to_string(world_->sim->n) + " grains", 4});
    }
    lines.push_back({"above " + std::to_string(c.first) + "  below " + std::to_string(c.second), 2});
    char buf[96];
    std::snprintf(buf, sizeof buf, "%.0f fps%s", fps_, paused_ ? "  PAUSED" : "");
    lines.push_back({physics_name_ + "  " + buf, 2});
    lines.push_back({"Space pause  F flip  R reset  H hud  Esc quit", 1});
    return lines;
}

void App::render_software(Framebuffer& out) {
    if (w_ <= 0) {
        w_ = world_->cfg.display.width;
        h_ = world_->cfg.display.height;
    }
    if (out.w != w_ || out.h != h_) out.resize(w_, h_);
    renderer_->draw_frame(out, make_view(w_, h_, *world_->geom, world_->cfg, world_->sim->tilt, fit_angle()),
                          *world_->sim, hud_lines());
}

void App::draw_and_present() {
    const View view = make_view(w_, h_, *world_->geom, world_->cfg, world_->sim->tilt, fit_angle());
    // The text is rebuilt at about 10 Hz (the grain counts change every frame while sand falls, and
    // every change costs an overlay redraw and upload); a key press forces an immediate refresh.
    if (cached_hud_ == "\x01" || ticks_ - hud_tick_ >= 6 || ticks_ < hud_tick_) {
        hud_cache_ = hud_lines();
        hud_tick_ = ticks_;
    }
    const std::vector<HudLine>& hud = hud_cache_;
    std::string hud_key;
    for (const HudLine& l : hud) hud_key += l.text + "|" + std::to_string(l.scale) + "\n";

    const bool view_changed = !have_backdrop_ || view != cached_view_;
    if (view_changed) {
        backdrop_.resize(w_, h_);
        renderer_->draw_backdrop(backdrop_, view);
        have_backdrop_ = true;
        cached_view_ = view;
    }
    if (view_changed) {  // glass outline, caps and highlights depend on the view only
        overlay_base_.resize(w_, h_);
        renderer_->draw_overlay(overlay_base_, view);
    }
    const bool overlay_changed = view_changed || hud_key != cached_hud_;
    if (overlay_changed) {  // the text changes a couple of times per second: copy and redraw it
        overlay_ = overlay_base_;
        renderer_->draw_hud(overlay_, hud);
        cached_hud_ = hud_key;
    }

    if (platform_.gpu_draw()) {
        renderer_->build_grain_batch(view, *world_->sim, shadow_verts_, grain_verts_);
        LayerFrame f;
        f.backdrop = &backdrop_;
        f.backdrop_changed = view_changed;
        f.overlay = &overlay_;
        f.overlay_changed = overlay_changed;
        f.shadow_verts = &shadow_verts_;
        f.grain_verts = &grain_verts_;
        platform_.draw_layers(f);
    } else {
        frame_ = backdrop_;
        renderer_->draw_grain_shadows(frame_, view, *world_->sim);
        renderer_->draw_grains(frame_, view, *world_->sim);
        frame_.composite(overlay_);
        platform_.present(frame_);
    }
}

int App::run() {
    int w = world_->cfg.display.width, h = world_->cfg.display.height;
    std::string error;
    DisplayCfg display = world_->cfg.display;
    if (opt_.screensaver) display.fullscreen = !opt_.embedded;  // an embedded saver fills its host window
    if (!platform_.open(display, opt_.render_mode, &w, &h, &error)) {
        error_ = "cannot open the window: " + error;
        return 2;
    }
    w_ = w;
    h_ = h;
    platform_.set_title(world_->cfg.display.title);
    if (opt_.screensaver) platform_.set_cursor_visible(false);
    saver_.start(platform_.now());

    double accum = 0, fps_clock = platform_.now(), last = fps_clock;
    int fps_frames = 0;
    while (!quit_) {
        for (const Event& e : platform_.poll()) handle(e);
        if (quit_) break;
        const double t = platform_.now();
        check_config(t);
        const double dt = std::min(t - last, 0.1);
        last = t;
        if (!paused_) accum += dt;
        int steps = 0;
        while (accum >= opt_.physics_dt && steps < 4) {
            tick(opt_.physics_dt);
            accum -= opt_.physics_dt;
            ++steps;
            if (opt_.max_ticks >= 0 && ticks_ >= opt_.max_ticks) quit_ = true;
        }
        if (steps == 4) accum = 0;  // cannot keep up: drop time instead of spiralling

        ++fps_frames;
        if (t - fps_clock >= 0.5) {
            fps_ = fps_frames / (t - fps_clock);
            fps_frames = 0;
            fps_clock = t;
        }
        draw_and_present();
        if (!world_->cfg.display.vsync) {
            const double frame_budget = 1.0 / std::max(world_->cfg.display.fps, 1);
            const double spent = platform_.now() - t;
            if (spent < frame_budget) platform_.sleep(frame_budget - spent);
        }
    }
    return 0;
}

}  // namespace hg
