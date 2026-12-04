#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hg {

namespace {
std::string fmt(const char* f, double a) {
    char b[128];
    std::snprintf(b, sizeof b, f, a);
    return b;
}
}  // namespace

std::string World::describe() const {
    const Geometry& g = *geom;
    const double d = 2 * radius;
    std::string s;
    s += "mode            : " + mode + "\n";
    s += "grains          : " + std::to_string(sim->n) + "\n";
    s += "grain radius    : " + fmt("%.2f", radius) + " units (glass is " + fmt("%.0f", g.H) +
         " tall)\n";
    s += "neck width      : " + fmt("%.1f", g.neck_width) + " units = " +
         fmt("%.1f", g.neck_width / d) + " grain diameters\n";
    s += "bulb shape      : " + cfg.hourglass.bulb_shape + "\n";
    if (mode == "timer") {
        long total = std::lround(total_seconds);
        char t[64];
        std::snprintf(t, sizeof t, "%02ld:%02ld:%02ld", total / 3600, (total % 3600) / 60, total % 60);
        s += std::string("timer           : ") + t;
        if (has_until) s += " (until " + until_text + ")";
        s += "\n";
        s += "required flow   : " +
             fmt("%.2f", sim->n / total_seconds * cfg.timer.time_scale) + " grains/s\n";
    }
    for (const auto& note : notes) s += "note            : " + note + "\n";
    if (!s.empty()) s.pop_back();
    return s;
}

std::unique_ptr<World> build_world(const Config& cfg, const BuildOptions& opts) {
    auto w = std::make_unique<World>();
    w->cfg = cfg;
    w->mode = cfg.mode;
    const HourglassCfg& h = cfg.hourglass;
    const ParticleCfg& p = cfg.particle;
    const PerformanceCfg& perf = cfg.performance;
    Rng rng(opts.has_seed ? opts.seed : (perf.has_seed ? perf.seed : 0xC0FFEEULL));
    const double gravity = cfg.physics.gravity * G0;

    int n_req;
    double scale = 1.0;
    if (cfg.mode == "timer") {
        TimerPlan plan = timer_seconds(cfg, opts.now_epoch);
        w->total_seconds = plan.seconds;
        w->has_until = plan.has_until;
        w->until_text = plan.until_text;
        n_req = grain_count(cfg, plan.seconds);
        scale = cfg.timer.time_scale;
    } else {
        n_req = cfg.particle_count;
        if (n_req > perf.max_particles) {
            warn("particles.count " + std::to_string(n_req) + " exceeds performance.max_particles " +
                 std::to_string(perf.max_particles) + "; using " +
                 std::to_string(perf.max_particles) +
                 " (raise max_particles to override; large counts run slowly)");
            n_req = perf.max_particles;
        }
    }

    const double provisional = h.neck_auto ? 50.0 : h.neck_width;
    BulbShape shape = shape_from_name(h.bulb_shape);
    w->geom = std::make_unique<Geometry>(h.height, h.width, provisional, h.neck_length, shape,
                                         h.bulb_angle, perf.sdf_resolution);
    Geometry& geom = *w->geom;
    if (provisional >= geom.wm * 2 * 0.9) warn("neck_width is nearly as wide as the bulb; clamped");
    geom.build_sdf();

    double radius;
    if (p.size_auto) radius = geom.radius_for_count(n_req, p.fill_fraction, p.size_variation);
    else radius = p.size;
    double rmax = radius * (1 + p.size_variation);

    double neck;
    if (h.neck_auto) {
        const double horizon = cfg.mode == "timer" ? w->total_seconds / scale : 1e9;
        neck = auto_neck_width(radius, n_req, horizon, gravity, geom.wm);
    } else {
        neck = h.neck_width;
    }
    // A neck that was asked for is kept.  Automatic grains shrink to pass through it: with
    // allow_clogging false they get about 2.8 diameters of room, with it true only 1.6, so the
    // sand falls as a single-file stream.
    if (!h.neck_auto && p.size_auto) {
        const double room = h.allow_clogging ? 1.6 : 2.8;  // neck width in grain diameters
        if (neck < room * 2 * rmax) {
            const double fit = neck / (room * 2 * (1 + p.size_variation));
            if (fit >= 1.0) {
                w->notes.push_back("grains made smaller (radius " + fmt("%.2f", radius) + " to " +
                                   fmt("%.2f", fit) + ") so they pass your neck_width of " + fmt("%.1f", neck));
                radius = fit;
                rmax = radius * (1 + p.size_variation);
            }
        }
    }
    const double min_neck = 2.8 * 2 * rmax;
    if (!h.allow_clogging && neck < min_neck) {
        w->notes.push_back("neck widened from " + fmt("%.1f", neck) + " to " +
                           fmt("%.1f", min_neck) +
                           " units to avoid clogging (set hourglass.allow_clogging=true to keep it)");
        neck = min_neck;
    }
    if (neck != provisional) {
        geom.set_neck(neck);
        geom.build_sdf();
    }

    w->sim = std::make_unique<Simulation>(geom, cfg, n_req, radius, rng);
    Simulation& sim = *w->sim;
    sim.place(sim.upstream_sign());
    if (sim.n == 0)
        throw ConfigError(
            "no grains fit in the glass at this particle.size; use a smaller size or \"auto\"");
    if (sim.n < n_req)
        w->notes.push_back("only " + std::to_string(sim.n) + " of " + std::to_string(n_req) +
                           " grains fit in the upper bulb at this grain size; use a smaller "
                           "particle.size or particle.size=\"auto\"");
    sim.zone_half = geom.y_neck + 2.5 * 2 * radius;

    w->n = sim.n;
    w->radius = radius;
    if (cfg.mode == "timer") {
        const double free = estimate_free_rate(radius, geom.neck_width, gravity);
        w->gov = std::make_unique<Governor>(sim, w->total_seconds, scale, free);
        if (free < 1.2 * sim.n / w->total_seconds * scale)
            w->notes.push_back("the neck may be too small to empty on time; widen "
                               "hourglass.neck_width or lower timer.time_scale");
    }
    return w;
}

}  // namespace hg
