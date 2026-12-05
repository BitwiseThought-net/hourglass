// What the application needs from the operating system: a window, input, a clock.
// SdlPlatform implements it for real; NullPlatform implements it for tests and
// headless runs.  Everything else in the program is platform independent.
#pragma once
#include <string>
#include <vector>

#include "../core/config.hpp"
#include "../render/framebuffer.hpp"
#include "../render/renderer.hpp"

namespace hg {

enum class Key { None, Escape, Space, Flip, Reset, Hud, Fullscreen, TiltLeft, TiltRight, Faster, Slower };

struct Event {
    enum Type { Quit, KeyDown, Resize, MouseMove, MouseButton } type = Quit;
    Key key = Key::None;
    int w = 0, h = 0;  // Resize: the new size.  MouseMove: how far the pointer moved (dx, dy)
    static Event quit() { return {Quit, Key::None, 0, 0}; }
    static Event key_down(Key k) { return {KeyDown, k, 0, 0}; }
    static Event resize(int w, int h) { return {Resize, Key::None, w, h}; }
    static Event mouse_move(int dx, int dy) { return {MouseMove, Key::None, dx, dy}; }
    static Event mouse_button() { return {MouseButton, Key::None, 0, 0}; }
};

// Layers for the GPU drawing path.  Backdrop and overlay are only re-uploaded when flagged.
struct LayerFrame {
    const Framebuffer* backdrop = nullptr;
    bool backdrop_changed = false;
    const Framebuffer* overlay = nullptr;
    bool overlay_changed = false;
    const std::vector<GrainVertex>* shadow_verts = nullptr;
    const std::vector<GrainVertex>* grain_verts = nullptr;
};

class Platform {
public:
    virtual ~Platform() = default;
    // Opens the window.  On return *w and *h hold the drawable size in pixels.
    virtual bool open(const DisplayCfg& cfg, const std::string& render_mode, int* w, int* h,
                      std::string* error) = 0;
    virtual std::vector<Event> poll() = 0;
    virtual double now() const = 0;  // seconds, monotonic
    virtual void sleep(double seconds) = 0;
    virtual bool gpu_draw() const { return false; }  // true: use draw_layers instead of present
    virtual void present(const Framebuffer& fb) = 0;
    virtual void draw_layers(const LayerFrame&) {}
    virtual void toggle_fullscreen() {}
    virtual void set_title(const std::string&) {}
    virtual void set_fullscreen(bool) {}
    virtual void set_window_size(int, int) {}
    virtual void set_cursor_visible(bool) {}
    virtual void beep() {}
    virtual std::string describe() const { return "none"; }
};

}  // namespace hg
