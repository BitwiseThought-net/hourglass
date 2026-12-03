#include <cmath>
#include <set>

#include "../src/core/physics.hpp"
#include "../src/core/world.hpp"
#include "test_framework.hpp"
#include "test_helpers.hpp"

using namespace hg;
using namespace hg_test;

namespace {
// Particle-mode world with n grains.
std::unique_ptr<World> sand(int n, std::initializer_list<const char*> extra = {}) {
    std::string count = "particles.count=" + std::to_string(n);
    std::vector<const char*> all = {"mode=\"particles\"", count.c_str()};
    for (const char* e : extra) all.push_back(e);
    hg::Json u = hg::Json::object();
    hg::apply_override(u, "performance.sdf_resolution=5");
    hg::apply_override(u, "performance.seed=5");
    hg::apply_override(u, "gpu.physics=\"off\"");
    for (const char* o : all) hg::apply_override(u, o);
    return hg::build_world(hg::config_from_json(u));
}

struct CountingBackend : PhysicsBackend {
    int calls = 0;
    double last_dt = 0;
    std::string name() const override { return "counting"; }
    void step(Simulation& s, double dt) override {
        ++calls;
        last_dt = dt;
        s.time += dt;
    }
};
struct ThrowingBackend : PhysicsBackend {
    std::string name() const override { return "throwing"; }
    void step(Simulation&, double) override { throw std::runtime_error("device lost"); }
};
}  // namespace

TEST(physics_setup_sizes_and_radii) {
    auto w = sand(150);
    Simulation& s = *w->sim;
    CHECK_EQ(s.n, 150);
    CHECK_EQ(s.px.size(), static_cast<size_t>(150));
    CHECK(s.rmax >= s.r0 && s.rmin <= s.r0);
    CHECK(s.rmax <= s.r0 * 1.12 + 1e-9 && s.rmin >= s.r0 * 0.88 - 1e-9);
    for (int i = 0; i < s.n; ++i) {
        CHECK_NEAR(s.mass[i], (s.r[i] / s.r0) * (s.r[i] / s.r0), 1e-12);
        CHECK_NEAR(s.invm[i] * s.mass[i], 1.0, 1e-12);
        CHECK_NEAR(s.size_ratio[i], s.r0 / s.r[i], 1e-12);
    }
}

TEST(physics_place_puts_grains_inside_on_the_upper_side) {
    auto w = sand(200);
    Simulation& s = *w->sim;
    for (int i = 0; i < s.n; ++i) {
        CHECK(s.py[i] > 0);
        CHECK(s.geom.sample(s.px[i], s.py[i]).d > s.r[i] * 0.9);
        CHECK_NEAR(s.vx[i], 0.0, 0.0);
    }
    CHECK_EQ(s.counts().first, 200);
    CHECK_EQ(s.counts().second, 0);
}

TEST(physics_place_can_fill_the_lower_side) {
    auto w = sand(100);
    Simulation& s = *w->sim;
    s.place(-1.0);
    for (int i = 0; i < s.n; ++i) CHECK(s.py[i] < 0);
    s.tilt = kPi;
    CHECK_NEAR(s.upstream_sign(), -1.0, 0.0);
    CHECK_EQ(s.counts().first, 100);  // relative to gravity: all of them are "upstream"
}

TEST(physics_place_truncates_when_grains_do_not_fit) {
    auto w = sand(60, {"particle.size=9"});
    Simulation& s = *w->sim;
    const int fit = s.n;
    CHECK(fit > 0);
    // ask the same simulation for far more than fit by re-placing with a big count
    auto w2 = sand(5000, {"particle.size=9", "performance.max_particles=6000"});
    CHECK(w2->sim->n < 5000);
    CHECK_EQ(w2->sim->px.size(), static_cast<size_t>(w2->sim->n));
    CHECK_EQ(w2->sim->r.size(), static_cast<size_t>(w2->sim->n));
    CHECK_EQ(w2->sim->mass.size(), static_cast<size_t>(w2->sim->n));
    CHECK_EQ(w2->sim->invm.size(), static_cast<size_t>(w2->sim->n));
    CHECK_EQ(w2->sim->size_ratio.size(), static_cast<size_t>(w2->sim->n));
}

TEST(physics_initial_speed_is_applied) {
    auto w = sand(80, {"particle.initial_speed=300"});
    Simulation& s = *w->sim;
    for (int i = 0; i < s.n; ++i) CHECK_NEAR(std::hypot(s.vx[i], s.vy[i]), 300.0, 1e-6);
}

TEST(physics_same_seed_same_trajectory) {
    auto a = sand(80), b = sand(80);
    run(*a->sim, 1.0);
    run(*b->sim, 1.0);
    for (int i = 0; i < a->sim->n; ++i) {
        CHECK_EQ(a->sim->px[i], b->sim->px[i]);
        CHECK_EQ(a->sim->py[i], b->sim->py[i]);
    }
    auto c = sand(80, {"performance.seed=6"});
    bool differs = false;
    for (int i = 0; i < a->sim->n; ++i)
        if (a->sim->px[i] != c->sim->px[i]) differs = true;
    CHECK(differs);
}

TEST(physics_gravity_vector_follows_tilt) {
    auto w = sand(50);
    Simulation& s = *w->sim;
    Vec2 g = s.gravity_vector();
    CHECK_NEAR(g.x, 0.0, 1e-9);
    CHECK_NEAR(g.y, -G0, 1e-9);
    s.tilt = kPi / 2;  // glass rotated a quarter turn counter-clockwise
    g = s.gravity_vector();
    CHECK_NEAR(g.x, -G0, 1e-6);
    CHECK_NEAR(g.y, 0.0, 1e-6);
    s.tilt = kPi;
    g = s.gravity_vector();
    CHECK_NEAR(g.y, G0, 1e-6);
    CHECK_NEAR(s.upstream_sign(), -1.0, 0.0);
    s.tilt = 0;
    CHECK_NEAR(s.upstream_sign(), 1.0, 0.0);
}

TEST(physics_config_tilt_is_clockwise_degrees) {
    auto w = sand(50, {"physics.tilt=90"});
    CHECK_NEAR(w->sim->tilt, -kPi / 2, 1e-12);
    auto z = sand(50, {"physics.gravity=0"});
    Vec2 g = z->sim->gravity_vector();
    CHECK_NEAR(g.x, 0.0, 1e-12);
    CHECK_NEAR(g.y, 0.0, 1e-12);
}

TEST(physics_vibration_axes) {
    const char* axes[] = {"horizontal", "vertical", "both", "random"};
    for (const char* axis : axes) {
        std::string a = std::string("physics.vibration.axis=\"") + axis + "\"";
        auto w = sand(50, {"physics.vibration.amplitude=1", a.c_str(), "physics.vibration.frequency=10"});
        Simulation& s = *w->sim;
        std::set<long> xs, ys;
        for (int i = 0; i < 40; ++i) {
            s.time = i * 0.013;
            Vec2 g = s.gravity_vector();
            xs.insert(std::lround((g.x) / 10));
            ys.insert(std::lround((g.y + G0) / 10));
        }
        const std::string name = axis;
        if (name == "horizontal") CHECK(xs.size() > 5 && ys.size() == 1);
        if (name == "vertical") CHECK(xs.size() == 1 && ys.size() > 5);
        if (name == "both") CHECK(xs.size() > 5 && ys.size() > 5);
        if (name == "random") CHECK(xs.size() > 5 && ys.size() > 5);
    }
}

TEST(physics_sand_falls_through_the_neck_and_stays_inside) {
    auto w = sand(250);
    Simulation& s = *w->sim;
    const double y0 = mean_y(s);
    run(s, 4.0);
    CHECK(mean_y(s) < y0 - 50);
    CHECK(s.counts().second > 0);
    CHECK(min_clearance(s) > -2.0);  // nothing pokes through the glass
    for (int i = 0; i < s.n; ++i) CHECK(std::isfinite(s.px[i]) && std::isfinite(s.py[i]));
    CHECK(s.time > 3.9);
    CHECK(s.last_pairs > 0);
}

TEST(physics_everything_ends_up_below_and_comes_to_rest) {
    auto w = sand(150);
    Simulation& s = *w->sim;
    run(s, 14.0);
    CHECK_EQ(s.counts().first, 0);
    CHECK(kinetic(s) < 4000);
    CHECK(min_clearance(s) > -2.0);
}

TEST(physics_zero_gravity_nothing_moves) {
    auto w = sand(100, {"physics.gravity=0"});
    Simulation& s = *w->sim;
    const double y0 = mean_y(s);
    run(s, 1.0);
    CHECK_NEAR(mean_y(s), y0, 1.0);
}

TEST(physics_viscosity_slows_the_fall) {
    auto thin = sand(150), thick = sand(150, {"physics.viscosity=40"});
    run(*thin->sim, 2.0);
    run(*thick->sim, 2.0);
    CHECK(mean_y(*thick->sim) > mean_y(*thin->sim) + 20);
}

TEST(physics_air_resistance_and_pressure_slow_grains) {
    // grains fall freely in a wide open glass: quadratic drag should lower the speed
    auto base = sand(120, {"hourglass.neck_width=200", "physics.air_resistance=1"});
    auto drag = sand(120, {"hourglass.neck_width=200", "physics.air_resistance=60"});
    auto both = sand(120, {"hourglass.neck_width=200", "physics.air_resistance=60", "physics.air_pressure=3"});
    run(*base->sim, 1.2);
    run(*drag->sim, 1.2);
    run(*both->sim, 1.2);
    CHECK(mean_y(*drag->sim) > mean_y(*base->sim) + 5);
    CHECK(mean_y(*both->sim) >= mean_y(*drag->sim) - 1);
    // air pressure of zero equals no drag at all
    auto vac = sand(120, {"hourglass.neck_width=200", "physics.air_pressure=0"});
    CHECK_NEAR(vac->sim->drag_quad, 0.0, 0.0);
}

TEST(physics_speed_limit_is_enforced) {
    auto w = sand(100, {"particle.max_speed=60", "hourglass.neck_width=200"});
    Simulation& s = *w->sim;
    for (int k = 0; k < 120; ++k) {
        s.step(1.0 / 60);
        for (int i = 0; i < s.n; ++i) CHECK(std::hypot(s.vx[i], s.vy[i]) < 60.0 * 1.6);
    }
}

TEST(physics_restitution_makes_grains_bounce) {
    auto hard = sand(100, {"particle.restitution=0.9", "hourglass.neck_width=200"});
    auto soft = sand(100, {"particle.restitution=0", "hourglass.neck_width=200"});
    double ke_hard = 0, ke_soft = 0;
    for (int k = 0; k < 360; ++k) {
        hard->sim->step(1.0 / 60);
        soft->sim->step(1.0 / 60);
        if (k > 120) {
            ke_hard += kinetic(*hard->sim);
            ke_soft += kinetic(*soft->sim);
        }
    }
    CHECK(ke_hard > ke_soft);
}

TEST(physics_friction_settings_all_run_and_hold_sand_back) {
    auto slick = sand(120, {"particle.friction=0", "physics.bulb_friction=0"});
    auto rough = sand(120, {"particle.friction=1.5", "physics.bulb_friction=1.5"});
    run(*slick->sim, 3.0);
    run(*rough->sim, 3.0);
    CHECK(min_clearance(*slick->sim) > -2.0 && min_clearance(*rough->sim) > -2.0);
    CHECK(rough->sim->counts().second <= slick->sim->counts().second);
}

TEST(physics_moisture_makes_sand_cohesive) {
    auto dry = sand(150), wet = sand(150, {"physics.moisture=1"});
    CHECK_NEAR(dry->sim->coh_range, 0.0, 0.0);
    CHECK_NEAR(wet->sim->coh_range, 0.30, 0.0);
    run(*dry->sim, 3.0);
    run(*wet->sim, 3.0);
    CHECK(wet->sim->counts().second < dry->sim->counts().second);  // wet sand flows more slowly
    CHECK(min_clearance(*wet->sim) > -3.0);
}

TEST(physics_static_electricity_repels_and_clings) {
    auto w = sand(150, {"physics.static_electricity=1"});
    Simulation& s = *w->sim;
    CHECK_NEAR(s.static_range, 3.0, 0.0);
    run(s, 2.0);
    for (int i = 0; i < s.n; ++i) CHECK(std::isfinite(s.px[i]) && std::isfinite(s.py[i]));
    CHECK(min_clearance(s) > -4.0);
    CHECK(s.last_pairs > 0);
    // both forces together
    auto both = sand(100, {"physics.static_electricity=0.6", "physics.moisture=0.5"});
    run(*both->sim, 1.0);
    CHECK(min_clearance(*both->sim) > -4.0);
}

TEST(physics_vibration_adds_energy) {
    auto still = sand(150, {"physics.gravity=0.2"});
    auto shaken = sand(150, {"physics.gravity=0.2", "physics.vibration.amplitude=1.5",
                             "physics.vibration.axis=\"horizontal\""});
    run(*still->sim, 1.5);
    run(*shaken->sim, 1.5);
    CHECK(kinetic(*shaken->sim) > kinetic(*still->sim));
}

TEST(physics_throat_choke_and_kick_slow_and_agitate) {
    auto open = sand(200), choked = sand(200);
    choked->sim->choke = 5000;
    run(*open->sim, 2.5);
    run(*choked->sim, 2.5);
    CHECK(choked->sim->counts().second < open->sim->counts().second);
    CHECK(min_clearance(*choked->sim) > -2.0);

    auto kicked = sand(200);
    kicked->sim->choke = 5000;
    kicked->sim->kick = 0.06;
    run(*kicked->sim, 2.0);
    CHECK(min_clearance(*kicked->sim) > -3.0);
}

TEST(physics_particle_size_variation_zero_gives_equal_grains) {
    auto w = sand(80, {"particle.size_variation=0"});
    CHECK_NEAR(w->sim->rmax, w->sim->rmin, 1e-12);
}

TEST(physics_empty_simulation_is_a_no_op) {
    auto w = sand(60);
    Simulation& s = *w->sim;
    s.n = 0;
    s.px.clear(); s.py.clear(); s.vx.clear(); s.vy.clear();
    s.prevx.clear(); s.prevy.clear();
    s.step(1.0 / 60);  // must not crash
    CHECK(s.time > 0);
}

TEST(physics_backend_takes_over_step) {
    auto w = sand(60);
    Simulation& s = *w->sim;
    CHECK(s.backend() == nullptr);
    auto be = std::make_shared<CountingBackend>();
    s.set_backend(be);
    CHECK(s.backend() == be.get());
    const double y0 = mean_y(s);
    s.step(0.02);
    s.step(0.03);
    CHECK_EQ(be->calls, 2);
    CHECK_NEAR(be->last_dt, 0.03, 1e-12);
    CHECK_NEAR(mean_y(s), y0, 0.0);  // the CPU path did not run
    s.set_backend(nullptr);
    s.step(0.02);
    CHECK_EQ(be->calls, 2);
}

TEST(physics_failing_backend_falls_back_to_cpu_with_a_warning) {
    auto w = sand(60);
    Simulation& s = *w->sim;
    s.set_backend(std::make_shared<ThrowingBackend>());
    WarnCapture cap;
    const double y0 = mean_y(s);
    run(s, 0.5);
    CHECK(cap.contains("GPU physics failed (device lost)"));
    CHECK_EQ(cap.messages.size(), static_cast<size_t>(1));  // warned once, not every frame
    CHECK(s.backend() == nullptr);
    CHECK(mean_y(s) < y0);  // the CPU took over
}

TEST(physics_mark_dirty_bumps_the_revision) {
    auto w = sand(60);
    const unsigned long r = w->sim->revision;
    w->sim->mark_dirty();
    CHECK_EQ(w->sim->revision, r + 1);
}
