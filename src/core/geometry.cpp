#include "geometry.hpp"

#include <algorithm>
#include <cmath>

namespace hg {

BulbShape shape_from_name(const std::string& name) {
    if (name == "classic") return BulbShape::Classic;
    if (name == "conical") return BulbShape::Conical;
    if (name == "bell") return BulbShape::Bell;
    if (name == "round") return BulbShape::Round;
    if (name == "parabolic") return BulbShape::Parabolic;
    throw ConfigError("unknown bulb shape '" + name + "'");
}

double profile_fraction(BulbShape shape, double t, double angle_deg, double hb, double wm,
                        double wn) {
    t = clampd(t, 0.0, 1.0);
    switch (shape) {
        case BulbShape::Classic: return t * t * (3.0 - 2.0 * t);
        case BulbShape::Parabolic: return t * t;
        case BulbShape::Bell: return 1.0 - std::sqrt(std::max(0.0, 1.0 - t * t));
        case BulbShape::Round: return std::sqrt(std::max(0.0, 1.0 - (1.0 - t) * (1.0 - t)));
        case BulbShape::Conical: {
            double y_full = (wm - wn) / std::tan(angle_deg * kPi / 180.0);
            return std::min(1.0, t * hb / std::max(y_full, 1e-6));
        }
    }
    return 0.0;  // unreachable
}

Geometry::Geometry(double height, double width, double neck_w, double neck_len, BulbShape s,
                   double angle_deg, double sdf_resolution, int samples)
    : H(height), wm(width / 2.0), neck_length(neck_len), shape(s), angle(angle_deg),
      res_(sdf_resolution), samples_(samples) {
    set_neck(neck_w);
}

void Geometry::set_neck(double neck_w) {
    neck_width = std::min(neck_w, wm * 2 * 0.9);
    wn = neck_width / 2.0;
    hb = (H - neck_length) / 2.0;
    y_neck = neck_length / 2.0;
    build_polygon();
    ready_ = false;
}

double Geometry::half_width(double y) const {
    double a = std::fabs(y);
    if (a <= y_neck) return wn;
    double f = profile_fraction(shape, (a - y_neck) / hb, angle, hb, wm, wn);
    return wn + (wm - wn) * f;
}

void Geometry::build_polygon() {
    const int n = samples_;
    std::vector<double> ys_up(n), w_up(n);
    for (int i = 0; i < n; ++i) {
        double t = std::pow(static_cast<double>(i) / (n - 1), 1.6);
        ys_up[i] = y_neck + t * hb;
        w_up[i] = half_width(ys_up[i]);
    }
    // left side top -> neck -> bottom
    edge_y.clear();
    edge_w.clear();
    for (int i = n - 1; i >= 0; --i) {
        edge_y.push_back(ys_up[i]);
        edge_w.push_back(w_up[i]);
    }
    for (int i = 0; i < n; ++i) {
        edge_y.push_back(-ys_up[i]);
        edge_w.push_back(w_up[i]);
    }
    polygon.clear();
    for (size_t i = 0; i < edge_y.size(); ++i) polygon.push_back({-edge_w[i], edge_y[i]});
    for (size_t i = edge_y.size(); i-- > 0;) polygon.push_back({edge_w[i], edge_y[i]});
}

double Geometry::area_upper() const {
    const int n = 400;
    double area = 0, prev_y = y_neck, prev_v = 2 * half_width(y_neck);
    for (int i = 1; i < n; ++i) {
        double y = y_neck + (H / 2 - y_neck) * i / (n - 1);
        double v = 2 * half_width(y);
        area += 0.5 * (prev_v + v) * (y - prev_y);
        prev_y = y;
        prev_v = v;
    }
    return area;
}

void Geometry::build_sdf() {
    const double pad = 40.0;
    fx0_ = -wm - pad;
    fy0_ = -H / 2 - pad;
    const double x1 = wm + pad, y1 = H / 2 + pad;
    // A huge glass with a tiny cell size would need gigabytes; coarsen the grid instead.
    const double cells = ((x1 - fx0_) / res_ + 2) * ((y1 - fy0_) / res_ + 2);
    if (cells > max_cells_) {
        res_ *= std::sqrt(cells / max_cells_) * 1.01;
        warn("the collision grid would be too large; sdf_resolution raised to " + fmt_num(res_));
    }
    nx_ = static_cast<int>(std::ceil((x1 - fx0_) / res_)) + 1;
    ny_ = static_cast<int>(std::ceil((y1 - fy0_) / res_)) + 1;

    const size_t m = polygon.size();
    std::vector<float> sdf(static_cast<size_t>(nx_) * ny_);
    for (int iy = 0; iy < ny_; ++iy) {
        const float qy = static_cast<float>(fy0_ + iy * res_);
        for (int ix = 0; ix < nx_; ++ix) {
            const float qx = static_cast<float>(fx0_ + ix * res_);
            float best = 1e30f;
            bool inside = false;
            for (size_t k = 0; k < m; ++k) {
                const Vec2& A = polygon[k];
                const Vec2& B = polygon[(k + 1) % m];
                const float ax = static_cast<float>(A.x), ay = static_cast<float>(A.y);
                const float abx = static_cast<float>(B.x) - ax, aby = static_cast<float>(B.y) - ay;
                const float ab2 = std::max(abx * abx + aby * aby, 1e-9f);
                const float apx = qx - ax, apy = qy - ay;
                const float t = std::min(std::max((apx * abx + apy * aby) / ab2, 0.0f), 1.0f);
                const float dx = apx - t * abx, dy = apy - t * aby;
                best = std::min(best, dx * dx + dy * dy);
                // even-odd ray cast towards +x
                if ((ay > qy) != (static_cast<float>(B.y) > qy)) {
                    const float xint = ax + (qy - ay) * abx / (aby == 0.0f ? 1e-9f : aby);
                    if (qx < xint) inside = !inside;
                }
            }
            const float d = std::sqrt(best);
            sdf[static_cast<size_t>(iy) * nx_ + ix] = inside ? d : -d;
        }
    }
    // central differences (one-sided at the border) like numpy.gradient
    field_.assign(static_cast<size_t>(nx_) * ny_ * 3, 0.0f);
    auto S = [&](int ix, int iy) { return sdf[static_cast<size_t>(iy) * nx_ + ix]; };
    for (int iy = 0; iy < ny_; ++iy) {
        for (int ix = 0; ix < nx_; ++ix) {
            float gx, gy;
            if (ix == 0) gx = (S(1, iy) - S(0, iy)) / static_cast<float>(res_);
            else if (ix == nx_ - 1) gx = (S(ix, iy) - S(ix - 1, iy)) / static_cast<float>(res_);
            else gx = (S(ix + 1, iy) - S(ix - 1, iy)) / static_cast<float>(2 * res_);
            if (iy == 0) gy = (S(ix, 1) - S(ix, 0)) / static_cast<float>(res_);
            else if (iy == ny_ - 1) gy = (S(ix, iy) - S(ix, iy - 1)) / static_cast<float>(res_);
            else gy = (S(ix, iy + 1) - S(ix, iy - 1)) / static_cast<float>(2 * res_);
            const float norm = std::max(std::sqrt(gx * gx + gy * gy), 1e-6f);
            float* f = &field_[(static_cast<size_t>(iy) * nx_ + ix) * 3];
            f[0] = S(ix, iy);
            f[1] = gx / norm;
            f[2] = gy / norm;
        }
    }
    ready_ = true;
}

SdfSample Geometry::sample(double x, double y) const {
    double fx = (x - fx0_) / res_, fy = (y - fy0_) / res_;
    fx = clampd(fx, 0.0, nx_ - 1.001);
    fy = clampd(fy, 0.0, ny_ - 1.001);
    const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
    const double tx = fx - ix, ty = fy - iy;
    const float* f00 = &field_[(static_cast<size_t>(iy) * nx_ + ix) * 3];
    const float* f10 = f00 + 3;
    const float* f01 = f00 + static_cast<size_t>(nx_) * 3;
    const float* f11 = f01 + 3;
    double v[3];
    for (int c = 0; c < 3; ++c)
        v[c] = f00[c] * (1 - tx) * (1 - ty) + f10[c] * tx * (1 - ty) + f01[c] * (1 - tx) * ty +
               f11[c] * tx * ty;
    const double nrm = std::max(std::sqrt(v[1] * v[1] + v[2] * v[2]), 1e-6);
    return {v[0], v[1] / nrm, v[2] / nrm};
}

std::vector<Vec2> Geometry::lattice_upper(double rmax, double margin) {
    if (!ready_) build_sdf();
    const double d = 2.0 * rmax * margin;
    const double rows_h = d * std::sqrt(3.0) / 2.0;
    const double y_start = y_neck + rmax * 1.2;
    std::vector<Vec2> pts;
    int k = 0;
    for (double y = y_start; y < H / 2 - rmax; y = y_start + (++k) * rows_h) {
        const double hw = half_width(y) - rmax * margin;
        if (hw <= 0) continue;
        const double off = (k % 2) ? d / 2.0 : 0.0;
        // every row is anchored to the same global hex lattice so rows interlock
        const long i0 = static_cast<long>(std::ceil((-hw - off) / d));
        const long i1 = static_cast<long>(std::floor((hw - off) / d));
        for (long i = i0; i <= i1; ++i) {
            const double x = off + static_cast<double>(i) * d;
            if (sample(x, y).d >= rmax * margin) pts.push_back({x, y});
        }
    }
    return pts;
}

double Geometry::radius_for_count(int n, double fill_fraction, double size_variation) {
    const double target = n / std::max(fill_fraction, 0.05);
    double lo = 0.3, hi = wm * 0.5;
    for (int i = 0; i < 22; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (capacity(mid * (1 + size_variation)) >= target) lo = mid;
        else hi = mid;
    }
    return lo;
}

}  // namespace hg
