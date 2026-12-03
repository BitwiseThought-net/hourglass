// Real OpenCL compute device.  The OpenCL library is loaded at run time
// (OpenCL.dll on Windows, libOpenCL.so.1 on Linux), so building needs no OpenCL
// SDK and the program simply runs on the CPU when there is no driver.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "compute.hpp"

namespace hg {

struct GpuDeviceInfo {
    int index = 0;  // the value for gpu.device
    std::string name, vendor;
    unsigned long long memory_bytes = 0;
};

// Lists GPU-type OpenCL devices.  Returns an empty list and fills *error when none are usable.
std::vector<GpuDeviceInfo> list_gpu_devices(std::string* error);

// Opens GPU number `index` from list_gpu_devices and builds the kernels.
// Returns nullptr and fills *error on any failure.
std::unique_ptr<ComputeDevice> open_opencl_device(int index, std::string* error);

// Kernel source text embedded at build time (from kernels.cl).
// The same, loading the OpenCL library from `library` (a file name or path) instead of the system
// default.  The tests use this to run the loader against a fake driver.
std::vector<GpuDeviceInfo> list_gpu_devices_in(const std::string& library, std::string* error);
std::unique_ptr<ComputeDevice> open_opencl_device_in(const std::string& library, int index,
                                                     std::string* error);

const char* kernel_source();

}  // namespace hg
