// Platform without a window: scripted input, fake clock, records what was drawn.
#pragma once
#include <deque>

#include "platform.hpp"

namespace hg {

class NullPlatform : public Platform {
public:
    bool open(const DisplayCfg& cfg, const std::string& render_mode, int* w, int* h,
              std::string* error) override {
        if (fail_open) {
            if (error) *error = "scripted open failure";
            return false;
        }
        *w = cfg.width;
        *h = cfg.height;
        opened_with = render_mode;
        opened_cfg = cfg;
        return true;
    }
    std::vector<Event> poll() override {
        ++polls;
        clock_ += frame_seconds;
        std::vector<Event> out;
        if (!scripted.empty() && scripted.front().first <= polls) {
            // deliver every event scheduled for this poll
            while (!scripted.empty() && scripted.front().first <= polls) {
                out.push_back(scripted.front().second);
                scripted.pop_front();
            }
        }
        return out;
    }
    double now() const override { return clock_; }
    void sleep(double seconds) override {
        slept += seconds;
        clock_ += seconds;
    }
    bool gpu_draw() const override { return gpu; }
    void present(const Framebuffer& fb) override {
        ++presented;
        last = fb;
    }
    void draw_layers(const LayerFrame& f) override {
        ++layer_frames;
        if (f.backdrop_changed) ++backdrop_uploads;
        if (f.overlay_changed) ++overlay_uploads;
        last_shadow_verts = f.shadow_verts ? f.shadow_verts->size() : 0;
        last_grain_verts = f.grain_verts ? f.grain_verts->size() : 0;
    }
    void toggle_fullscreen() override { ++fullscreen_toggles; }
    void set_title(const std::string& t) override { title = t; }
    void set_fullscreen(bool f) override { fullscreen = f; ++fullscreen_sets; }
    void set_window_size(int w, int h) override { sized_w = w; sized_h = h; }
    void set_cursor_visible(bool v) override { cursor_visible = v; }
    void beep() override { ++beeps; }
    std::string describe() const override { return "null platform"; }

    // Schedule an event for the n-th call to poll() (1 based).
    void at_poll(long n, Event e) { scripted.emplace_back(n, e); }

    bool gpu = false, fail_open = false, cursor_visible = true;
    double frame_seconds = 1.0 / 60.0;
    long polls = 0, presented = 0, layer_frames = 0, backdrop_uploads = 0, overlay_uploads = 0;
    long fullscreen_toggles = 0, fullscreen_sets = 0, beeps = 0;
    bool fullscreen = false;
    int sized_w = 0, sized_h = 0;
    size_t last_shadow_verts = 0, last_grain_verts = 0;
    double slept = 0;
    std::string title, opened_with;
    DisplayCfg opened_cfg;
    Framebuffer last;
    std::deque<std::pair<long, Event>> scripted;

private:
    double clock_ = 0;
};

}  // namespace hg
