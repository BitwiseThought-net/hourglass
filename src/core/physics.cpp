#include "physics.hpp"

#include <algorithm>
#include <cmath>
#include <exception>

namespace hg {

Simulation::Simulation(Geometry& g, const Config& cfg, int count, double radius, const Rng& rng_in)
    : geom(g), rng(rng_in), n(count), r0(radius) {
    const ParticleCfg& p = cfg.particle;
    const PhysicsCfg& ph = cfg.physics;
    friction = p.friction;
    restitution = p.restitution;
    max_speed = p.max_speed;
    initial_speed = p.initial_speed;
    size_variation = p.size_variation;
    gravity = ph.gravity * G0;
    tilt = -ph.tilt * kPi / 180.0;
    viscosity = ph.viscosity;
    drag_quad = DRAG_QUAD0 * ph.air_resistance * ph.air_pressure;
    wall_friction = ph.bulb_friction;
    moisture = ph.moisture;
    static_elec = ph.static_electricity;
    vib_amp = ph.vibration.amplitude * G0;
    vib_freq = ph.vibration.frequency;
    const std::string& ax = ph.vibration.axis;
    vib_axis = ax == "horizontal" ? VibAxis::Horizontal
               : ax == "vertical" ? VibAxis::Vertical
               : ax == "both"     ? VibAxis::Both
                                  : VibAxis::Random;
    substeps = cfg.performance.substeps;
    iterations = cfg.performance.iterations;

    r.resize(n);
    for (int i = 0; i < n; ++i) r[i] = radius * (1.0 + size_variation * rng.uniform(-1, 1));
    rmax = n ? *std::max_element(r.begin(), r.end()) : radius;
    rmin = n ? *std::min_element(r.begin(), r.end()) : radius;
    mass.resize(n);
    invm.resize(n);
    size_ratio.resize(n);
    for (int i = 0; i < n; ++i) {
        mass[i] = (r[i] / radius) * (r[i] / radius);
        invm[i] = 1.0 / mass[i];
        size_ratio[i] = radius / r[i];
    }
    px.assign(n, 0); py.assign(n, 0); vx.assign(n, 0); vy.assign(n, 0);
    prevx.assign(n, 0); prevy.assign(n, 0);
    zone_half = geom.y_neck + 2.5 * 2 * radius;
    coh_range = moisture > 0 ? 0.30 : 0.0;
    static_range = static_elec > 0 ? 3.0 : 0.0;
}

void Simulation::set_backend(std::shared_ptr<PhysicsBackend> b) {
    backend_ = std::move(b);
    ++revision;
}

void Simulation::place(double up_sign) {
    std::vector<Vec2> pts = geom.lattice_upper(rmax);
    int m = std::min(n, static_cast<int>(pts.size()));
    if (m < n) {
        n = m;
        r.resize(n); mass.resize(n); invm.resize(n); size_ratio.resize(n);
    }
    px.assign(n, 0); py.assign(n, 0); vx.assign(n, 0); vy.assign(n, 0);
    for (int i = 0; i < n; ++i) {
        px[i] = pts[i].x + rng.uniform(-0.04, 0.04) * rmax;
        py[i] = pts[i].y;
    }
    for (int i = 0; i < n; ++i) py[i] = (py[i] + rng.uniform(-0.02, 0.02) * rmax) * up_sign;
    prevx = px;
    prevy = py;
    if (initial_speed > 0) {
        for (int i = 0; i < n; ++i) {
            double a = rng.uniform(0, 2 * kPi);
            vx[i] = std::cos(a) * initial_speed;
            vy[i] = std::sin(a) * initial_speed;
        }
    }
    ++revision;
}

Vec2 Simulation::gravity_vector() {
    double ax = -gravity * std::sin(tilt);
    double ay = -gravity * std::cos(tilt);
    if (vib_amp > 0) {
        const double ph = 2 * kPi * vib_freq * time;
        const double s = std::sin(ph);
        switch (vib_axis) {
            case VibAxis::Horizontal: ax += vib_amp * s; break;
            case VibAxis::Vertical: ay += vib_amp * s; break;
            case VibAxis::Both:
                ax += vib_amp * s * 0.7071;
                ay += vib_amp * std::sin(ph + 1.3) * 0.7071;
                break;
            case VibAxis::Random:
                ax += vib_amp * rng.uniform(-1, 1);
                ay += vib_amp * rng.uniform(-1, 1);
                break;
        }
    }
    return {ax, ay};
}

double Simulation::upstream_sign() const { return std::cos(tilt) >= 0 ? 1.0 : -1.0; }

std::pair<int, int> Simulation::counts() const {
    const double up = upstream_sign();
    int above = 0;
    for (int i = 0; i < n; ++i)
        if (py[i] * up > 0) ++above;
    return {above, n - above};
}

void Simulation::step(double dt) {
    if (backend_) {
        const double t0 = time;
        try {
            backend_->step(*this, dt);
            return;
        } catch (const std::exception& e) {
            // Host arrays still hold the last good state, so just carry on with the CPU.
            warn(std::string("GPU physics failed (") + e.what() + "); continuing on the CPU");
            time = t0;
            backend_.reset();
            ++revision;
        }
    }
    const double h = dt / substeps;
    for (int s = 0; s < substeps; ++s) {
        substep(h);
        time += h;
    }
}

// ------------------------------------------------------------ neighbour search
void Simulation::build_pairs(double cutoff) {
    pi_.clear();
    pj_.clear();
    if (n == 0) return;
    double minx = px[0], miny = py[0];
    for (int i = 1; i < n; ++i) {
        minx = std::min(minx, px[i]);
        miny = std::min(miny, py[i]);
    }
    std::vector<int> cx(n), cy(n);
    int maxx = 0, maxy = 0;
    for (int i = 0; i < n; ++i) {
        cx[i] = static_cast<int>(std::floor((px[i] - minx) / cutoff)) + 1;
        cy[i] = static_cast<int>(std::floor((py[i] - miny) / cutoff)) + 1;
        maxx = std::max(maxx, cx[i]);
        maxy = std::max(maxy, cy[i]);
    }
    const int W = maxx + 3, Hh = maxy + 3;
    std::vector<int> start(static_cast<size_t>(W) * Hh + 1, 0), order(n);
    for (int i = 0; i < n; ++i) ++start[static_cast<size_t>(cy[i]) * W + cx[i] + 1];
    for (size_t k = 1; k < start.size(); ++k) start[k] += start[k - 1];
    std::vector<int> fill(start.begin(), start.end() - 1);
    for (int i = 0; i < n; ++i) order[fill[static_cast<size_t>(cy[i]) * W + cx[i]]++] = i;

    const double c2 = cutoff * cutoff;
    static const int stencil[5][2] = {{0, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
    for (int i = 0; i < n; ++i) {
        for (const auto& st : stencil) {
            const size_t cell = static_cast<size_t>(cy[i] + st[1]) * W + (cx[i] + st[0]);
            for (int k = start[cell]; k < start[cell + 1]; ++k) {
                const int j = order[k];
                if (st[0] == 0 && st[1] == 0 && j <= i) continue;
                const double dx = px[i] - px[j], dy = py[i] - py[j];
                if (dx * dx + dy * dy < c2) {
                    pi_.push_back(i);
                    pj_.push_back(j);
                }
            }
        }
    }
}

// ------------------------------------------------------------------ sub-step
void Simulation::substep(double h) {
    if (n == 0) return;
    const Vec2 g = gravity_vector();

    for (int i = 0; i < n; ++i) {
        double ax = g.x, ay = g.y;
        if (drag_quad > 0) {
            const double speed = std::sqrt(vx[i] * vx[i] + vy[i] * vy[i]);
            ax -= drag_quad * speed * vx[i] * size_ratio[i];
            ay -= drag_quad * speed * vy[i] * size_ratio[i];
        }
        vx[i] += ax * h;
        vy[i] += ay * h;

        double damp = 0;
        bool has_damp = false;
        if (viscosity > 0) {
            damp = viscosity * size_ratio[i];
            has_damp = true;
        }
        if (choke > 0) {
            if (std::fabs(py[i]) < zone_half) damp += choke;
            has_damp = true;
        }
        if (has_damp) {
            const double f = 1.0 / (1.0 + damp * h);  // implicit => unconditionally stable
            vx[i] *= f;
            vy[i] *= f;
        }
    }
    if (kick > 0) {
        const double kk = kick * G0 * h;
        for (int i = 0; i < n; ++i) {
            if (std::fabs(py[i]) < zone_half) {
                vx[i] += rng.normal() * kk;
                vy[i] += rng.normal() * kk;
            }
        }
    }

    // speed limit (also prevents tunnelling)
    const double vmax = std::min(max_speed, 0.9 * rmin / h);
    for (int i = 0; i < n; ++i) {
        const double sp = std::sqrt(vx[i] * vx[i] + vy[i] * vy[i]);
        if (sp > vmax) {
            const double s = vmax / sp;
            vx[i] *= s;
            vy[i] *= s;
        }
    }

    prevx = px;
    prevy = py;
    for (int i = 0; i < n; ++i) {
        px[i] += vx[i] * h;
        py[i] += vy[i] * h;
    }

    // contact search
    const double contact = 2.0 * rmax;
    double cutoff = contact * (1.0 + coh_range);
    if (static_range > 0) cutoff = std::max(cutoff, contact * static_range);
    build_pairs(cutoff);
    const size_t np = pi_.size();
    last_pairs = static_cast<int>(np);
    rsum_.resize(np);
    for (size_t k = 0; k < np; ++k) rsum_[k] = r[pi_[k]] + r[pj_[k]];

    if (np && (moisture > 0 || static_elec > 0)) pair_forces(h);
    if (static_elec > 0) wall_static(h);

    std::vector<double> pvx = vx, pvy = vy;
    std::vector<char> touching;
    if (restitution > 0 && np) {
        // contacts are detected BEFORE solving: the solver slightly over-corrects
        // penetration, so afterwards an isolated pair is no longer exactly touching
        touching.resize(np);
        for (size_t k = 0; k < np; ++k) {
            const double dx = px[pi_[k]] - px[pj_[k]], dy = py[pi_[k]] - py[pj_[k]];
            touching[k] = dx * dx + dy * dy < rsum_[k] * rsum_[k];
        }
    }
    solve();
    if (choke > 0) throat_drag(h);

    for (int i = 0; i < n; ++i) {
        vx[i] = (px[i] - prevx[i]) / h;
        vy[i] = (py[i] - prevy[i]) / h;
    }
    if (restitution > 0) bounce(pvx, pvy, touching);
}

// ------------------------------------------------------------- extra forces
void Simulation::pair_forces(double h) {
    std::vector<double> fx(n, 0.0), fy(n, 0.0);
    const double contact = 2.0 * rmax;
    const double static_reach = contact * static_range;
    for (size_t k = 0; k < pi_.size(); ++k) {
        const int i = pi_[k], j = pj_[k];
        const double dx = px[i] - px[j], dy = py[i] - py[j];
        const double dist = std::max(std::sqrt(dx * dx + dy * dy), 1e-6);
        const double nx = dx / dist, ny = dy / dist;
        if (moisture > 0) {
            const double gap = dist - rsum_[k];
            if (gap < coh_range * rsum_[k]) {
                const double a = 1.6 * G0 * moisture;
                double qx = -nx * a, qy = -ny * a;  // pull i toward j
                const double c = 10.0 * moisture;   // damp motion across liquid bridges
                qx -= (vx[i] - vx[j]) * c;
                qy -= (vy[i] - vy[j]) * c;
                fx[i] += qx; fx[j] -= qx;
                fy[i] += qy; fy[j] -= qy;
            }
        }
        if (static_elec > 0 && dist < static_reach) {
            const double q = contact / std::max(dist, 0.6 * contact);
            const double mag = static_elec * 0.5 * G0 * q * q;
            fx[i] += nx * mag; fx[j] -= nx * mag;
            fy[i] += ny * mag; fy[j] -= ny * mag;
        }
    }
    for (int i = 0; i < n; ++i) {
        const double dvx = fx[i] * h, dvy = fy[i] * h;
        vx[i] += dvx;
        vy[i] += dvy;
        px[i] += dvx * h;
        py[i] += dvy * h;
    }
}

void Simulation::wall_static(double h) {
    const double contact = 2.0 * rmax;
    for (int i = 0; i < n; ++i) {
        const SdfSample s = geom.sample(px[i], py[i]);
        if (!(s.d < contact * 2.5 && s.d > -contact)) continue;
        const double q = contact / std::max(s.d + r[i], 0.8 * contact);
        const double mag = static_elec * 0.6 * G0 * q * q;
        // attraction towards the wall = against the inward normal
        vx[i] -= s.nx * mag * h;
        vy[i] -= s.ny * mag * h;
        px[i] -= s.nx * mag * h * h;
        py[i] -= s.ny * mag * h * h;
    }
}

// ----------------------------------------------------------- constraint solver
void Simulation::solve() {
    const double mu_g = friction * (1.0 + 2.0 * moisture);
    const double mu_w = wall_friction * (1.0 + 2.0 * moisture);
    const double sor = 1.3;
    std::vector<double> sx(n), sy(n);
    std::vector<int> cnt(n);
    std::vector<int> near_idx;
    bool near_ready = false;

    for (int it = 0; it < iterations; ++it) {
        // ---- grain-grain contacts (Jacobi: all corrections use the positions at the start)
        if (!pi_.empty()) {
            std::fill(sx.begin(), sx.end(), 0.0);
            std::fill(sy.begin(), sy.end(), 0.0);
            std::fill(cnt.begin(), cnt.end(), 0);
            bool any = false;
            for (size_t k = 0; k < pi_.size(); ++k) {
                const int a = pi_[k], b = pj_[k];
                const double dx = px[a] - px[b], dy = py[a] - py[b];
                const double d2 = dx * dx + dy * dy;
                if (!(d2 < rsum_[k] * rsum_[k])) continue;
                any = true;
                const double dist = std::max(std::sqrt(d2), 1e-6);
                const double nx = dx / dist, ny = dy / dist;
                const double pen = rsum_[k] - dist;
                const double wi = invm[a], wj = invm[b], ws = wi + wj;
                double cix = nx * pen * (wi / ws), ciy = ny * pen * (wi / ws);
                double cjx = -nx * pen * (wj / ws), cjy = -ny * pen * (wj / ws);
                if (mu_g > 0) {
                    const double rx = (px[a] - prevx[a]) - (px[b] - prevx[b]);
                    const double ry = (py[a] - prevy[a]) - (py[b] - prevy[b]);
                    const double rn = rx * nx + ry * ny;
                    const double tx = rx - rn * nx, ty = ry - rn * ny;
                    const double tl = std::sqrt(tx * tx + ty * ty);
                    const double scale =
                        tl < mu_g * pen ? 1.0 : std::min(0.8 * mu_g * pen / std::max(tl, 1e-9), 1.0);
                    cix -= tx * scale * (wi / ws);
                    ciy -= ty * scale * (wi / ws);
                    cjx += tx * scale * (wj / ws);
                    cjy += ty * scale * (wj / ws);
                }
                ++cnt[a]; ++cnt[b];
                sx[a] += cix; sy[a] += ciy;
                sx[b] += cjx; sy[b] += cjy;
            }
            if (any) {
                for (int i = 0; i < n; ++i) {
                    const double avg = sor / std::max(cnt[i], 1);
                    px[i] += sx[i] * avg;
                    py[i] += sy[i] * avg;
                }
            }
        }
        // ---- grain-glass contacts
        if (!near_ready) {
            near_ready = true;
            for (int i = 0; i < n; ++i)
                if (geom.sample(px[i], py[i]).d < r[i] + 4.0 * rmax) near_idx.push_back(i);
        }
        for (int i : near_idx) {
            const SdfSample s = geom.sample(px[i], py[i]);
            const double pen = r[i] - s.d;
            if (pen <= 0) continue;
            px[i] += s.nx * pen;
            py[i] += s.ny * pen;
            if (mu_w > 0) {
                const double dx = px[i] - prevx[i], dy = py[i] - prevy[i];
                const double dn = dx * s.nx + dy * s.ny;
                const double tx = dx - dn * s.nx, ty = dy - dn * s.ny;
                const double tl = std::sqrt(tx * tx + ty * ty);
                const double sc =
                    tl < mu_w * pen ? 1.0 : std::min(0.8 * mu_w * pen / std::max(tl, 1e-9), 1.0);
                px[i] -= tx * sc;
                py[i] -= ty * sc;
            }
        }
    }
    // safety: anything that ended up outside the glass is pushed back in
    for (int i = 0; i < n; ++i) {
        const SdfSample s = geom.sample(px[i], py[i]);
        if (s.d < 0) {
            px[i] += s.nx * (r[i] - s.d);
            py[i] += s.ny * (r[i] - s.d);
        }
    }
}

void Simulation::throat_drag(double h) {
    // Viscous plug in the throat: damp the net displacement of grains there.  Pile
    // pressure moves grains through contact corrections, which bypass velocity
    // damping, so the damping is applied to the displacement itself.
    const double f = 1.0 / (1.0 + choke * h);
    for (int i = 0; i < n; ++i) {
        if (!(std::fabs(py[i]) < zone_half)) continue;
        px[i] = prevx[i] + (px[i] - prevx[i]) * f;
        py[i] = prevy[i] + (py[i] - prevy[i]) * f;
        const SdfSample s = geom.sample(px[i], py[i]);
        const double pen = r[i] - s.d;
        if (pen > 0) {
            px[i] += s.nx * pen;
            py[i] += s.ny * pen;
        }
    }
}

void Simulation::bounce(const std::vector<double>& pvx, const std::vector<double>& pvy,
                        const std::vector<char>& touching) {
    const double e = restitution;
    const double thr = 0.06 * gravity * 0.02 + 8.0;
    for (size_t k = 0; k < touching.size(); ++k) {
        if (!touching[k]) continue;
        const int a = pi_[k], b = pj_[k];
        const double dx = px[a] - px[b], dy = py[a] - py[b];
        const double dist = std::max(std::sqrt(dx * dx + dy * dy), 1e-6);
        const double nx = dx / dist, ny = dy / dist;
        const double closing = -((pvx[a] - pvx[b]) * nx + (pvy[a] - pvy[b]) * ny);
        if (closing > thr) {
            const double ix = e * closing * nx * 0.5, iy = e * closing * ny * 0.5;
            vx[a] += ix; vy[a] += iy;
            vx[b] -= ix; vy[b] -= iy;
        }
    }
    for (int i = 0; i < n; ++i) {
        const SdfSample s = geom.sample(px[i], py[i]);
        if (!(s.d < r[i] * 1.01)) continue;
        const double vn = pvx[i] * s.nx + pvy[i] * s.ny;
        if (-vn > thr) {
            const double add = e * (-vn);
            vx[i] += add * s.nx;
            vy[i] += add * s.ny;
        }
    }
}

}  // namespace hg
