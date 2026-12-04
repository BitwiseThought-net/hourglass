#include <cmath>

#include "../src/core/timer.hpp"
#include "../src/core/world.hpp"
#include "test_framework.hpp"
#include "test_helpers.hpp"

using namespace hg;
using namespace hg_test;

// ------------------------------------------------------------------ planning helpers
TEST(timer_grain_count_rules) {
    Config c = fast_config({"timer.grains_per_second=10", "timer.min_grains=60", "performance.max_particles=500"});
    CHECK_EQ(grain_count(c, 30), 300);
    CHECK_EQ(grain_count(c, 2), 60);       // minimum
    CHECK_EQ(grain_count(c, 3600), 500);   // maximum
    CHECK_EQ(grain_count(c, 30.04), 300);  // rounded
    CHECK_EQ(grain_count(c, 30.06), 301);
}

TEST(timer_free_rate_grows_with_neck_and_gravity) {
    const double a = estimate_free_rate(6, 40, 2500);
    const double b = estimate_free_rate(6, 80, 2500);
    const double c = estimate_free_rate(6, 80, 10000);
    CHECK(b > a);
    CHECK(c > b);
    CHECK(a > 0);
    // a neck narrower than the clearance still gives a small positive rate
    CHECK(estimate_free_rate(6, 5, 2500) > 0);
    // gravity below 1 is treated as 1 (no NaN)
    CHECK(std::isfinite(estimate_free_rate(6, 40, 0)));
    CHECK(estimate_free_rate(6, 40, 2500, 0.4) < estimate_free_rate(6, 40, 2500, 0.8));
}

TEST(timer_auto_neck_width) {
    const double d = 12;
    const double w = auto_neck_width(6, 300, 60, 2500, 260);
    CHECK(w >= 3.6 * d - 1e-9);
    CHECK(w <= 0.35 * 2 * 260 + 1e-9);
    // a much faster flow demand needs a wider neck
    CHECK(auto_neck_width(6, 3000, 2, 2500, 260) > w);
    // an impossible demand is capped
    CHECK_NEAR(auto_neck_width(6, 100000, 0.001, 2500, 260), 0.35 * 2 * 260, 1e-9);
    CHECK(std::isfinite(auto_neck_width(6, 100, 0, 2500, 260)));
}

// ------------------------------------------------------------------ governor
TEST(governor_start_and_stop_run) {
    auto w = fast_world({"timer.duration=\"40s\""});
    Governor& g = *w->gov;
    CHECK(!g.active);
    g.update(0.1, 100);  // inactive: no effect
    CHECK_NEAR(g.clock, 0.0, 0.0);

    const int n = w->sim->n;
    g.start_run(n, n);
    CHECK(g.active);
    CHECK(!g.finished);
    CHECK_EQ(g.n0, n);
    CHECK_NEAR(g.run_seconds, 40.0, 1e-9);
    CHECK(g.z >= 0 && g.z <= 1);
    CHECK_NEAR(w->sim->choke, std::expm1(g.z * std::log(K_HI + 1.0)), 1e-6 * (1 + w->sim->choke));
    CHECK_NEAR(g.remaining(), 40.0, 1e-9);

    // a half-empty glass gets half the time
    g.start_run(n / 2, n);
    CHECK_NEAR(g.run_seconds, 40.0 * (n / 2) / n, 1e-9);
    g.start_run(0, n);  // never divides by zero
    CHECK_EQ(g.n0, 1);

    g.stop_run();
    CHECK(!g.active);
    CHECK_NEAR(w->sim->choke, 0.0, 0.0);
    CHECK_NEAR(w->sim->kick, 0.0, 0.0);
}

TEST(governor_finishes_and_flushes) {
    auto w = fast_world({"timer.duration=\"10s\"", "timer.time_scale=2"});
    Governor& g = *w->gov;
    const int n = w->sim->n;
    g.start_run(n, n);
    for (int i = 0; i < 100; ++i) {
        w->sim->time += 0.1;
        g.update(0.1, n);
    }
    // 10 s of real time at 2x is 20 timer seconds: past the 10 s run
    CHECK(g.finished);
    CHECK_NEAR(g.remaining(), 0.0, 0.0);
    CHECK_NEAR(g.z, 0.0, 0.0);  // throat fully open to flush what is left
    CHECK_NEAR(w->sim->choke, 0.0, 0.0);
}

TEST(governor_chokes_when_ahead_and_opens_when_behind) {
    auto w = fast_world({"timer.duration=\"60s\""});
    Governor& g = *w->gov;
    const int n = w->sim->n;
    g.start_run(n, n);
    double z_behind = 0, z_ahead = 0;
    // far behind schedule: the sand is not leaving fast enough, so the neck must open up
    for (int i = 0; i < 200; ++i) {
        w->sim->time += 0.05;
        g.update(0.05, n);
    }
    z_behind = g.z;
    g.start_run(n, n);
    // far ahead of schedule: nearly everything has already passed
    for (int i = 0; i < 200; ++i) {
        w->sim->time += 0.05;
        g.update(0.05, 3);
    }
    z_ahead = g.z;
    CHECK(z_ahead > z_behind);
    CHECK(z_ahead >= 0 && z_ahead <= 1 && z_behind >= 0 && z_behind <= 1);
}

TEST(governor_anti_clog_kick) {
    auto w = fast_world({"timer.duration=\"60s\""});
    Governor& g = *w->gov;
    const int n = w->sim->n;
    g.start_run(n, n);
    // flow has stopped (the count never changes) although the throat is open
    for (int i = 0; i < 400; ++i) {
        w->sim->time += 0.05;
        g.update(0.05, n);
    }
    CHECK(g.stalled > 2.0);
    CHECK_NEAR(w->sim->kick, 0.06, 0.0);
    // flow resumes: the kick switches off again
    int up = n;
    for (int i = 0; i < 400; ++i) {
        w->sim->time += 0.05;
        up = std::max(0, up - 1);
        g.update(0.05, up);
    }
    CHECK_NEAR(w->sim->kick, 0.0, 0.0);
    CHECK(g.q_meas > 0);
}

namespace {
// Runs a real simulation under the governor and returns the time the upper bulb emptied.
double empty_time(World& w, double limit) {
    Simulation& s = *w.sim;
    s.tilt = 0;
    w.gov->start_run(s.counts().first, s.n);
    const double dt = 1.0 / 60;
    for (double t = 0; t < limit; t += dt) {
        s.step(dt);
        const int up = s.counts().first;
        w.gov->update(dt, up);
        if (up == 0) return t;
    }
    return -1;
}
}  // namespace

TEST(governor_real_sand_runs_out_on_schedule_20s) {
    auto w = fast_world({"timer.duration=\"20s\"", "timer.grains_per_second=8"});
    const double t = empty_time(*w, 40);
    CHECK(t > 0);
    CHECK_NEAR(t, 20.0, 1.6);
}

TEST(governor_real_sand_runs_out_on_schedule_fast_clock) {
    // 10 minutes at 30x is 20 real seconds
    auto w = fast_world({"timer.duration=\"10m\"", "timer.time_scale=30", "timer.grains_per_second=0.4"});
    const double t = empty_time(*w, 40);
    CHECK(t > 0);
    CHECK_NEAR(t, 20.0, 2.0);
}

// ------------------------------------------------------------------ world building
TEST(world_timer_plan) {
    auto w = fast_world({"timer.duration=\"30s\"", "timer.grains_per_second=8"});
    CHECK_EQ(w->mode, std::string("timer"));
    CHECK_NEAR(w->total_seconds, 30.0, 0.0);
    CHECK_EQ(w->sim->n, 240);
    CHECK_EQ(w->n, 240);
    CHECK(w->gov != nullptr);
    CHECK(!w->has_until);
    const double d = 2 * w->radius;
    CHECK(w->geom->neck_width >= 2.8 * 2 * w->radius * 1.12 - 1e-9);
    CHECK(w->geom->neck_width / d >= 3.0);
    for (int i = 0; i < w->sim->n; ++i) CHECK(w->sim->py[i] > 0);
}

TEST(world_timer_until_date) {
    BuildOptions o;
    o.now_epoch = parse_until("2031-03-04 12:00:00");
    auto w = fast_world({"timer.until=\"2031-03-04 12:05:00\""}, o);
    CHECK_NEAR(w->total_seconds, 300.0, 0.0);
    CHECK(w->has_until);
    CHECK(w->describe().find("until 2031-03-04 12:05:00") != std::string::npos);
    CHECK_EQ(w->sim->n, 300 * 10 > 6000 ? 6000 : 300 * 10 / 1);
}

TEST(world_short_and_long_timers_clamp_the_grain_count) {
    CHECK_EQ(fast_world({"timer.duration=\"2s\"", "timer.min_grains=80"})->sim->n, 80);
    CHECK_EQ(fast_world({"timer.hours=5", "performance.max_particles=150"})->sim->n, 150);
}

TEST(world_time_scale_widens_the_neck) {
    auto slow = fast_world({"timer.duration=\"60s\""});
    auto fast = fast_world({"timer.duration=\"60s\"", "timer.time_scale=20"});
    CHECK(fast->geom->neck_width >= slow->geom->neck_width);
}

TEST(world_small_neck_adds_a_note) {
    auto w = fast_world({"timer.duration=\"3s\"", "timer.grains_per_second=60", "timer.min_grains=100",
                         "hourglass.neck_width=30", "hourglass.allow_clogging=true"});
    bool found = false;
    for (const auto& n : w->notes)
        if (n.find("neck may be too small") != std::string::npos) found = true;
    CHECK(found);
    CHECK(w->describe().find("note") != std::string::npos);
}

TEST(world_particle_mode) {
    auto w = fast_world({"mode=\"particles\"", "particles.count=200"});
    CHECK_EQ(w->mode, std::string("particles"));
    CHECK(w->gov == nullptr);
    CHECK_EQ(w->sim->n, 200);
    CHECK_NEAR(w->total_seconds, 0.0, 0.0);
    const std::string d = w->describe();
    CHECK(d.find("particles") != std::string::npos);
    CHECK(d.find("required flow") == std::string::npos);
}

TEST(world_particle_count_above_the_limit_is_reduced) {
    WarnCapture cap;
    auto w = fast_world({"mode=\"particles\"", "particles.count=5000", "performance.max_particles=120"});
    CHECK_EQ(w->sim->n, 120);
    CHECK(cap.contains("exceeds performance.max_particles"));
}

TEST(world_auto_grain_size_shrinks_with_count) {
    auto a = fast_world({"mode=\"particles\"", "particles.count=100"});
    auto b = fast_world({"mode=\"particles\"", "particles.count=380"});
    CHECK(b->radius < a->radius);
}

TEST(world_explicit_grain_size) {
    auto w = fast_world({"mode=\"particles\"", "particles.count=50", "particle.size=9"});
    CHECK_NEAR(w->radius, 9.0, 0.0);
    CHECK_NEAR(w->sim->r0, 9.0, 0.0);
    auto big = fast_world({"mode=\"particles\"", "particles.count=2000", "particle.size=14"});
    CHECK(big->sim->n < 2000);
    bool found = false;
    for (const auto& n : big->notes)
        if (n.find("fit in the upper bulb") != std::string::npos) found = true;
    CHECK(found);
}

TEST(world_no_grains_fit_is_an_error) {
    CHECK_THROWS_MSG(fast_world({"mode=\"particles\"", "particles.count=50", "particle.size=200"}),
                     ConfigError, "no grains fit");
}

TEST(world_neck_handling) {
    auto wide = fast_world({"mode=\"particles\"", "particles.count=300", "hourglass.neck_width=120"});
    CHECK_NEAR(wide->geom->neck_width, 120.0, 0.0);
    CHECK(wide->notes.empty());

    // A narrow neck that was asked for is kept; the automatic grains shrink to pass through it.
    auto narrow = fast_world({"mode=\"particles\"", "particles.count=150", "hourglass.neck_width=10"});
    CHECK_NEAR(narrow->geom->neck_width, 10.0, 0.0);
    CHECK_NEAR(narrow->radius, 10.0 / (2.8 * 2 * 1.12), 1e-9);
    bool smaller = false;
    for (const auto& n : narrow->notes)
        if (n.find("made smaller") != std::string::npos) smaller = true;
    CHECK(smaller);

    // Grains whose size was set by hand cannot shrink, so the neck is widened instead.
    auto fixed = fast_world({"mode=\"particles\"", "particles.count=100", "particle.size=8", "hourglass.neck_width=10"});
    CHECK_NEAR(fixed->geom->neck_width, 2.8 * 2 * 8 * 1.12, 1e-9);
    bool widened = false;
    for (const auto& n : fixed->notes)
        if (n.find("widened") != std::string::npos) widened = true;
    CHECK(widened);

    // With allow_clogging the grains only keep 1.6 diameters of room: a thin single-file stream.
    auto thin = fast_world({"mode=\"particles\"", "particles.count=150", "hourglass.neck_width=8",
                            "hourglass.allow_clogging=true"});
    CHECK_NEAR(thin->geom->neck_width, 8.0, 0.0);
    CHECK_NEAR(thin->radius, 8.0 / (1.6 * 2 * 1.12), 1e-9);
    for (int i = 0; i < 600; ++i) thin->sim->step(1.0 / 60);
    CHECK(thin->sim->counts().second > 0);   // sand does get through
    CHECK(thin->sim->counts().first > 0);    // slowly: most of it is still above

    // A neck too narrow for even the smallest usable grains is widened as well.
    auto tiny = fast_world({"mode=\"particles\"", "particles.count=150", "hourglass.neck_width=3"});
    CHECK(tiny->geom->neck_width > 3.0);

    auto kept = fast_world({"mode=\"particles\"", "particles.count=150", "hourglass.neck_width=10",
                            "hourglass.allow_clogging=true"});
    CHECK_NEAR(kept->geom->neck_width, 10.0, 0.0);

    WarnCapture cap;
    auto nearly = fast_world({"mode=\"particles\"", "particles.count=100", "hourglass.neck_width=600"});
    CHECK(cap.contains("nearly as wide"));
    CHECK(nearly->geom->neck_width < 600);
}

TEST(world_upside_down_start_places_sand_below) {
    auto w = fast_world({"mode=\"particles\"", "particles.count=100", "physics.tilt=180"});
    for (int i = 0; i < w->sim->n; ++i) CHECK(w->sim->py[i] < 0);
    CHECK_EQ(w->sim->counts().first, 100);
}

TEST(world_seed_override) {
    BuildOptions a, b;
    a.has_seed = b.has_seed = true;
    a.seed = 11;
    b.seed = 12;
    auto w1 = fast_world({"mode=\"particles\"", "particles.count=80"}, a);
    auto w2 = fast_world({"mode=\"particles\"", "particles.count=80"}, a);
    auto w3 = fast_world({"mode=\"particles\"", "particles.count=80"}, b);
    CHECK_EQ(w1->sim->px[10], w2->sim->px[10]);
    CHECK(w1->sim->px[10] != w3->sim->px[10]);
    // no seed at all still gives a repeatable default
    Config c = config_from_json(Json::parse(
        "{\"mode\": \"particles\", \"particles\": {\"count\": 60}, \"performance\": {\"sdf_resolution\": 5}}"));
    auto d1 = build_world(c);
    auto d2 = build_world(c);
    CHECK_EQ(d1->sim->px[3], d2->sim->px[3]);
}

TEST(world_describe_lists_the_key_facts) {
    auto w = fast_world({"timer.hours=1", "timer.minutes=2", "timer.seconds=3", "performance.max_particles=300"});
    const std::string d = w->describe();
    CHECK(d.find("01:02:03") != std::string::npos);
    CHECK(d.find("grain radius") != std::string::npos);
    CHECK(d.find("neck width") != std::string::npos);
    CHECK(d.find("required flow") != std::string::npos);
    CHECK(d.find("bulb shape") != std::string::npos);
}

TEST(world_zone_half_covers_the_neck) {
    auto w = fast_world({"mode=\"particles\"", "particles.count=100"});
    CHECK(w->sim->zone_half > w->geom->y_neck);
}

TEST(world_every_bulb_shape_builds_and_flows) {
    for (const char* shape : {"classic", "conical", "bell", "round", "parabolic"}) {
        std::string s = std::string("hourglass.bulb_shape=\"") + shape + "\"";
        auto w = fast_world({"mode=\"particles\"", "particles.count=120", s.c_str()});
        run(*w->sim, 2.0);
        CHECK(w->sim->counts().second > 0);
        CHECK(min_clearance(*w->sim) > -3.0);
    }
}
