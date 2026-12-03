#include "gpu_physics.hpp"

#include <algorithm>
#include <cmath>

namespace hg {

namespace {
constexpr int kCap = 32;  // must match HG_CAP in kernels.cl
using A = KernelArg;

std::vector<float> to_float(const std::vector<double>& v, int n) {
    std::vector<float> out(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) out[static_cast<size_t>(i)] = static_cast<float>(v[static_cast<size_t>(i)]);
    return out;
}
size_t round_up(size_t n, size_t m) { return ((n + m - 1) / m) * m; }
}  // namespace

GpuPhysics::GpuPhysics(std::unique_ptr<ComputeDevice> device, const Simulation& sim)
    : dev_(std::move(device)), capacity_(sim.n) {
    const Geometry& g = sim.geom;
    const size_t bytes = static_cast<size_t>(std::max(capacity_, 1)) * sizeof(float);
    for (int* id : {&px_, &py_, &vx_, &vy_, &qx_, &qy_, &ox_, &oy_, &r_, &invm_, &size_ratio_,
                    &pvx_, &pvy_, &bx_, &by_, &fx_, &fy_})
        *id = dev_->create_buffer(bytes);
    pcell_ = dev_->create_buffer(static_cast<size_t>(std::max(capacity_, 1)) * sizeof(int));

    // grid: cell size = largest interaction range
    const double contact = 2.0 * sim.rmax;
    double cutoff = contact * (1.0 + sim.coh_range);
    if (sim.static_range > 0) cutoff = std::max(cutoff, contact * sim.static_range);
    cutoff_ = static_cast<float>(cutoff);
    gx0_ = static_cast<float>(g.field_x0());
    gy0_ = static_cast<float>(g.field_y0());
    ncx_ = static_cast<int>(std::ceil(g.field_nx() * g.res() / cutoff)) + 4;
    ncy_ = static_cast<int>(std::ceil(g.field_ny() * g.res() / cutoff)) + 4;
    const size_t ncell = static_cast<size_t>(ncx_) * static_cast<size_t>(ncy_);
    cell_count_ = dev_->create_buffer(ncell * sizeof(int));
    cell_items_ = dev_->create_buffer(ncell * kCap * sizeof(int));

    // signed distance field (constant for the lifetime of the glass)
    field_nx_ = g.field_nx();
    field_ny_ = g.field_ny();
    field_x0_ = static_cast<float>(g.field_x0());
    field_y0_ = static_cast<float>(g.field_y0());
    inv_res_ = static_cast<float>(1.0 / g.res());
    field_ = dev_->create_buffer(g.field().size() * sizeof(float));
    dev_->write(field_, g.field().data(), g.field().size() * sizeof(float));
}

void GpuPhysics::upload(Simulation& sim) {
    n_ = sim.n;
    if (n_ > capacity_) throw std::runtime_error("grain count grew beyond the GPU buffers");
    auto put = [&](int buf, const std::vector<double>& v) {
        std::vector<float> f = to_float(v, n_);
        if (n_ > 0) dev_->write(buf, f.data(), f.size() * sizeof(float));
    };
    put(px_, sim.px); put(py_, sim.py); put(vx_, sim.vx); put(vy_, sim.vy);
    put(qx_, sim.px); put(qy_, sim.py);
    put(r_, sim.r); put(invm_, sim.invm); put(size_ratio_, sim.size_ratio);
    uploaded_revision_ = sim.revision;
}

void GpuPhysics::step(Simulation& sim, double dt) {
    if (sim.n == 0) return;
    if (sim.revision != uploaded_revision_ || sim.n != n_) upload(sim);
    const double h = dt / sim.substeps;
    for (int s = 0; s < sim.substeps; ++s) {
        substep(sim, h);
        sim.time += h;
    }
    std::vector<float> a(static_cast<size_t>(n_));
    auto get = [&](int buf, std::vector<double>& dst) {
        dev_->read(buf, a.data(), a.size() * sizeof(float));
        for (int i = 0; i < n_; ++i) dst[static_cast<size_t>(i)] = a[static_cast<size_t>(i)];
    };
    get(px_, sim.px); get(py_, sim.py); get(vx_, sim.vx); get(vy_, sim.vy);
    sim.last_pairs = 0;
}

void GpuPhysics::substep(Simulation& sim, double h) {
    const int n = n_;
    const size_t gsz = round_up(static_cast<size_t>(n), 64);
    const size_t ncell = static_cast<size_t>(ncx_) * static_cast<size_t>(ncy_);
    const Vec2 g = sim.gravity_vector();
    const double vmax = std::min(sim.max_speed, 0.9 * sim.rmin / h);
    const double contact = 2.0 * sim.rmax;
    const double mu_g = sim.friction * (1.0 + 2.0 * sim.moisture);
    const double mu_w = sim.wall_friction * (1.0 + 2.0 * sim.moisture);
    const double thr = 0.06 * sim.gravity * 0.02 + 8.0;
    const bool pair_forces = sim.moisture > 0 || sim.static_elec > 0;
    const bool bounce = sim.restitution > 0;
    const float inv_cell = 1.0f / cutoff_;
    ++frame_;

    dev_->launch("k_integrate", gsz,
                 {A::buf(px_), A::buf(py_), A::buf(vx_), A::buf(vy_), A::buf(qx_), A::buf(qy_),
                  A::buf(size_ratio_), A::of(n), A::of(h), A::of(g.x), A::of(g.y),
                  A::of(sim.drag_quad), A::of(sim.viscosity), A::of(sim.choke),
                  A::of(sim.zone_half), A::of(sim.kick * G0 * h), A::of(frame_), A::of(vmax)});

    dev_->launch("k_clear_grid", round_up(ncell, 64), {A::buf(cell_count_), A::of(static_cast<int>(ncell))});
    dev_->launch("k_bin", gsz,
                 {A::buf(px_), A::buf(py_), A::buf(pcell_), A::buf(cell_count_),
                  A::buf(cell_items_), A::of(n), A::of(ncx_), A::of(ncy_), A::of(gx0_),
                  A::of(gy0_), A::of(inv_cell)});

    if (pair_forces) {
        dev_->launch("k_pair_force", gsz,
                     {A::buf(px_), A::buf(py_), A::buf(vx_), A::buf(vy_), A::buf(r_),
                      A::buf(pcell_), A::buf(cell_count_), A::buf(cell_items_), A::buf(fx_),
                      A::buf(fy_), A::of(n), A::of(ncx_), A::of(cutoff_), A::of(sim.moisture),
                      A::of(sim.coh_range), A::of(sim.static_elec),
                      A::of(contact * sim.static_range), A::of(contact), A::of(G0)});
        dev_->launch("k_apply_force", gsz,
                     {A::buf(px_), A::buf(py_), A::buf(vx_), A::buf(vy_), A::buf(r_),
                      A::buf(fx_), A::buf(fy_), A::buf(field_), A::of(n), A::of(field_nx_),
                      A::of(field_ny_), A::of(field_x0_), A::of(field_y0_), A::of(inv_res_),
                      A::of(h), A::of(sim.static_elec), A::of(contact), A::of(G0)});
    }
    if (bounce) {
        dev_->launch("k_pre_bounce", gsz,
                     {A::buf(px_), A::buf(py_), A::buf(vx_), A::buf(vy_), A::buf(r_),
                      A::buf(pcell_), A::buf(cell_count_), A::buf(cell_items_), A::buf(pvx_),
                      A::buf(pvy_), A::buf(bx_), A::buf(by_), A::of(n), A::of(ncx_),
                      A::of(sim.restitution), A::of(thr)});
    }
    for (int it = 0; it < sim.iterations; ++it) {
        dev_->launch("k_contacts", gsz,
                     {A::buf(px_), A::buf(py_), A::buf(qx_), A::buf(qy_), A::buf(ox_),
                      A::buf(oy_), A::buf(r_), A::buf(invm_), A::buf(pcell_),
                      A::buf(cell_count_), A::buf(cell_items_), A::of(n), A::of(ncx_),
                      A::of(mu_g), A::of(1.3)});
        dev_->launch("k_walls", gsz,
                     {A::buf(px_), A::buf(py_), A::buf(ox_), A::buf(oy_), A::buf(qx_),
                      A::buf(qy_), A::buf(r_), A::buf(field_), A::of(n), A::of(field_nx_),
                      A::of(field_ny_), A::of(field_x0_), A::of(field_y0_), A::of(inv_res_),
                      A::of(mu_w)});
    }
    dev_->launch("k_safety", gsz,
                 {A::buf(px_), A::buf(py_), A::buf(r_), A::buf(field_), A::of(n),
                  A::of(field_nx_), A::of(field_ny_), A::of(field_x0_), A::of(field_y0_),
                  A::of(inv_res_)});
    if (sim.choke > 0) {
        dev_->launch("k_throat", gsz,
                     {A::buf(px_), A::buf(py_), A::buf(qx_), A::buf(qy_), A::buf(r_),
                      A::buf(field_), A::of(n), A::of(field_nx_), A::of(field_ny_),
                      A::of(field_x0_), A::of(field_y0_), A::of(inv_res_), A::of(sim.zone_half),
                      A::of(1.0 / (1.0 + sim.choke * h))});
    }
    dev_->launch("k_finalize", gsz,
                 {A::buf(px_), A::buf(py_), A::buf(qx_), A::buf(qy_), A::buf(vx_), A::buf(vy_),
                  A::buf(pvx_), A::buf(pvy_), A::buf(bx_), A::buf(by_), A::buf(r_),
                  A::buf(field_), A::of(n), A::of(field_nx_), A::of(field_ny_),
                  A::of(field_x0_), A::of(field_y0_), A::of(inv_res_), A::of(h),
                  A::of(bounce ? sim.restitution : 0.0), A::of(thr)});
}

}  // namespace hg
