// Application logic: simulation ticks, timer completion, flipping, input, HUD and
// drawing.  Talks to the world only through Platform, so it runs headless in tests.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../core/world.hpp"
#include "../render/framebuffer.hpp"
#include "../render/renderer.hpp"
#include "platform.hpp"
#include "screensaver.hpp"

namespace hg {

// Builds a world and attaches the physics backend.  Returns the world and a one-line
// description of the physics backend ("CPU", "GPU (...)").
using WorldFactory = std::function<std::pair<std::unique_ptr<World>, std::string>()>;

// Config file to watch while running.  reload() re-reads and re-applies the settings; it returns false
// (and says why) when the file does not parse, in which case the settings in use are kept.
struct ConfigWatch {
    std::string path;                                       // empty = no watching
    double interval = 0.5;                                  // seconds between checks
    std::function<bool(std::string* why)> reload;
};

struct AppOptions {
    ConfigWatch watch;
    long max_ticks = -1;        // stop after this many physics ticks (-1 = run until quit)
    double physics_dt = 1.0 / 60.0;
    std::string render_mode = "auto";  // auto | on | off  (gpu.render)
    bool screensaver = false;          // fullscreen, no cursor, any input ends the program
    bool embedded = false;             // screensaver drawn inside a window owned by someone else
};

class App {
public:
    enum class State { Running, Finished, Flipping };

    App(WorldFactory factory, Platform& platform, AppOptions options = {});

    int run();  // window loop; returns the process exit code

    // ---- pieces exposed for tests and headless use ----
    void tick(double dt);
    void flip();
    double fit_angle() const;
    void reset();
    // Re-reads the watched config file when its content changed (checked at most every watch.interval
    // seconds).  Returns true when new settings were applied.
    bool check_config(double now);
    long reloads() const { return reloads_; }
    const std::string& reload_error() const { return reload_error_; }
    void handle(const Event& e);
    std::vector<HudLine> hud_lines() const;
    // Software render of the current state at the current window size.
    void render_software(Framebuffer& out);

    State state() const { return state_; }
    bool paused() const { return paused_; }
    bool quit_requested() const { return quit_; }
    long ticks() const { return ticks_; }
    double timer_remaining() const;
    const World& world() const { return *world_; }
    World& world() { return *world_; }
    const std::string& physics_name() const { return physics_name_; }
    int width() const { return w_; }
    int height() const { return h_; }
    bool hud_visible() const { return hud_on_; }
    double finished_for() const { return finished_clock_; }
    // Why run() returned a non-zero code (empty when it did not fail).
    const std::string& error() const { return error_; }

private:
    void start_timer_run();
    void finish();
    void draw_and_present();
    void build_world();
    void apply_display();
    bool read_watched(std::size_t* hash) const;
    static std::string clock_text(double seconds);

    WorldFactory factory_;
    Platform& platform_;
    AppOptions opt_;
    std::unique_ptr<World> world_;
    std::unique_ptr<Renderer> renderer_;
    std::string physics_name_;
    State state_ = State::Running;
    bool paused_ = false, quit_ = false, hud_on_ = false, beeped_ = false;
    long ticks_ = 0;
    int w_ = 0, h_ = 0;
    double empty_clock_ = 0;     // particle mode: seconds the upper bulb has been empty
    double finished_clock_ = 0;  // seconds since the timer finished
    double flip_t_ = 0, flip_from_ = 0;
    double fps_ = 0;
    DismissDetector saver_;
    DisplayCfg applied_;  // display settings currently in effect
    std::size_t watch_hash_ = 0;
    bool watch_known_ = false;
    double watch_last_ = -1e9;
    long reloads_ = 0;
    std::string reload_error_;

    // draw caches
    Framebuffer frame_, backdrop_, overlay_base_, overlay_;
    std::vector<GrainVertex> shadow_verts_, grain_verts_;
    View cached_view_;
    std::string cached_hud_;
    std::vector<HudLine> hud_cache_;
    long hud_tick_ = -100;  // physics tick at which hud_cache_ was taken (refreshed at about 10 Hz)
    std::string error_;
    bool have_backdrop_ = false;
    friend class AppTestAccess;
};

}  // namespace hg
