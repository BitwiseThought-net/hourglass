#include "opencl_device.hpp"

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#define HG_CL_CALL __stdcall
#else
#include <dlfcn.h>
#define HG_CL_CALL
#endif

namespace hg {

namespace {

// ---- the small part of the OpenCL 1.2 ABI that is used (stable since 2008) ----
using cl_int = int32_t;
using cl_uint = uint32_t;
using cl_ulong = uint64_t;
using cl_bitfield = uint64_t;
using cl_platform_id = void*;
using cl_device_id = void*;
using cl_context = void*;
using cl_command_queue = void*;
using cl_mem = void*;
using cl_program = void*;
using cl_kernel = void*;
using cl_event = void*;
using cl_context_properties = intptr_t;

constexpr cl_int CL_SUCCESS = 0;
constexpr cl_bitfield CL_DEVICE_TYPE_GPU = 1u << 2;
constexpr cl_uint CL_DEVICE_GLOBAL_MEM_SIZE = 0x101F;
constexpr cl_uint CL_DEVICE_NAME = 0x102B;
constexpr cl_uint CL_DEVICE_VENDOR = 0x102C;
constexpr cl_uint CL_PROGRAM_BUILD_LOG = 0x1183;
constexpr cl_context_properties CL_CONTEXT_PLATFORM = 0x1084;
constexpr cl_bitfield CL_MEM_READ_WRITE = 1u << 0;
constexpr cl_uint CL_TRUE = 1;

struct Api {
    cl_int(HG_CL_CALL* GetPlatformIDs)(cl_uint, cl_platform_id*, cl_uint*) = nullptr;
    cl_int(HG_CL_CALL* GetDeviceIDs)(cl_platform_id, cl_bitfield, cl_uint, cl_device_id*, cl_uint*) = nullptr;
    cl_int(HG_CL_CALL* GetDeviceInfo)(cl_device_id, cl_uint, size_t, void*, size_t*) = nullptr;
    cl_context(HG_CL_CALL* CreateContext)(const cl_context_properties*, cl_uint, const cl_device_id*,
                                          void (*)(const char*, const void*, size_t, void*), void*,
                                          cl_int*) = nullptr;
    cl_command_queue(HG_CL_CALL* CreateCommandQueue)(cl_context, cl_device_id, cl_bitfield, cl_int*) = nullptr;
    cl_mem(HG_CL_CALL* CreateBuffer)(cl_context, cl_bitfield, size_t, void*, cl_int*) = nullptr;
    cl_int(HG_CL_CALL* EnqueueWriteBuffer)(cl_command_queue, cl_mem, cl_uint, size_t, size_t, const void*,
                                           cl_uint, const cl_event*, cl_event*) = nullptr;
    cl_int(HG_CL_CALL* EnqueueReadBuffer)(cl_command_queue, cl_mem, cl_uint, size_t, size_t, void*,
                                          cl_uint, const cl_event*, cl_event*) = nullptr;
    cl_program(HG_CL_CALL* CreateProgramWithSource)(cl_context, cl_uint, const char**, const size_t*,
                                                    cl_int*) = nullptr;
    cl_int(HG_CL_CALL* BuildProgram)(cl_program, cl_uint, const cl_device_id*, const char*,
                                     void (*)(cl_program, void*), void*) = nullptr;
    cl_int(HG_CL_CALL* GetProgramBuildInfo)(cl_program, cl_device_id, cl_uint, size_t, void*, size_t*) = nullptr;
    cl_kernel(HG_CL_CALL* CreateKernel)(cl_program, const char*, cl_int*) = nullptr;
    cl_int(HG_CL_CALL* SetKernelArg)(cl_kernel, cl_uint, size_t, const void*) = nullptr;
    cl_int(HG_CL_CALL* EnqueueNDRangeKernel)(cl_command_queue, cl_kernel, cl_uint, const size_t*,
                                             const size_t*, const size_t*, cl_uint, const cl_event*,
                                             cl_event*) = nullptr;
    cl_int(HG_CL_CALL* Finish)(cl_command_queue) = nullptr;
    cl_int(HG_CL_CALL* ReleaseKernel)(cl_kernel) = nullptr;
    cl_int(HG_CL_CALL* ReleaseProgram)(cl_program) = nullptr;
    cl_int(HG_CL_CALL* ReleaseMemObject)(cl_mem) = nullptr;
    cl_int(HG_CL_CALL* ReleaseCommandQueue)(cl_command_queue) = nullptr;
    cl_int(HG_CL_CALL* ReleaseContext)(cl_context) = nullptr;
};

void* open_library(const std::string& path) {
#if defined(_WIN32)
    // The system library only comes from System32; a bare name would also search the current folder
    // and the program folder, where a planted OpenCL.dll could be picked up.
    if (path.empty())
        return reinterpret_cast<void*>(LoadLibraryExA("OpenCL.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32));
    return reinterpret_cast<void*>(LoadLibraryA(path.c_str()));
#else
    if (!path.empty()) return dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    for (const char* name : {"libOpenCL.so.1", "libOpenCL.so"}) {
        void* h = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        if (h) return h;
    }
    return nullptr;
#endif
}

void* symbol(void* lib, const char* name) {
#if defined(_WIN32)
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(lib), name));
#else
    return dlsym(lib, name);
#endif
}

// Loads the library and resolves every function.  The library stays loaded for the life of the
// process (drivers do not like being unloaded while GPU work may still be finishing).
std::shared_ptr<const Api> load_api(const std::string& library, std::string* error) {
    void* lib = open_library(library);
    if (!lib) {
        if (error)
            *error = library.empty()
                         ? "the OpenCL library was not found (install your GPU vendor's driver)"
                         : "cannot load the OpenCL library '" + library + "'";
        return nullptr;
    }
    auto table = std::make_shared<Api>();
    bool all = true;
#define HG_LOAD(field, sym)                                                        \
    table->field = reinterpret_cast<decltype(table->field)>(symbol(lib, "cl" sym)); \
    if (!table->field) all = false;
    HG_LOAD(GetPlatformIDs, "GetPlatformIDs")
    HG_LOAD(GetDeviceIDs, "GetDeviceIDs")
    HG_LOAD(GetDeviceInfo, "GetDeviceInfo")
    HG_LOAD(CreateContext, "CreateContext")
    HG_LOAD(CreateCommandQueue, "CreateCommandQueue")
    HG_LOAD(CreateBuffer, "CreateBuffer")
    HG_LOAD(EnqueueWriteBuffer, "EnqueueWriteBuffer")
    HG_LOAD(EnqueueReadBuffer, "EnqueueReadBuffer")
    HG_LOAD(CreateProgramWithSource, "CreateProgramWithSource")
    HG_LOAD(BuildProgram, "BuildProgram")
    HG_LOAD(GetProgramBuildInfo, "GetProgramBuildInfo")
    HG_LOAD(CreateKernel, "CreateKernel")
    HG_LOAD(SetKernelArg, "SetKernelArg")
    HG_LOAD(EnqueueNDRangeKernel, "EnqueueNDRangeKernel")
    HG_LOAD(Finish, "Finish")
    HG_LOAD(ReleaseKernel, "ReleaseKernel")
    HG_LOAD(ReleaseProgram, "ReleaseProgram")
    HG_LOAD(ReleaseMemObject, "ReleaseMemObject")
    HG_LOAD(ReleaseCommandQueue, "ReleaseCommandQueue")
    HG_LOAD(ReleaseContext, "ReleaseContext")
#undef HG_LOAD
    if (!all) {
        if (error) *error = "the OpenCL library is missing required functions";
        return nullptr;
    }
    return table;
}

// The system library is loaded once.
std::shared_ptr<const Api> default_api(std::string* error) {
    static std::shared_ptr<const Api> cached;
    static bool tried = false;
    static std::string why;
    if (!tried) {
        tried = true;
        cached = load_api("", &why);
    }
    if (!cached && error) *error = why;
    return cached;
}

struct Found {
    cl_platform_id platform;
    cl_device_id device;
    GpuDeviceInfo info;
};

std::string device_string(const Api& a, cl_device_id d, cl_uint param) {
    char buf[256] = {0};
    if (a.GetDeviceInfo(d, param, sizeof buf - 1, buf, nullptr) != CL_SUCCESS) return "unknown";
    return buf;
}

std::vector<Found> enumerate(const Api& a, std::string* error) {
    std::vector<Found> out;
    cl_uint np = 0;
    cl_int rc = a.GetPlatformIDs(0, nullptr, &np);
    if (rc != CL_SUCCESS || np == 0) {
        if (error) *error = "no OpenCL platform is installed (no GPU driver with OpenCL support)";
        return out;
    }
    std::vector<cl_platform_id> plats(np);
    a.GetPlatformIDs(np, plats.data(), nullptr);
    for (cl_platform_id p : plats) {
        cl_uint nd = 0;
        if (a.GetDeviceIDs(p, CL_DEVICE_TYPE_GPU, 0, nullptr, &nd) != CL_SUCCESS || nd == 0) continue;
        std::vector<cl_device_id> devs(nd);
        a.GetDeviceIDs(p, CL_DEVICE_TYPE_GPU, nd, devs.data(), nullptr);
        for (cl_device_id d : devs) {
            Found f{p, d, {}};
            f.info.index = static_cast<int>(out.size());
            f.info.name = device_string(a, d, CL_DEVICE_NAME);
            f.info.vendor = device_string(a, d, CL_DEVICE_VENDOR);
            cl_ulong mem = 0;
            a.GetDeviceInfo(d, CL_DEVICE_GLOBAL_MEM_SIZE, sizeof mem, &mem, nullptr);
            f.info.memory_bytes = mem;
            out.push_back(f);
        }
    }
    if (out.empty() && error) *error = "OpenCL is installed but reports no GPU device";
    return out;
}

class OclDevice : public ComputeDevice {
public:
    OclDevice(std::shared_ptr<const Api> api, const Found& f)
        : keep_(std::move(api)), a_(*keep_), name_(f.info.name) {
        cl_int err = 0;
        cl_context_properties props[] = {CL_CONTEXT_PLATFORM,
                                         reinterpret_cast<cl_context_properties>(f.platform), 0};
        ctx_ = a_.CreateContext(props, 1, &f.device, nullptr, nullptr, &err);
        check(err, "creating the OpenCL context");
        queue_ = a_.CreateCommandQueue(ctx_, f.device, 0, &err);
        check(err, "creating the command queue");

        const char* src = kernel_source();
        size_t len = std::strlen(src);
        prog_ = a_.CreateProgramWithSource(ctx_, 1, &src, &len, &err);
        check(err, "creating the program");
        cl_int build = a_.BuildProgram(prog_, 1, &f.device, "", nullptr, nullptr);
        if (build != CL_SUCCESS) {
            size_t n = 0;
            a_.GetProgramBuildInfo(prog_, f.device, CL_PROGRAM_BUILD_LOG, 0, nullptr, &n);
            std::string log(n, '\0');
            if (n) a_.GetProgramBuildInfo(prog_, f.device, CL_PROGRAM_BUILD_LOG, n, &log[0], nullptr);
            release();
            throw std::runtime_error("the GPU kernels failed to build: " + log);
        }
        for (const char* k : {"k_integrate", "k_clear_grid", "k_bin", "k_pair_force", "k_apply_force",
                              "k_pre_bounce", "k_contacts", "k_walls", "k_safety", "k_throat",
                              "k_finalize"}) {
            cl_kernel kern = a_.CreateKernel(prog_, k, &err);
            if (err != CL_SUCCESS) {
                release();
                throw std::runtime_error(std::string("cannot create GPU kernel ") + k);
            }
            kernels_[k] = kern;
        }
    }
    ~OclDevice() override { release(); }

    std::string name() const override { return name_; }

    int create_buffer(size_t bytes) override {
        cl_int err = 0;
        cl_mem m = a_.CreateBuffer(ctx_, CL_MEM_READ_WRITE, bytes ? bytes : 4, nullptr, &err);
        check(err, "allocating a GPU buffer");
        bufs_.push_back(m);
        return static_cast<int>(bufs_.size()) - 1;
    }
    void write(int b, const void* data, size_t bytes) override {
        check(a_.EnqueueWriteBuffer(queue_, mem(b), CL_TRUE, 0, bytes, data, 0, nullptr, nullptr),
              "copying data to the GPU");
    }
    void read(int b, void* data, size_t bytes) override {
        check(a_.EnqueueReadBuffer(queue_, mem(b), CL_TRUE, 0, bytes, data, 0, nullptr, nullptr),
              "copying data from the GPU");
    }
    void launch(const char* kernel, size_t global, const std::vector<KernelArg>& args) override {
        auto it = kernels_.find(kernel);
        if (it == kernels_.end()) throw std::runtime_error(std::string("unknown GPU kernel ") + kernel);
        cl_kernel k = it->second;
        for (size_t i = 0; i < args.size(); ++i) {
            const KernelArg& g = args[i];
            cl_int rc = CL_SUCCESS;
            const cl_uint idx = static_cast<cl_uint>(i);
            switch (g.kind) {
                case KernelArg::Buffer: {
                    cl_mem m = mem(g.buffer);
                    rc = a_.SetKernelArg(k, idx, sizeof m, &m);
                    break;
                }
                case KernelArg::Int: rc = a_.SetKernelArg(k, idx, sizeof g.i, &g.i); break;
                case KernelArg::UInt: rc = a_.SetKernelArg(k, idx, sizeof g.u, &g.u); break;
                case KernelArg::Float: rc = a_.SetKernelArg(k, idx, sizeof g.f, &g.f); break;
            }
            check(rc, "setting a GPU kernel argument");
        }
        check(a_.EnqueueNDRangeKernel(queue_, k, 1, nullptr, &global, nullptr, 0, nullptr, nullptr),
              "launching a GPU kernel");
    }
    void finish() override { check(a_.Finish(queue_), "waiting for the GPU"); }

private:
    std::shared_ptr<const Api> keep_;
    const Api& a_;
    std::string name_;
    cl_context ctx_ = nullptr;
    cl_command_queue queue_ = nullptr;
    cl_program prog_ = nullptr;
    std::map<std::string, cl_kernel> kernels_;
    std::vector<cl_mem> bufs_;

    cl_mem mem(int b) const {
        if (b < 0 || static_cast<size_t>(b) >= bufs_.size()) throw std::runtime_error("bad GPU buffer");
        return bufs_[static_cast<size_t>(b)];
    }
    void check(cl_int rc, const char* what) const {
        if (rc != CL_SUCCESS)
            throw std::runtime_error(std::string("OpenCL error ") + std::to_string(rc) + " while " + what);
    }
    void release() {
        for (auto& kv : kernels_) a_.ReleaseKernel(kv.second);
        kernels_.clear();
        for (cl_mem m : bufs_) a_.ReleaseMemObject(m);
        bufs_.clear();
        if (prog_) a_.ReleaseProgram(prog_);
        if (queue_) a_.ReleaseCommandQueue(queue_);
        if (ctx_) a_.ReleaseContext(ctx_);
        prog_ = nullptr;
        queue_ = nullptr;
        ctx_ = nullptr;
    }
};

}  // namespace

namespace {

std::vector<GpuDeviceInfo> list_with(const std::shared_ptr<const Api>& a, std::string* error) {
    std::vector<GpuDeviceInfo> out;
    if (!a) return out;
    for (const Found& f : enumerate(*a, error)) out.push_back(f.info);
    return out;
}

std::unique_ptr<ComputeDevice> open_with(const std::shared_ptr<const Api>& a, int index,
                                         std::string* error) {
    if (!a) return nullptr;
    std::vector<Found> devs = enumerate(*a, error);
    if (devs.empty()) return nullptr;
    if (index < 0 || static_cast<size_t>(index) >= devs.size()) {
        if (error)
            *error = "gpu.device " + std::to_string(index) + " does not exist (this machine has " +
                     std::to_string(devs.size()) + " OpenCL GPU(s))";
        return nullptr;
    }
    try {
        return std::make_unique<OclDevice>(a, devs[static_cast<size_t>(index)]);
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return nullptr;
    }
}

}  // namespace

std::vector<GpuDeviceInfo> list_gpu_devices(std::string* error) {
    return list_with(default_api(error), error);
}

std::vector<GpuDeviceInfo> list_gpu_devices_in(const std::string& library, std::string* error) {
    return list_with(load_api(library, error), error);
}

std::unique_ptr<ComputeDevice> open_opencl_device(int index, std::string* error) {
    return open_with(default_api(error), index, error);
}

std::unique_ptr<ComputeDevice> open_opencl_device_in(const std::string& library, int index,
                                                     std::string* error) {
    return open_with(load_api(library, error), index, error);
}

}  // namespace hg
