// Hourglass outline, signed-distance collision field and grain placement.
// World units: x right, y up, glass centred on the origin, neck at y = 0.
#pragma once
#include <string>
#include <vector>

#include "common.hpp"

namespace hg {

enum class BulbShape { Classic, Conical, Bell, Round, Parabolic };
BulbShape shape_from_name(const std::string& name);  // throws ConfigError

// Fraction (0 at the neck .. 1 at full width) for t in [0,1] up the bulb.
double profile_fraction(BulbShape shape, double t, double angle_deg, double hb, double wm,
                        double wn);

struct SdfSample {
    double d, nx, ny;  // distance (positive inside the glass) and unit normal
};

class Geometry {
public:
    Geometry(double height, double width, double neck_width, double neck_length,
             BulbShape shape, double angle_deg, double sdf_resolution = 2.5, int samples = 90);

    void set_neck(double neck_width);
    double half_width(double y) const;
    double area_upper() const;

    void build_sdf();
    bool sdf_ready() const { return ready_; }
    SdfSample sample(double x, double y) const;

    // Hex-lattice centres (bottom-up) where a grain of radius rmax fits in the upper bulb.
    std::vector<Vec2> lattice_upper(double rmax, double margin = 1.02);
    int capacity(double rmax) { return static_cast<int>(lattice_upper(rmax).size()); }
    double radius_for_count(int n, double fill_fraction, double size_variation);

    // Raw SDF grid, exposed for GPU upload: three floats per cell (sdf, nx, ny).
    const std::vector<float>& field() const { return field_; }
    int field_nx() const { return nx_; }
    int field_ny() const { return ny_; }
    double field_x0() const { return fx0_; }
    double field_y0() const { return fy0_; }
    double res() const { return res_; }
    // Upper limit for the collision grid; a finer request is coarsened (tests lower it).
    void set_max_cells(double cells) { max_cells_ = cells; }

    double H = 0, wm = 0, neck_length = 0, neck_width = 0, wn = 0, hb = 0, y_neck = 0;
    BulbShape shape = BulbShape::Classic;
    double angle = 42;
    std::vector<Vec2> polygon;       // closed outline, counter-clockwise
    std::vector<double> edge_y, edge_w;  // left edge samples: y and half width (top to bottom)

private:
    void build_polygon();
    double res_;
    double max_cells_ = 16e6;
    int samples_;
    bool ready_ = false;
    std::vector<float> field_;
    int nx_ = 0, ny_ = 0;
    double fx0_ = 0, fy0_ = 0;
};

}  // namespace hg
