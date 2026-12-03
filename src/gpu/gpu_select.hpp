// Decides between CPU and GPU physics from the gpu section of the config.
#pragma once
#include <functional>
#include <memory>
#include <string>

#include "../core/config.hpp"
#include "../core/physics.hpp"
#include "compute.hpp"
#include "opencl_device.hpp"

namespace hg {

// Opens device number `index`; returns nullptr and sets *error on failure.
using DeviceFactory = std::function<std::unique_ptr<ComputeDevice>(int index, std::string* error)>;

// Applies gpu.physics ("off", "auto", "on") to a freshly built simulation and returns a
// one-line description of what was chosen.  Throws ConfigError for "on" without a usable GPU.
// With the default factory the real OpenCL device is used.
std::string attach_gpu_physics(Simulation& sim, const GpuCfg& cfg, const DeviceFactory& factory = {});

// Human readable list of GPUs for --list-gpus.
std::string describe_gpus();
// The text of --list-gpus for a list of devices (or the reason there are none).
std::string format_gpu_list(const std::vector<GpuDeviceInfo>& devices, const std::string& error);

}  // namespace hg
