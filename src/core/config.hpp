// Typed configuration, loaded from JSON with defaults, validation and helpers.
#pragma once
#include <cstdint>
#include <string>

#include "common.hpp"
#include "json.hpp"

namespace hg {

struct Color {
    int r = 0, g = 0, b = 0, a = 255;
};

struct TimerCfg {
    double hours = 0, minutes = 1, seconds = 0;
    std::string duration;  // empty = unset
    std::string until;     // empty = unset
    double time_scale = 1, grains_per_second = 10;
    int min_grains = 60;
    std::string on_finish = "hold";  // hold or exit
    double flip_duration = 1.5;
    bool finish_sound = true;
};

struct ParticleCfg {
    bool size_auto = true;
    double size = 0;  // radius when !size_auto
    double size_variation = 0.12, fill_fraction = 0.85, initial_speed = 0, max_speed = 1000,
           friction = 0.45, restitution = 0.12;
};

struct HourglassCfg {
    double height = 1000, width = 520;
    bool neck_auto = true;
    double neck_width = 0;  // when !neck_auto
    double neck_length = 14;
    std::string bulb_shape = "classic";
    double bulb_angle = 42;
    bool allow_clogging = false;
};

struct VibrationCfg {
    double amplitude = 0, frequency = 25;
    std::string axis = "both";
};

struct PhysicsCfg {
    double gravity = 1, tilt = 0, viscosity = 0, air_resistance = 1, air_pressure = 1,
           bulb_friction = 0.35, moisture = 0, static_electricity = 0;
    VibrationCfg vibration;
};

struct PerformanceCfg {
    int max_particles = 6000, substeps = 3, iterations = 4;
    double sdf_resolution = 2.5;
    bool has_seed = false;
    uint64_t seed = 0;
};

// "auto" = use the GPU when available, "off" = never, "on" = require it (error if missing)
struct GpuCfg {
    std::string physics = "auto";   // auto | on | off
    std::string render = "auto";    // auto | on | off
    int device = 0;                 // OpenCL device index
    int min_particles = 800;        // below this the CPU is faster, so auto stays on the CPU
};

struct ShadowCfg {
    bool enabled = true;
    std::string color = "#000000";
    double opacity = 0.40;
    double offset_x = 18, offset_y = 22;
    int blur = 8;
    bool particle_shadows = true;
};

struct AppearanceCfg {
    std::string background_color = "#14161c";
    std::string background_color2;  // empty = none
    std::string outline_color = "#e6e9ef";
    double outline_width = 6;
    std::string glass_color = "#9fc4ff";
    double glass_opacity = 0.12;
    bool glass_highlights = true;
    std::string cap_color;  // empty = outline colour
    double cap_height = 26;
    std::string particle_color = "#f0c36a";
    double particle_opacity = 1, particle_color_variation = 0.12;
    bool particle_shading = true;
    ShadowCfg shadows;
};

struct DisplayCfg {
    int width = 800, height = 900;
    std::string title = "Hourglass";
    bool fullscreen = false, resizable = true;
    int fps = 60;
    bool vsync = true, hud_displayed = false;
    std::string hud_color;  // empty = automatic
    // Flip the glass by itself once all the sand has run out, after a pause.
    bool auto_flip = false;
    double auto_flip_pause = 3.0;  // seconds (auto_flip_pause_seconds + auto_flip_pause_milliseconds)
};

struct Config {
    std::string mode = "timer";
    TimerCfg timer;
    int particle_count = 1500;
    ParticleCfg particle;
    HourglassCfg hourglass;
    PhysicsCfg physics;
    PerformanceCfg performance;
    GpuCfg gpu;
    AppearanceCfg appearance;
    DisplayCfg display;
    Json merged;  // the full validated settings (used by --print-config)
};

// Defaults as JSON (the schema).
Json default_config_json();

// Merge a user JSON object over the defaults and validate.  Throws ConfigError.
Config config_from_json(const Json& user);
// Read and parse a JSON file without validating it.
Json read_config_json(const std::string& path);
// A combined file holds one object per setup ("profile"), each with the same layout as a
// single-setup file, plus an optional shared "display" section and an "active" key naming the
// profile to use:  { "active": "wet_sand", "display": {...}, "wet_sand": {...}, "syrup": {...} }
// A file is combined when it has an "active" key or a profile is asked for by name.
bool is_combined_config(const Json& file, const std::string& wanted_profile);
// Names of the profiles in a combined file, in file order.
std::vector<std::string> profile_names(const Json& file);
// Picks the profile (wanted, else "active") out of a combined file and returns it as a normal
// single-setup object, with the shared "display" settings underneath the profile's own.
// A file that is not combined is returned unchanged.  Throws ConfigError for unknown names.
Json select_profile(const Json& file, const std::string& wanted_profile, std::string* chosen = nullptr);
// Read, parse and validate a file (empty path = defaults only).
Config load_config(const std::string& path, const std::string& profile = "");
// Apply a dotted override such as "particles.count=500" to a JSON object.
void apply_override(Json& user, const std::string& assignment);

// Helpers
bool parse_color(const Json& value, const std::string& name, Color& out);  // false when null
Color color_of(const std::string& text, const std::string& name);
double parse_duration(const std::string& text);
// Returns seconds since the Unix epoch.  Naive values are local time.
double parse_until(const std::string& text);

struct TimerPlan {
    double seconds = 0;
    bool has_until = false;
    std::string until_text;
};
// now_epoch < 0 means "use the system clock".
TimerPlan timer_seconds(const Config& cfg, double now_epoch = -1);
std::string format_epoch(double epoch);

}  // namespace hg
