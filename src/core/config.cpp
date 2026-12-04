#include "config.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace hg {

namespace {

const char* kDefaults = R"JSON({
  "mode": "timer",
  "timer": {
    "hours": 0, "minutes": 1, "seconds": 0, "duration": null, "until": null,
    "time_scale": 1, "grains_per_second": 10, "min_grains": 60,
    "on_finish": "hold", "finish_sound": true, "flip_duration": 1.5
  },
  "particles": { "count": 1500 },
  "particle": {
    "size": "auto", "size_variation": 0.12, "fill_fraction": 0.85, "initial_speed": 0,
    "max_speed": 1000, "friction": 0.45, "restitution": 0.12
  },
  "hourglass": {
    "height": 1000, "width": 520, "neck_width": "auto", "neck_length": 14,
    "bulb_shape": "classic", "bulb_angle": 42, "allow_clogging": false
  },
  "physics": {
    "gravity": 1, "tilt": 0, "viscosity": 0, "air_resistance": 1, "air_pressure": 1,
    "bulb_friction": 0.35, "moisture": 0, "static_electricity": 0,
    "vibration": { "amplitude": 0, "frequency": 25, "axis": "both" }
  },
  "performance": {
    "max_particles": 6000, "substeps": 3, "iterations": 4, "sdf_resolution": 2.5, "seed": null
  },
  "gpu": { "physics": "auto", "render": "auto", "device": 0, "min_particles": 800 },
  "appearance": {
    "background_color": "#14161c", "background_color2": null,
    "outline_color": "#e6e9ef", "outline_width": 6,
    "glass_color": "#9fc4ff", "glass_opacity": 0.12, "glass_highlights": true,
    "cap_color": null, "cap_height": 26,
    "particle_color": "#f0c36a", "particle_opacity": 1,
    "particle_color_variation": 0.12, "particle_shading": true,
    "shadows": {
      "enabled": true, "color": "#000000", "opacity": 0.4,
      "offset": [18, 22], "blur": 8, "particle_shadows": true
    }
  },
  "display": {
    "width": 800, "height": 900, "title": "Hourglass", "fullscreen": false,
    "resizable": true, "fps": 60, "vsync": true, "hud_displayed": false, "hud_color": null,
    "auto_flip": false, "auto_flip_pause_seconds": 3, "auto_flip_pause_milliseconds": 0
  }
})JSON";

struct Limit {
    double lo, hi;
};

const std::map<std::string, Limit>& limits() {
    static const std::map<std::string, Limit> m = {
        {"timer.time_scale", {0.01, 100000}},       {"timer.grains_per_second", {0.01, 10000}},
        {"timer.min_grains", {2, 100000}},          
        {"timer.flip_duration", {0.1, 30}},         {"particles.count", {1, 200000}},
        {"particle.size_variation", {0, 0.6}},      {"particle.fill_fraction", {0.05, 1}},
        {"particle.initial_speed", {0, 5000}},      {"particle.max_speed", {10, 5000}},
        {"particle.friction", {0, 2}},              {"particle.restitution", {0, 0.95}},
        {"hourglass.height", {200, 5000}},          {"hourglass.width", {60, 5000}},
        {"hourglass.neck_length", {0, 500}},        {"hourglass.bulb_angle", {5, 85}},
        {"physics.gravity", {0, 50}},               {"physics.tilt", {-360, 360}},
        {"physics.viscosity", {0, 5000}},           {"physics.air_resistance", {0, 1000}},
        {"physics.air_pressure", {0, 1000}},        {"physics.bulb_friction", {0, 2}},
        {"physics.moisture", {0, 1}},               {"physics.static_electricity", {0, 1}},
        {"physics.vibration.amplitude", {0, 20}},   {"physics.vibration.frequency", {0.1, 500}},
        {"performance.max_particles", {10, 200000}}, {"performance.substeps", {1, 20}},
        {"performance.iterations", {1, 20}},        {"performance.sdf_resolution", {0.5, 20}},
        {"gpu.device", {0, 64}},                    {"gpu.min_particles", {0, 200000}},
        {"appearance.outline_width", {0, 60}},      {"appearance.glass_opacity", {0, 1}},
        {"appearance.cap_height", {0, 200}},        {"appearance.particle_opacity", {0, 1}},
        {"appearance.particle_color_variation", {0, 1}},
        {"appearance.shadows.opacity", {0, 1}},     {"appearance.shadows.blur", {0, 100}},
        {"display.width", {200, 8000}},              {"display.height", {200, 8000}},
        {"display.fps", {5, 500}},
        {"display.auto_flip_pause_seconds", {0, 86400}},
        {"display.auto_flip_pause_milliseconds", {0, 3600000}},
    };
    return m;
}

const std::map<std::string, std::vector<std::string>>& choices() {
    static const std::map<std::string, std::vector<std::string>> m = {
        {"mode", {"timer", "particles"}},
        {"timer.on_finish", {"hold", "exit"}},
        {"hourglass.bulb_shape", {"classic", "conical", "bell", "round", "parabolic"}},
        {"physics.vibration.axis", {"horizontal", "vertical", "both", "random"}},
        {"gpu.physics", {"auto", "on", "off"}},
        {"gpu.render", {"auto", "on", "off"}},
    };
    return m;
}

const std::set<std::string>& integers() {
    static const std::set<std::string> s = {
        "timer.min_grains", "particles.count",       "performance.max_particles",
        "performance.substeps", "performance.iterations", "gpu.device",
        "gpu.min_particles", "appearance.shadows.blur", "display.width",
        "display.height",     "display.fps"};
    return s;
}

const std::set<std::string>& flexible() {
    static const std::set<std::string> s = {
        "timer.duration",     "timer.until",         "particle.size",
        "hourglass.neck_width", "appearance.background_color2",
        "appearance.cap_color", "display.hud_color",  "performance.seed"};
    return s;
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string join_path(const std::string& base, const std::string& key) {
    return base.empty() ? key : base + "." + key;
}

Json coerce(const std::string& path, const Json& def, const Json& value) {
    if (flexible().count(path)) return value;
    auto ch = choices().find(path);
    if (ch != choices().end()) {
        std::string v = value.is_string() ? lower(value.as_string()) : "";
        if (std::find(ch->second.begin(), ch->second.end(), v) == ch->second.end()) {
            std::string list;
            for (auto& c : ch->second) list += (list.empty() ? "" : ", ") + c;
            throw ConfigError("'" + path + "' must be one of " + list);
        }
        return Json::string(v);
    }
    switch (def.type()) {
        case Json::Type::Bool:
            if (!value.is_bool()) throw ConfigError("'" + path + "' must be true or false");
            return value;
        case Json::Type::Number: {
            if (!value.is_number()) throw ConfigError("'" + path + "' must be a number");
            double v = value.as_number();
            auto lim = limits().find(path);
            if (lim != limits().end() && (v < lim->second.lo || v > lim->second.hi)) {
                double c = clampd(v, lim->second.lo, lim->second.hi);
                warn("'" + path + "' = " + fmt_num(v) + " is outside " + fmt_num(lim->second.lo) +
                     ".." + fmt_num(lim->second.hi) + "; using " + fmt_num(c));
                v = c;
            }
            if (integers().count(path)) v = std::floor(v + 0.5);
            return Json::number(v);
        }
        case Json::Type::String:
            if (!value.is_string()) throw ConfigError("'" + path + "' must be text");
            return value;
        default:  // array
            if (!value.is_array()) throw ConfigError("'" + path + "' must be a list");
            return value;
    }
}

Json merge(const Json& defaults, const Json& user, const std::string& path) {
    Json result = defaults;
    for (const auto& kv : user.members()) {
        if (!kv.first.empty() && kv.first[0] == '_') continue;  // comment keys
        const std::string p = join_path(path, kv.first);
        const Json* d = defaults.find(kv.first);
        if (!d) {
            warn("unknown setting '" + p + "' ignored");
            continue;
        }
        if (d->is_object()) {
            if (!kv.second.is_object()) throw ConfigError("'" + p + "' must be an object");
            result.set(kv.first, merge(*d, kv.second, p));
        } else {
            result.set(kv.first, coerce(p, *d, kv.second));
        }
    }
    return result;
}

// Typed readers over the merged tree.
const Json& at(const Json& root, const char* path) {
    const Json* cur = &root;
    std::stringstream ss{std::string(path)};
    std::string part;
    while (std::getline(ss, part, '.')) cur = cur->find(part);
    return *cur;
}
double num(const Json& r, const char* p) { return at(r, p).as_number(); }
int integer(const Json& r, const char* p) { return static_cast<int>(at(r, p).as_number()); }
bool flag(const Json& r, const char* p) { return at(r, p).as_bool(); }
std::string text(const Json& r, const char* p) { return at(r, p).as_string(); }
// Optional text (null -> empty).  Non-string values give an error.
std::string opt_text(const Json& r, const char* p) {
    const Json& v = at(r, p);
    if (v.is_null()) return "";
    if (v.is_string()) return v.as_string();
    throw ConfigError(std::string("'") + p + "' must be text or null");
}

}  // namespace

Json default_config_json() { return Json::parse(kDefaults); }

Config config_from_json(const Json& user) {
    if (!user.is_object()) throw ConfigError("the top level of the config must be a JSON object");
    const Json defaults = default_config_json();
    Json r = merge(defaults, user, "");
    Config c;
    c.merged = r;
    c.mode = text(r, "mode");

    TimerCfg& t = c.timer;
    t.hours = num(r, "timer.hours");
    t.minutes = num(r, "timer.minutes");
    t.seconds = num(r, "timer.seconds");
    {
        const Json& d = at(r, "timer.duration");
        if (d.is_number()) t.duration = fmt_num(d.as_number()) + "s";
        else t.duration = opt_text(r, "timer.duration");
    }
    t.until = opt_text(r, "timer.until");
    t.time_scale = num(r, "timer.time_scale");
    t.grains_per_second = num(r, "timer.grains_per_second");
    t.min_grains = integer(r, "timer.min_grains");
    t.on_finish = text(r, "timer.on_finish");
    t.finish_sound = flag(r, "timer.finish_sound");
    t.flip_duration = num(r, "timer.flip_duration");

    c.particle_count = integer(r, "particles.count");

    ParticleCfg& p = c.particle;
    {
        const Json& s = at(r, "particle.size");
        if (s.is_string() && lower(s.as_string()) == "auto") {
            p.size_auto = true;
        } else if (s.is_number()) {
            p.size_auto = false;
            p.size = s.as_number();
            if (p.size <= 0.3) throw ConfigError("particle.size must be > 0.3 world units");
        } else {
            throw ConfigError("particle.size must be a number (radius) or \"auto\"");
        }
    }
    p.size_variation = num(r, "particle.size_variation");
    p.fill_fraction = num(r, "particle.fill_fraction");
    p.initial_speed = num(r, "particle.initial_speed");
    p.max_speed = num(r, "particle.max_speed");
    p.friction = num(r, "particle.friction");
    p.restitution = num(r, "particle.restitution");

    HourglassCfg& h = c.hourglass;
    h.height = num(r, "hourglass.height");
    h.width = num(r, "hourglass.width");
    {
        const Json& n = at(r, "hourglass.neck_width");
        if (n.is_string() && lower(n.as_string()) == "auto") {
            h.neck_auto = true;
        } else if (n.is_number()) {
            h.neck_auto = false;
            h.neck_width = n.as_number();
        } else {
            throw ConfigError("hourglass.neck_width must be a number or \"auto\"");
        }
    }
    h.neck_length = num(r, "hourglass.neck_length");
    h.bulb_shape = text(r, "hourglass.bulb_shape");
    h.bulb_angle = num(r, "hourglass.bulb_angle");
    h.allow_clogging = flag(r, "hourglass.allow_clogging");

    PhysicsCfg& ph = c.physics;
    ph.gravity = num(r, "physics.gravity");
    ph.tilt = num(r, "physics.tilt");
    ph.viscosity = num(r, "physics.viscosity");
    ph.air_resistance = num(r, "physics.air_resistance");
    ph.air_pressure = num(r, "physics.air_pressure");
    ph.bulb_friction = num(r, "physics.bulb_friction");
    ph.moisture = num(r, "physics.moisture");
    ph.static_electricity = num(r, "physics.static_electricity");
    ph.vibration.amplitude = num(r, "physics.vibration.amplitude");
    ph.vibration.frequency = num(r, "physics.vibration.frequency");
    ph.vibration.axis = text(r, "physics.vibration.axis");

    PerformanceCfg& pf = c.performance;
    pf.max_particles = integer(r, "performance.max_particles");
    pf.substeps = integer(r, "performance.substeps");
    pf.iterations = integer(r, "performance.iterations");
    pf.sdf_resolution = num(r, "performance.sdf_resolution");
    {
        const Json& s = at(r, "performance.seed");
        if (s.is_number()) {
            pf.has_seed = true;
            pf.seed = static_cast<uint64_t>(std::llround(s.as_number()));
        } else if (!s.is_null()) {
            throw ConfigError("performance.seed must be a number or null");
        }
    }

    c.gpu.physics = text(r, "gpu.physics");
    c.gpu.render = text(r, "gpu.render");
    c.gpu.device = integer(r, "gpu.device");
    c.gpu.min_particles = integer(r, "gpu.min_particles");

    AppearanceCfg& a = c.appearance;
    a.background_color = text(r, "appearance.background_color");
    a.background_color2 = opt_text(r, "appearance.background_color2");
    a.outline_color = text(r, "appearance.outline_color");
    a.outline_width = num(r, "appearance.outline_width");
    a.glass_color = text(r, "appearance.glass_color");
    a.glass_opacity = num(r, "appearance.glass_opacity");
    a.glass_highlights = flag(r, "appearance.glass_highlights");
    a.cap_color = opt_text(r, "appearance.cap_color");
    a.cap_height = num(r, "appearance.cap_height");
    a.particle_color = text(r, "appearance.particle_color");
    a.particle_opacity = num(r, "appearance.particle_opacity");
    a.particle_color_variation = num(r, "appearance.particle_color_variation");
    a.particle_shading = flag(r, "appearance.particle_shading");
    a.shadows.enabled = flag(r, "appearance.shadows.enabled");
    a.shadows.color = text(r, "appearance.shadows.color");
    a.shadows.opacity = num(r, "appearance.shadows.opacity");
    {
        const Json& o = at(r, "appearance.shadows.offset");
        if (o.items().size() != 2 || !o.items()[0].is_number() || !o.items()[1].is_number())
            throw ConfigError("'appearance.shadows.offset' must be a list of two numbers");
        a.shadows.offset_x = o.items()[0].as_number();
        a.shadows.offset_y = o.items()[1].as_number();
    }
    a.shadows.blur = integer(r, "appearance.shadows.blur");
    a.shadows.particle_shadows = flag(r, "appearance.shadows.particle_shadows");

    DisplayCfg& w = c.display;
    w.width = integer(r, "display.width");
    w.height = integer(r, "display.height");
    w.title = text(r, "display.title");
    w.fullscreen = flag(r, "display.fullscreen");
    w.resizable = flag(r, "display.resizable");
    w.fps = integer(r, "display.fps");
    w.vsync = flag(r, "display.vsync");
    w.hud_displayed = flag(r, "display.hud_displayed");
    w.hud_color = opt_text(r, "display.hud_color");
    w.auto_flip = flag(r, "display.auto_flip");
    w.auto_flip_pause = num(r, "display.auto_flip_pause_seconds") +
                        num(r, "display.auto_flip_pause_milliseconds") / 1000.0;

    // Fail early on unreadable colours so the user sees the problem at startup.
    color_of(a.background_color, "appearance.background_color");
    if (!a.background_color2.empty()) color_of(a.background_color2, "appearance.background_color2");
    color_of(a.outline_color, "appearance.outline_color");
    color_of(a.glass_color, "appearance.glass_color");
    if (!a.cap_color.empty()) color_of(a.cap_color, "appearance.cap_color");
    color_of(a.particle_color, "appearance.particle_color");
    color_of(a.shadows.color, "appearance.shadows.color");
    if (!w.hud_color.empty()) color_of(w.hud_color, "display.hud_color");
    return c;
}

Json read_config_json(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw ConfigError("cannot read config file '" + path + "'");
    std::stringstream ss;
    ss << in.rdbuf();
    try {
        return Json::parse(ss.str());
    } catch (const ConfigError& e) {
        throw ConfigError("'" + path + "' is not valid JSON: " + e.what());
    }
}

bool is_combined_config(const Json& file, const std::string& wanted) {
    return !wanted.empty() || (file.is_object() && file.find("active") != nullptr);
}

std::vector<std::string> profile_names(const Json& file) {
    std::vector<std::string> names;
    if (!file.is_object()) return names;
    for (const auto& kv : file.members()) {
        if (kv.first.empty() || kv.first[0] == '_' || kv.first == "active" || kv.first == "display") continue;
        if (kv.second.is_object()) names.push_back(kv.first);
    }
    return names;
}

Json select_profile(const Json& file, const std::string& wanted, std::string* chosen) {
    if (!is_combined_config(file, wanted)) return file;
    std::string name = wanted;
    if (name.empty()) {
        const Json* a = file.find("active");
        if (!a || !a->is_string()) throw ConfigError("'active' must name one of the sections in the file");
        name = a->as_string();
    }
    const std::vector<std::string> names = profile_names(file);
    if (std::find(names.begin(), names.end(), name) == names.end()) {
        std::string list;
        for (const std::string& n : names) list += (list.empty() ? "" : ", ") + n;
        throw ConfigError("no section named '" + name + "' in the config file (available: " +
                          (list.empty() ? "none" : list) + ")");
    }
    if (chosen) *chosen = name;
    Json out = *file.find(name);
    const Json* shared = file.find("display");
    if (shared && !shared->is_object()) throw ConfigError("'display' must be an object");
    if (shared) {
        Json display = Json::object();
        for (const auto& kv : shared->members()) display.set(kv.first, kv.second);
        const Json* own = out.find("display");
        if (own && own->is_object())
            for (const auto& kv : own->members()) display.set(kv.first, kv.second);  // profile wins
        out.set("display", display);
    }
    return out;
}

Config load_config(const std::string& path, const std::string& profile) {
    if (path.empty()) return config_from_json(Json::object());
    return config_from_json(select_profile(read_config_json(path), profile));
}

void apply_override(Json& user, const std::string& assignment) {
    size_t eq = assignment.find('=');
    if (eq == std::string::npos || eq == 0)
        throw ConfigError("override '" + assignment + "' must look like section.key=value");
    std::string key = assignment.substr(0, eq), val = assignment.substr(eq + 1);
    Json value;
    try {
        value = Json::parse(val);
    } catch (const ConfigError&) {
        value = Json::string(val);  // bare words such as 'timer' or '#ff0000'
    }
    std::vector<std::string> parts;
    std::stringstream ss(key);
    std::string part;
    while (std::getline(ss, part, '.')) parts.push_back(part);
    Json* cur = &user;
    for (size_t i = 0; i + 1 < parts.size(); ++i) {
        Json* next = nullptr;
        for (auto& kv : const_cast<std::vector<std::pair<std::string, Json>>&>(cur->members()))
            if (kv.first == parts[i]) next = &kv.second;
        if (!next || !next->is_object()) next = &cur->set(parts[i], Json::object());
        cur = next;
    }
    cur->set(parts.back(), value);
}

// ------------------------------------------------------------------ colours
namespace {
struct Named {
    const char* name;
    int r, g, b, a;
};
const Named kNamed[] = {
    {"black", 0, 0, 0, 255},       {"white", 255, 255, 255, 255}, {"red", 220, 40, 40, 255},
    {"green", 50, 190, 80, 255},   {"blue", 50, 100, 230, 255},   {"yellow", 240, 210, 60, 255},
    {"orange", 240, 150, 40, 255}, {"purple", 150, 80, 200, 255}, {"pink", 240, 130, 190, 255},
    {"gray", 128, 128, 128, 255},  {"grey", 128, 128, 128, 255},  {"brown", 140, 90, 50, 255},
    {"gold", 230, 180, 60, 255},   {"sand", 230, 195, 120, 255},  {"silver", 192, 192, 192, 255},
    {"cyan", 60, 210, 220, 255},   {"magenta", 220, 60, 200, 255}, {"navy", 20, 30, 90, 255},
    {"teal", 30, 140, 140, 255},   {"transparent", 0, 0, 0, 0},
};
int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    return c - 'a' + 10;
}
}  // namespace

bool parse_color(const Json& value, const std::string& name, Color& out) {
    if (value.is_null()) return false;
    if (value.is_string()) {
        std::string s = lower(value.as_string());
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        for (const auto& n : kNamed) {
            if (s == n.name) {
                out = {n.r, n.g, n.b, n.a};
                return true;
            }
        }
        std::string h = (!s.empty() && s[0] == '#') ? s.substr(1) : s;
        bool ok = h.size() == 3 || h.size() == 6 || h.size() == 8;
        for (char ch : h)
            if (!std::isxdigit(static_cast<unsigned char>(ch))) ok = false;
        if (!ok) throw ConfigError(name + ": cannot understand colour '" + value.as_string() + "'");
        if (h.size() == 3) {
            std::string e;
            for (char ch : h) e += std::string(2, ch);
            h = e;
        }
        int v[4] = {0, 0, 0, 255};
        for (size_t i = 0; i < h.size() / 2; ++i) v[i] = hexval(h[2 * i]) * 16 + hexval(h[2 * i + 1]);
        out = {v[0], v[1], v[2], v[3]};
        return true;
    }
    if (value.is_array() && (value.items().size() == 3 || value.items().size() == 4)) {
        int v[4] = {0, 0, 0, 255};
        for (size_t i = 0; i < value.items().size(); ++i) {
            if (!value.items()[i].is_number())
                throw ConfigError(name + ": colour list must contain numbers");
            v[i] = static_cast<int>(clampd(std::floor(value.items()[i].as_number()), 0, 255));
        }
        out = {v[0], v[1], v[2], v[3]};
        return true;
    }
    throw ConfigError(name + ": cannot understand colour");
}

Color color_of(const std::string& text_, const std::string& name) {
    Color c;
    parse_color(Json::string(text_), name, c);
    return c;
}

// ------------------------------------------------------------------ durations
double parse_duration(const std::string& input) {
    std::string s = lower(input);
    size_t a = s.find_first_not_of(" \t");
    if (a == std::string::npos) throw ConfigError("empty duration");
    s = s.substr(a, s.find_last_not_of(" \t") - a + 1);
    auto bad = [&] { return ConfigError("bad duration '" + input + "'"); };
    if (s.find(':') != std::string::npos) {
        std::vector<double> nums;
        std::stringstream ss(s);
        std::string part;
        while (std::getline(ss, part, ':')) {
            char* end = nullptr;
            double v = std::strtod(part.c_str(), &end);
            if (part.empty() || *end != '\0') throw bad();
            nums.push_back(v);
        }
        if (s.back() == ':') throw bad();
        if (nums.size() == 2) return nums[0] * 60 + nums[1];
        if (nums.size() == 3) return nums[0] * 3600 + nums[1] * 60 + nums[2];
        throw bad();
    }
    static const std::map<std::string, double> units = {
        {"h", 3600},   {"hr", 3600},   {"hrs", 3600},  {"hour", 3600}, {"hours", 3600},
        {"m", 60},     {"min", 60},    {"mins", 60},   {"minute", 60}, {"minutes", 60},
        {"s", 1},      {"sec", 1},     {"secs", 1},    {"second", 1},  {"seconds", 1},
        {"", 1},       {"d", 86400},   {"day", 86400}, {"days", 86400}};
    double total = 0;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && s[i] == ' ') ++i;
        if (i >= s.size()) break;
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) throw bad();
        size_t j = i;
        while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j;
        if (j + 1 < s.size() && s[j] == '.' && std::isdigit(static_cast<unsigned char>(s[j + 1]))) {
            ++j;
            while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j;
        }
        double v = std::strtod(s.substr(i, j - i).c_str(), nullptr);
        while (j < s.size() && s[j] == ' ') ++j;
        size_t k = j;
        while (k < s.size() && std::isalpha(static_cast<unsigned char>(s[k]))) ++k;
        std::string unit = s.substr(j, k - j);
        auto it = units.find(unit);
        if (it == units.end())
            throw ConfigError("unknown time unit '" + unit + "' in duration '" + input + "'");
        total += v * it->second;
        i = k;
    }
    return total;
}

// ------------------------------------------------------------------ datetimes
namespace {
// Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant's algorithm).
long long days_from_civil(long long y, unsigned m, unsigned d) {
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<long long>(doe) - 719468;
}

bool valid_date(int y, int mo, int d, int h, int mi, int s) {
    if (mo < 1 || mo > 12 || d < 1 || h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 59)
        return false;
    static const int dim[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int days = dim[mo - 1] + ((mo == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) ? 1 : 0);
    return d <= days;
}

double local_epoch(int y, int mo, int d, int h, int mi, int s) {
    std::tm tm{};
    tm.tm_year = y - 1900;
    tm.tm_mon = mo - 1;
    tm.tm_mday = d;
    tm.tm_hour = h;
    tm.tm_min = mi;
    tm.tm_sec = s;
    tm.tm_isdst = -1;
    return static_cast<double>(std::mktime(&tm));
}
}  // namespace

double parse_until(const std::string& input) {
    std::string s = input;
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t a = s.find_first_not_of(" \t");
    s = (a == std::string::npos) ? "" : s.substr(a);
    auto fail = [&] {
        return ConfigError("cannot understand datetime '" + input +
                           "'; use e.g. '2026-12-31 23:59:00'");
    };
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, sec = 0, n = 0;

    // ISO style: YYYY-MM-DD[ T]HH:MM[:SS][Z|+HH:MM|-HH:MM], or date only.
    if (std::sscanf(s.c_str(), "%4d-%2d-%2d%n", &y, &mo, &d, &n) == 3 && n == 10) {
        std::string rest = s.substr(10);
        bool has_time = false;
        if (!rest.empty() && (rest[0] == ' ' || rest[0] == 'T' || rest[0] == 't')) {
            int n2 = 0;
            int got = std::sscanf(rest.c_str() + 1, "%2d:%2d:%2d%n", &h, &mi, &sec, &n2);
            if (got == 3) {
                rest = rest.substr(1 + static_cast<size_t>(n2));
                has_time = true;
            } else {
                sec = 0;
                got = std::sscanf(rest.c_str() + 1, "%2d:%2d%n", &h, &mi, &n2);
                if (got != 2) throw fail();
                rest = rest.substr(1 + static_cast<size_t>(n2));
                has_time = true;
            }
        }
        (void)has_time;
        if (!valid_date(y, mo, d, h, mi, sec)) throw fail();
        if (rest.empty()) return local_epoch(y, mo, d, h, mi, sec);
        double base = static_cast<double>(days_from_civil(y, static_cast<unsigned>(mo),
                                                          static_cast<unsigned>(d))) * 86400.0 +
                      h * 3600 + mi * 60 + sec;
        if (rest == "Z" || rest == "z") return base;
        int oh = 0, om = 0, n3 = 0;
        char sign = rest[0];
        if ((sign == '+' || sign == '-') &&
            std::sscanf(rest.c_str() + 1, "%2d:%2d%n", &oh, &om, &n3) == 2 &&
            static_cast<size_t>(n3) + 1 == rest.size()) {
            double off = oh * 3600 + om * 60;
            return sign == '+' ? base - off : base + off;
        }
        throw fail();
    }
    // Slash styles.
    int p1 = 0, p2 = 0, p3 = 0;
    sec = 0;
    auto time_tail = [&](const std::string& rest) -> bool {
        int hh = 0, mm = 0, ss = 0, nn = 0;
        if (std::sscanf(rest.c_str(), " %2d:%2d:%2d%n", &hh, &mm, &ss, &nn) == 3 &&
            static_cast<size_t>(nn) == rest.size()) {
            h = hh; mi = mm; sec = ss;
            return true;
        }
        if (std::sscanf(rest.c_str(), " %2d:%2d%n", &hh, &mm, &nn) == 2 &&
            static_cast<size_t>(nn) == rest.size()) {
            h = hh; mi = mm; sec = 0;
            return true;
        }
        return false;
    };
    if (std::sscanf(s.c_str(), "%4d/%2d/%2d%n", &p1, &p2, &p3, &n) == 3 && n == 10) {
        if (!time_tail(s.substr(10))) throw fail();
        if (!valid_date(p1, p2, p3, h, mi, sec)) throw fail();
        return local_epoch(p1, p2, p3, h, mi, sec);
    }
    if (std::sscanf(s.c_str(), "%2d/%2d/%4d%n", &p1, &p2, &p3, &n) == 3 && n == 10) {
        if (!time_tail(s.substr(10))) throw fail();
        // day/month/year first, then month/day/year
        if (valid_date(p3, p2, p1, h, mi, sec)) return local_epoch(p3, p2, p1, h, mi, sec);
        if (valid_date(p3, p1, p2, h, mi, sec)) return local_epoch(p3, p1, p2, h, mi, sec);
    }
    throw fail();
}

std::string format_epoch(double epoch) {
    std::time_t t = static_cast<std::time_t>(epoch);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[64];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

TimerPlan timer_seconds(const Config& cfg, double now_epoch) {
    const TimerCfg& t = cfg.timer;
    TimerPlan plan;
    if (now_epoch < 0) now_epoch = static_cast<double>(std::time(nullptr));
    if (!t.until.empty()) {
        double when = parse_until(t.until);
        double secs = when - now_epoch;
        if (secs <= 0)
            throw ConfigError("timer.until (" + t.until + ") is not in the future (now is " +
                              format_epoch(now_epoch) + ")");
        plan.seconds = secs;
        plan.has_until = true;
        plan.until_text = format_epoch(when);
        return plan;
    }
    double secs = !t.duration.empty() ? parse_duration(t.duration)
                                      : t.hours * 3600 + t.minutes * 60 + t.seconds;
    if (secs <= 0) throw ConfigError("timer duration must be greater than zero");
    plan.seconds = secs;
    return plan;
}

}  // namespace hg
