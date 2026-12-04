// Shared helpers for the tests: small fast configurations and sanity measurements.
#pragma once
#include <memory>
#include <string>

#include "../src/core/config.hpp"
#include "../src/core/world.hpp"

namespace hg_test {

// A config made quickly: coarse collision grid, small window.  `extra` is applied as
// "section.key=value" overrides (VALUE is JSON).
inline hg::Config fast_config(std::initializer_list<const char*> overrides = {}) {
    hg::Json u = hg::Json::object();
    hg::apply_override(u, "performance.sdf_resolution=5");
    hg::apply_override(u, "performance.seed=5");
    hg::apply_override(u, "display.hud_displayed=true");
    hg::apply_override(u, "display.width=320");
    hg::apply_override(u, "display.height=360");
    hg::apply_override(u, "gpu.physics=\"off\"");
    hg::apply_override(u, "gpu.render=\"off\"");
    for (const char* o : overrides) hg::apply_override(u, o);
    return hg::config_from_json(u);
}

inline std::unique_ptr<hg::World> fast_world(std::initializer_list<const char*> overrides = {},
                                             const hg::BuildOptions& opts = {}) {
    return hg::build_world(fast_config(overrides), opts);
}

inline double mean_y(const hg::Simulation& s) {
    double t = 0;
    for (int i = 0; i < s.n; ++i) t += s.py[i];
    return s.n ? t / s.n : 0.0;
}

inline double kinetic(const hg::Simulation& s) {
    double t = 0;
    for (int i = 0; i < s.n; ++i) t += 0.5 * s.mass[i] * (s.vx[i] * s.vx[i] + s.vy[i] * s.vy[i]);
    return t;
}

inline void run(hg::Simulation& s, double seconds, double dt = 1.0 / 60) {
    for (double t = 0; t < seconds; t += dt) s.step(dt);
}

// Smallest clearance of any grain from the glass wall (negative = poking through).
inline double min_clearance(const hg::Simulation& s) {
    double m = 1e30;
    for (int i = 0; i < s.n; ++i) {
        const double d = s.geom.sample(s.px[i], s.py[i]).d - s.r[i];
        if (d < m) m = d;
    }
    return m;
}

}  // namespace hg_test
