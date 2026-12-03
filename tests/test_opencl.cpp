// Drives the real OpenCL loader and device wrapper against a fake driver library.
#include <cstdlib>
#include <string>

#include "../src/gpu/gpu_select.hpp"
#include "../src/gpu/opencl_device.hpp"
#include "test_framework.hpp"

#if !defined(_WIN32)
#include <dlfcn.h>
#endif

namespace {
struct Mode {
    explicit Mode(const char* m) {
#if defined(_WIN32)
        _putenv_s("HG_FAKE_CL", m);
#else
        setenv("HG_FAKE_CL", m, 1);
#endif
    }
    ~Mode() {
#if defined(_WIN32)
        _putenv_s("HG_FAKE_CL", "");
#else
        unsetenv("HG_FAKE_CL");
#endif
    }
};

const std::string kLib = HG_FAKE_CL_PATH;

std::unique_ptr<hg::ComputeDevice> open_dev(std::string* err = nullptr, int idx = 0) {
    return hg::open_opencl_device_in(kLib, idx, err);
}
}  // namespace

TEST(opencl_missing_library_is_reported) {
    std::string err;
    auto devs = hg::list_gpu_devices_in("definitely_not_a_library.so", &err);
    CHECK(devs.empty());
    CHECK(err.find("cannot load") != std::string::npos);
    CHECK(hg::open_opencl_device_in("definitely_not_a_library.so", 0, &err) == nullptr);
    // a null error pointer is allowed
    CHECK(hg::list_gpu_devices_in("definitely_not_a_library.so", nullptr).empty());
}

TEST(opencl_library_missing_functions_is_rejected) {
    std::string err;
    CHECK(hg::list_gpu_devices_in(HG_FAKE_CL_PARTIAL_PATH, &err).empty());
    CHECK(err.find("missing required functions") != std::string::npos);
    CHECK(hg::list_gpu_devices_in(HG_FAKE_CL_PARTIAL_PATH, nullptr).empty());
}

TEST(opencl_lists_the_fake_gpu) {
    std::string err;
    auto devs = hg::list_gpu_devices_in(kLib, &err);
    REQUIRE(devs.size() == 1);
    CHECK(devs[0].name == "Fake GPU 0");
    CHECK(devs[0].vendor == "Fake Vendor");
    CHECK(devs[0].memory_bytes == 8ull * 1024 * 1024 * 1024);
    const std::string text = hg::format_gpu_list(devs, err);
    CHECK(text.find("Fake GPU 0") != std::string::npos);
    CHECK(text.find("8192 MB") != std::string::npos);
}

TEST(opencl_lists_two_gpus) {
    Mode m("twogpu");
    auto devs = hg::list_gpu_devices_in(kLib, nullptr);
    REQUIRE(devs.size() == 2);
    CHECK(devs[1].name == "Fake GPU 1");
    CHECK(devs[1].index == 1);
}

TEST(opencl_no_platform_and_no_gpu) {
    std::string err;
    {
        Mode m("noplatform");
        CHECK(hg::list_gpu_devices_in(kLib, &err).empty());
        CHECK(err.find("no OpenCL platform") != std::string::npos);
        CHECK(hg::list_gpu_devices_in(kLib, nullptr).empty());
        CHECK(hg::format_gpu_list({}, err).find("No OpenCL GPU found") != std::string::npos);
    }
    {
        Mode m("nogpu");
        err.clear();
        CHECK(hg::list_gpu_devices_in(kLib, &err).empty());
        CHECK(err.find("reports no GPU") != std::string::npos);
        CHECK(hg::list_gpu_devices_in(kLib, nullptr).empty());
        CHECK(open_dev(&err) == nullptr);
        CHECK(open_dev(nullptr) == nullptr);
    }
}

TEST(opencl_bad_device_index) {
    std::string err;
    CHECK(open_dev(&err, 5) == nullptr);
    CHECK(err.find("does not exist") != std::string::npos);
    CHECK(open_dev(&err, -1) == nullptr);
    CHECK(open_dev(nullptr, 9) == nullptr);
}

TEST(opencl_device_buffers_round_trip) {
    auto dev = open_dev();
    REQUIRE(dev != nullptr);
    CHECK(dev->name() == "Fake GPU 0");
    const int b = dev->create_buffer(16);
    const int z = dev->create_buffer(0);  // zero bytes still allocates something
    CHECK(b != z);
    const float in[4] = {1.5f, -2.f, 3.25f, 4.f};
    float out[4] = {0, 0, 0, 0};
    dev->write(b, in, sizeof in);
    dev->read(b, out, sizeof out);
    for (int i = 0; i < 4; ++i) CHECK(out[i] == in[i]);
    CHECK_THROWS(dev->write(99, in, sizeof in), std::runtime_error);
    CHECK_THROWS(dev->read(-1, out, sizeof out), std::runtime_error);
    dev->finish();
}

TEST(opencl_device_launches_with_every_argument_kind) {
    auto dev = open_dev();
    REQUIRE(dev != nullptr);
    const int b = dev->create_buffer(64);
    dev->launch("k_integrate", 8,
                {hg::KernelArg::buf(b), hg::KernelArg::of(3), hg::KernelArg::of(4u), hg::KernelArg::of(0.5f)});
    dev->finish();
    CHECK_THROWS(dev->launch("k_no_such_kernel", 1, {}), std::runtime_error);
    CHECK_THROWS(dev->launch("k_integrate", 1, {hg::KernelArg::buf(77)}), std::runtime_error);
#if !defined(_WIN32)
    void* h = dlopen(kLib.c_str(), RTLD_NOW);
    REQUIRE(h != nullptr);
    auto launches = reinterpret_cast<long (*)()>(dlsym(h, "fake_cl_launches"));
    auto args = reinterpret_cast<long (*)()>(dlsym(h, "fake_cl_args"));
    REQUIRE(launches != nullptr);
    CHECK(launches() >= 1);
    CHECK(args() >= 4);
    dlclose(h);
#endif
}

TEST(opencl_each_failure_mode_is_reported) {
    const char* modes[] = {"ctxfail", "queuefail", "progfail", "buildfail", "kernelfail", "bufferfail"};
    const char* texts[] = {"context", "command queue", "program", "failed to build", "kernel", "buffer"};
    for (int i = 0; i < 6; ++i) {
        Mode m(modes[i]);
        std::string err;
        auto dev = open_dev(&err);
        if (std::string(modes[i]) == "bufferfail") {
            REQUIRE(dev != nullptr);
            CHECK_THROWS(dev->create_buffer(8), std::runtime_error);
            continue;
        }
        CHECK(dev == nullptr);
        CHECK(err.find(texts[i]) != std::string::npos);
        CHECK(open_dev(nullptr) == nullptr);
    }
    Mode m("buildfail");
    std::string err;
    CHECK(open_dev(&err) == nullptr);
    CHECK(err.find("fake build log") != std::string::npos);
}

TEST(opencl_runtime_call_failures_throw) {
    {
        Mode m("writefail");
        auto dev = open_dev();
        REQUIRE(dev != nullptr);
        const int b = dev->create_buffer(8);
        char c[8] = {0};
        CHECK_THROWS(dev->write(b, c, 8), std::runtime_error);
    }
    {
        Mode m("readfail");
        auto dev = open_dev();
        const int b = dev->create_buffer(8);
        char c[8] = {0};
        CHECK_THROWS(dev->read(b, c, 8), std::runtime_error);
    }
    {
        Mode m("argfail");
        auto dev = open_dev();
        const int b = dev->create_buffer(8);
        CHECK_THROWS(dev->launch("k_bin", 1, {hg::KernelArg::buf(b)}), std::runtime_error);
        CHECK_THROWS(dev->launch("k_bin", 1, {hg::KernelArg::of(1)}), std::runtime_error);
        CHECK_THROWS(dev->launch("k_bin", 1, {hg::KernelArg::of(1u)}), std::runtime_error);
        CHECK_THROWS(dev->launch("k_bin", 1, {hg::KernelArg::of(1.f)}), std::runtime_error);
    }
    {
        Mode m("launchfail");
        auto dev = open_dev();
        CHECK_THROWS(dev->launch("k_bin", 1, {}), std::runtime_error);
    }
    {
        Mode m("finishfail");
        auto dev = open_dev();
        CHECK_THROWS(dev->finish(), std::runtime_error);
    }
}

TEST(opencl_system_loader_never_crashes) {
    // Whether or not this machine has a driver, the default loader answers cleanly.
    std::string err;
    auto devs = hg::list_gpu_devices(&err);
    if (devs.empty()) CHECK(!err.empty());
    auto dev = hg::open_opencl_device(0, &err);
    if (!dev) CHECK(!err.empty());
    CHECK(!hg::describe_gpus().empty());
    CHECK(hg::list_gpu_devices(nullptr).size() == devs.size());
}
