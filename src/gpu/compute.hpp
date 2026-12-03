// Minimal compute-device abstraction.  GpuPhysics is written against this so the
// same pipeline runs on a real OpenCL device or on the CPU-emulated test device.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace hg {

struct KernelArg {
    enum Kind { Buffer, Int, UInt, Float } kind = Int;
    int buffer = 0;
    int i = 0;
    unsigned u = 0;
    float f = 0;
    static KernelArg buf(int id) { KernelArg a; a.kind = Buffer; a.buffer = id; return a; }
    static KernelArg of(int v) { KernelArg a; a.kind = Int; a.i = v; return a; }
    static KernelArg of(unsigned v) { KernelArg a; a.kind = UInt; a.u = v; return a; }
    static KernelArg of(float v) { KernelArg a; a.kind = Float; a.f = v; return a; }
    static KernelArg of(double v) { return of(static_cast<float>(v)); }
};

class ComputeDevice {
public:
    virtual ~ComputeDevice() = default;
    virtual std::string name() const = 0;
    // Buffers are identified by small integer handles.  Throws std::runtime_error on failure.
    virtual int create_buffer(size_t bytes) = 0;
    virtual void write(int buffer, const void* data, size_t bytes) = 0;
    virtual void read(int buffer, void* data, size_t bytes) = 0;
    virtual void launch(const char* kernel, size_t global_size,
                        const std::vector<KernelArg>& args) = 0;
    virtual void finish() = 0;
};

}  // namespace hg
