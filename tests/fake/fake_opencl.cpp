// A stand-in OpenCL driver used by the tests.  It exports the OpenCL entry points that the
// application loads, keeps buffers in host memory and does not run kernels.  The environment
// variable HG_FAKE_CL picks a failure mode so every error path of the loader can be exercised:
//   (unset)      one GPU, everything works
//   noplatform   clGetPlatformIDs finds nothing
//   nogpu        a platform exists but has no GPU
//   twogpu       two GPUs on two platforms
//   ctxfail, queuefail, progfail, buildfail, kernelfail, bufferfail, writefail, readfail,
//   argfail, launchfail, finishfail
// With -DFAKE_PARTIAL the library lacks clFinish (to test the "missing functions" path).
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(_WIN32)
#define FAKE_EXPORT extern "C" __declspec(dllexport)
#define FAKE_CALL __stdcall
#else
#define FAKE_EXPORT extern "C" __attribute__((visibility("default")))
#define FAKE_CALL
#endif

namespace {
typedef int32_t cl_int;
typedef uint32_t cl_uint;
typedef uint64_t cl_ulong;

bool mode(const char* m) {
    const char* e = std::getenv("HG_FAKE_CL");
    return e && std::strcmp(e, m) == 0;
}

struct Mem { std::vector<char> data; };
long g_launches = 0;
long g_args = 0;
int g_platforms[2];
int g_devices[2];
int g_kernel_count = 0;
}  // namespace

FAKE_EXPORT long fake_cl_launches() { return g_launches; }
FAKE_EXPORT long fake_cl_args() { return g_args; }

FAKE_EXPORT cl_int FAKE_CALL clGetPlatformIDs(cl_uint n, void** out, cl_uint* count) {
    if (mode("noplatform")) { if (count) *count = 0; return -1; }
    const cl_uint have = mode("twogpu") ? 2 : 1;
    if (count) *count = have;
    for (cl_uint i = 0; out && i < n && i < have; ++i) out[i] = &g_platforms[i];
    return 0;
}
FAKE_EXPORT cl_int FAKE_CALL clGetDeviceIDs(void* plat, uint64_t, cl_uint n, void** out, cl_uint* count) {
    const bool first = (plat == &g_platforms[0]);
    if (mode("nogpu") || (!first && !mode("twogpu"))) { if (count) *count = 0; return -1; }
    if (count) *count = 1;
    const int idx = first ? 0 : 1;
    if (out && n > 0) out[0] = &g_devices[idx];
    return 0;
}
FAKE_EXPORT cl_int FAKE_CALL clGetDeviceInfo(void* dev, cl_uint param, size_t size, void* value, size_t* ret) {
    const int idx = (dev == &g_devices[1]) ? 1 : 0;
    if (param == 0x101F) {  // global memory
        if (value && size >= sizeof(cl_ulong)) *static_cast<cl_ulong*>(value) = 8ull * 1024 * 1024 * 1024;
        if (ret) *ret = sizeof(cl_ulong);
        return 0;
    }
    const char* text = nullptr;
    if (param == 0x102B) text = idx == 0 ? "Fake GPU 0" : "Fake GPU 1";
    if (param == 0x102C) text = "Fake Vendor";
    if (!text) return -30;
    if (value) { std::strncpy(static_cast<char*>(value), text, size); }
    if (ret) *ret = std::strlen(text) + 1;
    return 0;
}
FAKE_EXPORT void* FAKE_CALL clCreateContext(const intptr_t*, cl_uint, void* const*, void*, void*, cl_int* err) {
    if (mode("ctxfail")) { *err = -6; return nullptr; }
    *err = 0;
    static int token;
    return &token;
}
FAKE_EXPORT void* FAKE_CALL clCreateCommandQueue(void*, void*, uint64_t, cl_int* err) {
    if (mode("queuefail")) { *err = -36; return nullptr; }
    *err = 0;
    static int token;
    return &token;
}
FAKE_EXPORT void* FAKE_CALL clCreateBuffer(void*, uint64_t, size_t bytes, void*, cl_int* err) {
    if (mode("bufferfail")) { *err = -4; return nullptr; }
    *err = 0;
    Mem* m = new Mem;
    m->data.assign(bytes, 0);
    return m;
}
FAKE_EXPORT cl_int FAKE_CALL clEnqueueWriteBuffer(void*, void* mem, cl_uint, size_t off, size_t n, const void* src,
                                                   cl_uint, const void*, void*) {
    if (mode("writefail")) return -5;
    Mem* m = static_cast<Mem*>(mem);
    if (off + n > m->data.size()) return -5;
    std::memcpy(m->data.data() + off, src, n);
    return 0;
}
FAKE_EXPORT cl_int FAKE_CALL clEnqueueReadBuffer(void*, void* mem, cl_uint, size_t off, size_t n, void* dst,
                                                  cl_uint, const void*, void*) {
    if (mode("readfail")) return -5;
    Mem* m = static_cast<Mem*>(mem);
    if (off + n > m->data.size()) return -5;
    std::memcpy(dst, m->data.data() + off, n);
    return 0;
}
FAKE_EXPORT void* FAKE_CALL clCreateProgramWithSource(void*, cl_uint, const char** src, const size_t*, cl_int* err) {
    if (mode("progfail") || !src || !src[0] || !*src[0]) { *err = -44; return nullptr; }
    *err = 0;
    static int token;
    return &token;
}
FAKE_EXPORT cl_int FAKE_CALL clBuildProgram(void*, cl_uint, void* const*, const char*, void*, void*) {
    return mode("buildfail") ? -11 : 0;
}
FAKE_EXPORT cl_int FAKE_CALL clGetProgramBuildInfo(void*, void*, cl_uint, size_t size, void* value, size_t* ret) {
    static const char log[] = "fake build log: syntax error";
    if (ret) *ret = sizeof log;
    if (value && size >= sizeof log) std::memcpy(value, log, sizeof log);
    return 0;
}
FAKE_EXPORT void* FAKE_CALL clCreateKernel(void*, const char*, cl_int* err) {
    if (mode("kernelfail")) { *err = -46; return nullptr; }
    *err = 0;
    ++g_kernel_count;
    return &g_kernel_count;
}
FAKE_EXPORT cl_int FAKE_CALL clSetKernelArg(void*, cl_uint, size_t, const void*) {
    if (mode("argfail")) return -49;
    ++g_args;
    return 0;
}
FAKE_EXPORT cl_int FAKE_CALL clEnqueueNDRangeKernel(void*, void*, cl_uint, const size_t*, const size_t*,
                                                     const size_t*, cl_uint, const void*, void*) {
    if (mode("launchfail")) return -54;
    ++g_launches;
    return 0;
}
#ifndef FAKE_PARTIAL
FAKE_EXPORT cl_int FAKE_CALL clFinish(void*) { return mode("finishfail") ? -5 : 0; }
#endif
FAKE_EXPORT cl_int FAKE_CALL clReleaseKernel(void*) { return 0; }
FAKE_EXPORT cl_int FAKE_CALL clReleaseProgram(void*) { return 0; }
FAKE_EXPORT cl_int FAKE_CALL clReleaseMemObject(void* m) {
    // Buffers are only created by clCreateBuffer in this file.
    delete static_cast<Mem*>(m);
    return 0;
}
FAKE_EXPORT cl_int FAKE_CALL clReleaseCommandQueue(void*) { return 0; }
FAKE_EXPORT cl_int FAKE_CALL clReleaseContext(void*) { return 0; }
