#include <set>

#include "../src/core/common.hpp"
#include "../src/core/rng.hpp"
#include "test_framework.hpp"

using namespace hg;

TEST(common_clamp_and_format) {
    CHECK_NEAR(clampd(5, 0, 3), 3.0, 0.0);
    CHECK_NEAR(clampd(-5, 0, 3), 0.0, 0.0);
    CHECK_NEAR(clampd(1.5, 0, 3), 1.5, 0.0);
    CHECK_EQ(fmt_num(1.0), std::string("1"));
    CHECK_EQ(fmt_num(0.125), std::string("0.125"));
    CHECK_EQ(fmt_num(1e-3), std::string("0.001"));
}

TEST(common_warn_goes_to_sink_and_stderr_default) {
    {
        hg_test::WarnCapture cap;
        warn("first");
        warn("second");
        CHECK_EQ(cap.messages.size(), static_cast<size_t>(2));
        CHECK(cap.contains("sec"));
        CHECK(!cap.contains("third"));
    }
    // default sink writes to stderr; just make sure it does not throw
    warn("this line goes to stderr during the tests");
}

TEST(common_vec2_defaults_to_zero) {
    Vec2 v;
    CHECK_NEAR(v.x, 0.0, 0.0);
    CHECK_NEAR(v.y, 0.0, 0.0);
    CHECK_NEAR(kPi, 3.14159265358979, 1e-12);
}

TEST(rng_is_deterministic_per_seed) {
    Rng a(42), b(42), c(43);
    bool differs = false;
    for (int i = 0; i < 100; ++i) {
        const uint64_t x = a.next(), y = b.next(), z = c.next();
        CHECK_EQ(x, y);
        if (x != z) differs = true;
    }
    CHECK(differs);
    Rng d;  // default seed works too
    CHECK(d.next() != d.next());
}

TEST(rng_uniform_ranges_and_mean) {
    Rng r(1);
    double sum = 0;
    const int n = 20000;
    for (int i = 0; i < n; ++i) {
        const double u = r.uniform();
        CHECK(u >= 0.0 && u < 1.0);
        sum += u;
        const double v = r.uniform(-3, 5);
        CHECK(v >= -3.0 && v < 5.0);
    }
    CHECK_NEAR(sum / n, 0.5, 0.02);
}

TEST(rng_normal_has_unit_variance) {
    Rng r(7);
    double s = 0, s2 = 0;
    const int n = 40000;
    for (int i = 0; i < n; ++i) {
        const double x = r.normal();
        s += x;
        s2 += x * x;
    }
    CHECK_NEAR(s / n, 0.0, 0.03);
    CHECK_NEAR(s2 / n, 1.0, 0.05);
}

TEST(rng_normal_survives_a_zero_uniform) {
    // Force the u1 < 1e-300 guard by scanning seeds for a tiny first draw is impractical, so make
    // sure the guard path is at least harmless for many draws.
    Rng r(123456);
    std::set<long> seen;
    for (int i = 0; i < 1000; ++i) {
        const double x = r.normal();
        CHECK(std::isfinite(x));
        seen.insert(static_cast<long>(x * 1000));
    }
    CHECK(seen.size() > 100);
}

TEST(common_clamp_maps_nan_to_the_lower_bound) {
    CHECK_EQ(clampd(std::nan(""), 0.0, 5.0), 0.0);  // a NaN must never become an array index
    CHECK_EQ(clampd(-1.0, 0.0, 5.0), 0.0);
    CHECK_EQ(clampd(9.0, 0.0, 5.0), 5.0);
    CHECK_EQ(clampd(2.5, 0.0, 5.0), 2.5);
}
