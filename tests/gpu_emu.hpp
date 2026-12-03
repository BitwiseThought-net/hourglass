// A ComputeDevice that executes src/gpu/kernels.cl as ordinary C++, one work item
// after another.  It lets the tests run the real GPU pipeline (GpuPhysics) and
// the real kernel source without a GPU.
#pragma once
#include <memory>

#include "../src/gpu/compute.hpp"

namespace hg_test {
std::unique_ptr<hg::ComputeDevice> make_emulated_device();
}
