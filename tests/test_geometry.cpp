#include <algorithm>
#include <cmath>

#include "../src/core/geometry.hpp"
#include "test_framework.hpp"

using namespace hg;

namespace {
Geometry make(BulbShape s = BulbShape::Classic, double neck = 40, double angle = 42, double res = 4) {
    return Geometry(1000, 520, neck, 14, s, angle, res);
}
const BulbShape kShapes[] = {BulbShape::Classic, BulbShape::Conical, BulbShape::Bell, BulbShape::Round,
                             BulbShape::Parabolic};
}  // namespace

TEST(geometry_shape_names) {
    CHECK(shape_from_name("classic") == BulbShape::Classic);
    CHECK(shape_from_name("conical") == BulbShape::Conical);
    CHECK(shape_from_name("bell") == BulbShape::Bell);
    CHECK(shape_from_name("round") == BulbShape::Round);
    CHECK(shape_from_name("parabolic") == BulbShape::Parabolic);
    CHECK_THROWS_MSG(shape_from_name("cube"), ConfigError, "unknown bulb shape");
}

TEST(geometry_profile_fraction_endpoints_and_monotonic) {
    for (BulbShape s : kShapes) {
        CHECK_NEAR(profile_fraction(s, 0.0, 42, 493, 260, 20), 0.0, 1e-9);
        CHECK_NEAR(profile_fraction(s, -1.0, 42, 493, 260, 20), 0.0, 1e-9);  // clamped
        if (s != BulbShape::Conical) CHECK_NEAR(profile_fraction(s, 1.0, 42, 493, 260, 20), 1.0, 1e-9);
        CHECK_NEAR(profile_fraction(s, 1.0, 42, 493, 260, 20), profile_fraction(s, 5.0, 42, 493, 260, 20), 1e-12);
        double prev = -1;
        for (int i = 0; i <= 50; ++i) {
            const double f = profile_fraction(s, i / 50.0, 42, 493, 260, 20);
            CHECK(f >= prev - 1e-12);
            CHECK(f >= 0 && f <= 1 + 1e-12);
            prev = f;
        }
    }
}

TEST(geometry_conical_angle_controls_the_slope) {
    // a steeper wall (small angle from vertical) reaches full width sooner than a flat one
    const double steep = profile_fraction(BulbShape::Conical, 0.2, 20, 493, 260, 20);
    const double flat = profile_fraction(BulbShape::Conical, 0.2, 70, 493, 260, 20);
    CHECK(flat > steep);
    CHECK_NEAR(profile_fraction(BulbShape::Conical, 1.0, 85, 493, 260, 20), 1.0, 1e-9);
}

TEST(geometry_basic_dimensions) {
    Geometry g = make();
    CHECK_NEAR(g.H, 1000.0, 0.0);
    CHECK_NEAR(g.wm, 260.0, 0.0);
    CHECK_NEAR(g.neck_width, 40.0, 0.0);
    CHECK_NEAR(g.wn, 20.0, 0.0);
    CHECK_NEAR(g.hb, 493.0, 0.0);
    CHECK_NEAR(g.y_neck, 7.0, 0.0);
    CHECK_NEAR(g.res(), 4.0, 0.0);
}

TEST(geometry_half_width_profile) {
    for (BulbShape s : kShapes) {
        Geometry g = make(s);
        CHECK_NEAR(g.half_width(0), g.wn, 1e-9);
        CHECK_NEAR(g.half_width(g.y_neck), g.wn, 1e-9);
        CHECK_NEAR(g.half_width(300), g.half_width(-300), 1e-12);  // symmetric
        CHECK(g.half_width(400) >= g.half_width(100));
        CHECK(g.half_width(g.H / 2) <= g.wm + 1e-9);
        if (s != BulbShape::Conical) CHECK_NEAR(g.half_width(g.H / 2), g.wm, 1e-6);
    }
}

TEST(geometry_set_neck_clamps_and_rebuilds) {
    Geometry g = make();
    g.build_sdf();
    CHECK(g.sdf_ready());
    g.set_neck(100);
    CHECK(!g.sdf_ready());  // outline changed, the field must be rebuilt
    CHECK_NEAR(g.neck_width, 100.0, 0.0);
    g.set_neck(5000);
    CHECK_NEAR(g.neck_width, 520 * 0.9, 1e-9);
    CHECK_NEAR(g.wn, 520 * 0.9 / 2, 1e-9);
}

TEST(geometry_polygon_is_closed_symmetric_and_matches_edges) {
    Geometry g = make();
    REQUIRE(g.polygon.size() == 4 * 90);
    CHECK_EQ(g.edge_y.size(), g.edge_w.size());
    CHECK_EQ(g.edge_y.size(), static_cast<size_t>(180));
    CHECK_NEAR(g.edge_y.front(), g.H / 2, 1e-9);  // left edge runs top to bottom
    CHECK_NEAR(g.edge_y.back(), -g.H / 2, 1e-9);
    double minx = 1e9, maxx = -1e9;
    for (const auto& p : g.polygon) {
        minx = std::min(minx, p.x);
        maxx = std::max(maxx, p.x);
    }
    CHECK_NEAR(minx, -g.wm, 1e-6);
    CHECK_NEAR(maxx, g.wm, 1e-6);
}

TEST(geometry_area_grows_with_width) {
    Geometry narrow(1000, 300, 40, 14, BulbShape::Classic, 42, 4);
    Geometry wide(1000, 520, 40, 14, BulbShape::Classic, 42, 4);
    CHECK(wide.area_upper() > narrow.area_upper());
    CHECK(narrow.area_upper() > 0);
    // a cylinder of 520 x 493 would be 256k; the classic bulb is clearly smaller
    CHECK(wide.area_upper() < 520.0 * 493);
}

TEST(geometry_sdf_inside_outside_and_normals) {
    for (BulbShape s : kShapes) {
        Geometry g = make(s);
        g.build_sdf();
        REQUIRE(g.sdf_ready());
        CHECK(g.sample(0, 0).d > 0);                       // neck centre is inside
        CHECK(g.sample(0, 300).d > 40);                    // well inside the bulb
        CHECK(g.sample(g.wm + 30, 300).d < 0);             // outside to the right
        CHECK(g.sample(0, g.H / 2 + 20).d < 0);            // above the top
        const double hw = g.half_width(300);
        const SdfSample near_wall = g.sample(hw - 3, 300);
        CHECK(near_wall.d > 0 && near_wall.d < 6);
        CHECK_NEAR(std::sqrt(near_wall.nx * near_wall.nx + near_wall.ny * near_wall.ny), 1.0, 1e-6);
        CHECK(near_wall.nx < 0);                           // right wall: inward normal points left
        const SdfSample left = g.sample(-(hw - 3), 300);
        CHECK(left.nx > 0);
        // distance is true distance: 10 units from the right wall at the widest point
        if (s != BulbShape::Conical) {
            const SdfSample top = g.sample(0, g.H / 2 - 10);
            CHECK_NEAR(top.d, 10.0, 3.0);
        }
    }
}

TEST(geometry_sdf_field_layout_for_gpu_upload) {
    Geometry g = make();
    g.build_sdf();
    CHECK_EQ(g.field().size(), static_cast<size_t>(g.field_nx()) * g.field_ny() * 3);
    CHECK(g.field_x0() < -g.wm);
    CHECK(g.field_y0() < -g.H / 2);
    // field value at the first inside cell agrees with sample()
    const int ix = static_cast<int>((0 - g.field_x0()) / g.res());
    const int iy = static_cast<int>((300 - g.field_y0()) / g.res());
    const float v = g.field()[(static_cast<size_t>(iy) * g.field_nx() + ix) * 3];
    const double wx = g.field_x0() + ix * g.res(), wy = g.field_y0() + iy * g.res();
    CHECK_NEAR(v, g.sample(wx, wy).d, 1e-3);
}

TEST(geometry_sample_clamps_far_outside_positions) {
    Geometry g = make();
    g.build_sdf();
    const SdfSample far = g.sample(1e6, -1e6);
    CHECK(far.d < 0);
    CHECK(std::isfinite(far.nx) && std::isfinite(far.ny));
}

TEST(geometry_lattice_points_fit_and_do_not_overlap) {
    Geometry g = make();
    const double rmax = 6.0, margin = 1.02;
    std::vector<Vec2> pts = g.lattice_upper(rmax, margin);  // builds the field on demand
    CHECK(g.sdf_ready());
    REQUIRE(pts.size() > 500);
    double prev_y = -1e9;
    for (const auto& p : pts) {
        CHECK(p.y > g.y_neck);
        CHECK(g.sample(p.x, p.y).d >= rmax * margin - 1e-9);
        CHECK(p.y >= prev_y - 1e-9);  // bottom-up order
        prev_y = p.y;
    }
    // no two lattice points closer than one grain diameter (sample a subset for speed)
    double min_d2 = 1e30;
    for (size_t i = 0; i < pts.size(); i += 7)
        for (size_t j = i + 1; j < pts.size() && j < i + 400; ++j) {
            const double dx = pts[i].x - pts[j].x, dy = pts[i].y - pts[j].y;
            min_d2 = std::min(min_d2, dx * dx + dy * dy);
        }
    CHECK(std::sqrt(min_d2) >= 2 * rmax * 0.99);
}

TEST(geometry_capacity_falls_with_grain_size) {
    Geometry g = make();
    const int a = g.capacity(5), b = g.capacity(8), c = g.capacity(14);
    CHECK(a > b);
    CHECK(b > c);
    CHECK_EQ(g.capacity(500), 0);  // grain larger than the bulb
}

TEST(geometry_radius_for_count) {
    Geometry g = make();
    const double r200 = g.radius_for_count(200, 0.85, 0.12);
    const double r800 = g.radius_for_count(800, 0.85, 0.12);
    CHECK(r800 < r200);
    CHECK(r200 > 0.3);
    // the chosen radius really can hold n / fill_fraction grains
    CHECK(g.capacity(r800 * 1.12) >= static_cast<int>(800 / 0.85));
    // filling the bulb completely allows larger grains than filling it half way
    CHECK(g.radius_for_count(400, 1.0, 0.12) > g.radius_for_count(400, 0.5, 0.12));
    // fill fractions below 5 percent are treated as 5 percent
    CHECK_NEAR(g.radius_for_count(40, 0.0, 0.1), g.radius_for_count(40, 0.05, 0.1), 1e-12);
}

TEST(geometry_lattice_skips_rows_that_are_too_narrow) {
    // a very narrow glass leaves no room for large grains in the upper rows
    Geometry g(1000, 60, 20, 14, BulbShape::Classic, 42, 4);
    CHECK(g.lattice_upper(40).empty());
    CHECK(!g.lattice_upper(2).empty());
}

TEST(geometry_sample_with_nan_position_stays_in_bounds) {
    Geometry g(1000, 520, 100, 14, BulbShape::Classic, 42, 5.0);
    g.build_sdf();
    const SdfSample s = g.sample(std::nan(""), std::nan(""));
    CHECK(std::isfinite(s.d));
}

TEST(geometry_huge_glass_with_tiny_cells_gets_a_bounded_grid) {
    Geometry g(1000, 520, 100, 14, BulbShape::Classic, 42, 2.0);
    g.set_max_cells(20000);  // the real limit is 16 million; a small one keeps the test fast
    g.build_sdf();
    CHECK(static_cast<double>(g.field_nx()) * g.field_ny() <= 20000 * 1.1);
    CHECK(g.res() > 2.0);
}
