// Runs Simulation::step on a ComputeDevice (GPU).  State stays on the device
// between sub-steps; positions and velocities are copied back once per frame so
// the renderer, the governor and the rest of the program can keep using the host
// arrays unchanged.
#pragma once
#include <memory>
#include <vector>

#include "../core/physics.hpp"
#include "compute.hpp"

namespace hg {

class GpuPhysics : public PhysicsBackend {
public:
    GpuPhysics(std::unique_ptr<ComputeDevice> device, const Simulation& sim);
    std::string name() const override { return "GPU (" + dev_->name() + ")"; }
    void step(Simulation& sim, double dt) override;

private:
    void upload(Simulation& sim);
    void substep(Simulation& sim, double h);

    std::unique_ptr<ComputeDevice> dev_;
    int capacity_ = 0, n_ = 0;
    unsigned long uploaded_revision_ = 0;
    unsigned frame_ = 0;

    // grid layout
    int ncx_ = 0, ncy_ = 0;
    float cutoff_ = 0, gx0_ = 0, gy0_ = 0;
    // buffer handles
    int px_, py_, vx_, vy_, qx_, qy_, ox_, oy_, r_, invm_, size_ratio_, pvx_, pvy_, bx_, by_,
        fx_, fy_, pcell_, cell_count_, cell_items_, field_;
    int field_nx_ = 0, field_ny_ = 0;
    float field_x0_ = 0, field_y0_ = 0, inv_res_ = 1;
};

}  // namespace hg
