// Timer planning and the flow governor.
//
// In timer mode the sand must run out after a chosen time.  Real hourglasses do
// this by choosing the neck size; here the neck is sized for comfortable free
// flow and a feedback controller applies "neck drag" (a viscous plug in the
// throat) so the number of grains left in the upper bulb follows a straight
// line from "full" to "empty" over the requested time.
#pragma once
#include <deque>
#include <utility>

#include "config.hpp"
#include "physics.hpp"

namespace hg {

constexpr double K_HI = 1.0e8;  // neck drag at full choke (1/s)

int grain_count(const Config& cfg, double seconds);
double estimate_free_rate(double radius, double neck_width, double gravity, double fill_pack = 0.8);
double auto_neck_width(double radius, int n_grains, double seconds, double gravity, double wm);

class Governor {
public:
    Governor(Simulation& sim, double total_seconds, double time_scale, double free_rate);

    // Begin timing.  A partly drained glass gets a proportional time.
    void start_run(int up_count, int total_n);
    void stop_run();
    double remaining() const;
    // Per-frame update.  dt_real is wall-clock (simulated) seconds.
    void update(double dt_real, int up_count);

    bool active = false, finished = false;
    double z = 0, zi = 0;
    double clock = 0;        // timer seconds elapsed in this run
    double run_seconds = 0;
    int n0 = 0;
    double stalled = 0, q_meas = 0;

private:
    void apply();
    Simulation& sim_;
    double total_, scale_, free_rate_;
    std::deque<std::pair<double, int>> hist_;
};

}  // namespace hg
