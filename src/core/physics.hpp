// Position-based granular particle simulation.
//
// Grains are discs.  Each sub-step: apply forces (gravity, drag, moisture
// cohesion, static electricity, vibration), predict positions, find contacts
// with a uniform grid, iteratively resolve grain-grain and grain-glass contacts
// (Jacobi averaged, Coulomb-style friction), then derive velocities.
//
// The CPU implementation here is the reference.  A PhysicsBackend (for example
// the OpenCL GPU one) can take over step() while the rest of the program keeps
// reading and writing the same state arrays.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "config.hpp"
#include "geometry.hpp"
#include "rng.hpp"

namespace hg {

constexpr double G0 = 2500.0;        // world units / s^2 at gravity multiplier 1.0
constexpr double DRAG_QUAD0 = 3.0e-4;  // quadratic air drag coefficient at multiplier 1.0

enum class VibAxis { Horizontal, Vertical, Both, Random };

class Simulation;

// Something that can advance a Simulation by dt (e.g. on a GPU).
class PhysicsBackend {
public:
    virtual ~PhysicsBackend() = default;
    virtual std::string name() const = 0;
    // Advance by dt seconds (all sub-steps) and leave the host arrays up to date.
    virtual void step(Simulation& sim, double dt) = 0;
};

class Simulation {
public:
    Simulation(Geometry& geom, const Config& cfg, int n, double radius, const Rng& rng);

    // Fill the bulb on the side given by +1 (y>0) or -1 (y<0).
    void place(double up_sign);
    void step(double dt);

    // Acceleration in the glass frame (tilt + vibration).  Advances the RNG for random vibration.
    Vec2 gravity_vector();
    double upstream_sign() const;
    // (grains on the feeding side, grains on the other side)
    std::pair<int, int> counts() const;

    void set_backend(std::shared_ptr<PhysicsBackend> backend);
    PhysicsBackend* backend() const { return backend_.get(); }
    // Call after changing positions/velocities from outside so a GPU copy is refreshed.
    void mark_dirty() { ++revision; }

    // ---- state (structure of arrays) ----
    Geometry& geom;
    Rng rng;
    int n = 0;
    double r0 = 0, rmax = 0, rmin = 0;
    std::vector<double> px, py, vx, vy, prevx, prevy;
    std::vector<double> r, mass, invm, size_ratio;
    double time = 0;
    double choke = 0;      // throat drag (1/s), set by the governor
    double zone_half = 0;  // half height of the throat zone
    double kick = 0;       // anti-clog agitation strength
    double tilt = 0;       // radians, counter-clockwise on screen
    int last_pairs = 0;
    unsigned long revision = 1;

    // ---- parameters ----
    double friction, restitution, max_speed, initial_speed, gravity, viscosity, drag_quad,
        wall_friction, moisture, static_elec, vib_amp, vib_freq, coh_range, static_range;
    VibAxis vib_axis = VibAxis::Both;
    int substeps, iterations;
    double size_variation;

private:
    void substep(double h);
    void build_pairs(double cutoff);
    void pair_forces(double h);
    void wall_static(double h);
    void solve();
    void throat_drag(double h);
    void bounce(const std::vector<double>& pvx, const std::vector<double>& pvy,
                const std::vector<char>& touching);

    std::vector<int> pi_, pj_;
    std::vector<double> rsum_;
    std::shared_ptr<PhysicsBackend> backend_;
};

}  // namespace hg
