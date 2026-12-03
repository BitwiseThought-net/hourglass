#include "timer.hpp"

#include <algorithm>
#include <cmath>

namespace hg {

namespace {
const double LN_K = std::log(K_HI + 1.0);
}

int grain_count(const Config& cfg, double seconds) {
    long n = std::lround(seconds * cfg.timer.grains_per_second);
    n = std::max<long>(n, cfg.timer.min_grains);
    n = std::min<long>(n, cfg.performance.max_particles);
    return static_cast<int>(n);
}

double estimate_free_rate(double radius, double neck_width, double gravity, double fill_pack) {
    // Rough free-flow rate (grains / s) through the neck (Beverloo-style).
    const double d = 2.0 * radius;
    const double open_w = std::max(neck_width - 1.2 * d, 0.2 * d);
    const double rho = fill_pack / (kPi * radius * radius);
    return 2.5 * rho * std::sqrt(std::max(gravity, 1.0)) * std::pow(open_w, 1.5);
}

double auto_neck_width(double radius, int n_grains, double seconds, double gravity, double wm) {
    const double d = 2.0 * radius;
    double w = 3.6 * d;
    const double q_req = n_grains / std::max(seconds, 1e-6);
    for (int i = 0; i < 40; ++i) {  // free rate should be at least ~3x what is needed
        if (estimate_free_rate(radius, w, gravity) >= 3.0 * q_req || w > 0.35 * 2 * wm) break;
        w *= 1.08;
    }
    return std::min(w, 0.35 * 2 * wm);
}

Governor::Governor(Simulation& sim, double total_seconds, double time_scale, double free_rate)
    : run_seconds(total_seconds), sim_(sim), total_(total_seconds), scale_(time_scale),
      free_rate_(std::max(free_rate, 1e-6)) {}

void Governor::start_run(int up_count, int total_n) {
    n0 = std::max(up_count, 1);
    run_seconds = total_ * n0 / std::max(total_n, 1);
    clock = 0;
    finished = false;
    active = true;
    stalled = 0;
    hist_.clear();
    const double q_nom = n0 / run_seconds;
    const double ratio = free_rate_ / std::max(q_nom, 1e-9);
    const double z0 = std::log(std::max(ratio, 1.0)) / LN_K;
    z = zi = clampd(z0, 0.0, 1.0);
    apply();
}

void Governor::stop_run() {
    active = false;
    finished = false;
    sim_.choke = 0.0;
    sim_.kick = 0.0;
}

double Governor::remaining() const { return std::max(run_seconds - clock, 0.0); }

void Governor::update(double dt_real, int up_count) {
    if (!active) return;
    clock += dt_real * scale_;
    const double q_nom_c = n0 / run_seconds;  // grains per timer-second
    const double q_nom = q_nom_c * scale_;    // grains per real second

    // smoothed measured flow (grains per real second)
    hist_.emplace_back(sim_.time, up_count);
    while (hist_.size() > 2 && sim_.time - hist_.front().first > 4.0) hist_.pop_front();
    const auto& a = hist_.front();
    const auto& b = hist_.back();
    q_meas = (b.first - a.first > 0.5) ? (a.second - b.second) / (b.first - a.first) : q_nom;

    if (clock >= run_seconds) {
        finished = true;
        z = 0.0;  // flush whatever is left
        zi = 0.0;
    } else {
        const double target = n0 * (1.0 - clock / run_seconds);
        const double eg = up_count - target;  // grains too many in the upper bulb
        const double q_ref = std::max(q_nom_c * scale_, 1e-9);
        const double e = clampd(eg / q_ref, -60.0, 60.0);  // "seconds behind schedule"
        const double ki = 0.012, kp = 0.05;
        zi = clampd(zi - ki * e * dt_real, 0.0, 1.0);
        // the proportional term ignores +-1 grain of counting noise
        const double ep = (eg - clampd(eg, -1.0, 1.0)) / q_ref;
        const double pz = clampd(kp * ep, -0.2, 0.2);
        z = clampd(zi - pz, 0.0, 1.0);
    }
    apply();

    // anti-clog: nudge the throat if flow has stopped although it is open
    const bool wants_flow = up_count > 0 && z < 0.25;
    if (wants_flow && q_meas < 0.05 * q_nom) stalled += dt_real;
    else stalled = std::max(stalled - dt_real, 0.0);
    sim_.kick = stalled > 2.0 ? 0.06 : 0.0;
}

void Governor::apply() { sim_.choke = std::expm1(z * LN_K); }

}  // namespace hg
