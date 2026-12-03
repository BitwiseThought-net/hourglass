#include "gpu_select.hpp"

#include "gpu_physics.hpp"
#include "opencl_device.hpp"

namespace hg {

std::string attach_gpu_physics(Simulation& sim, const GpuCfg& cfg, const DeviceFactory& factory) {
    if (cfg.physics == "off") return "CPU (gpu.physics is off)";
    if (cfg.physics == "auto" && sim.n < cfg.min_particles)
        return "CPU (" + std::to_string(sim.n) + " grains is below gpu.min_particles " +
               std::to_string(cfg.min_particles) + ")";

    std::string error;
    std::unique_ptr<ComputeDevice> device =
        factory ? factory(cfg.device, &error) : open_opencl_device(cfg.device, &error);
    if (device) {
        try {
            auto backend = std::make_shared<GpuPhysics>(std::move(device), sim);
            std::string name = backend->name();
            sim.set_backend(backend);
            return name;
        } catch (const std::exception& e) {
            error = e.what();
        }
    }
    if (cfg.physics == "on")
        throw ConfigError("gpu.physics is \"on\" but no GPU could be used: " + error);
    return "CPU (no usable GPU: " + error + ")";
}

std::string format_gpu_list(const std::vector<GpuDeviceInfo>& devs, const std::string& error) {
    if (devs.empty()) return "No OpenCL GPU found: " + error + "\n";
    std::string out;
    for (const auto& d : devs)
        out += "  gpu.device " + std::to_string(d.index) + ": " + d.name + " (" + d.vendor + ", " +
               std::to_string(d.memory_bytes / (1024 * 1024)) + " MB)\n";
    return out;
}

std::string describe_gpus() {
    std::string error;
    std::vector<GpuDeviceInfo> devs = list_gpu_devices(&error);
    return format_gpu_list(devs, error);
}

}  // namespace hg
