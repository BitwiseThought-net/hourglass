#include <cmath>
#include <fstream>
#include <sstream>

#include "../src/gpu/gpu_physics.hpp"
#include "../src/gpu/gpu_select.hpp"
#include "../src/gpu/opencl_device.hpp"
#include "gpu_emu.hpp"
#include "test_framework.hpp"
#include "test_helpers.hpp"

using namespace hg;
using namespace hg_test;

namespace {

std::unique_ptr<World> sand(int n, std::initializer_list<const char*> extra = {}) {
    std::string count = "particles.count=" + std::to_string(n);
    Json u = Json::object();
    apply_override(u, "performance.sdf_resolution=5");
    apply_override(u, "performance.seed=5");
    apply_override(u, "mode=\"particles\"");
    apply_override(u, count);
    for (const char* o : extra) apply_override(u, o);
    return build_world(config_from_json(u));
}

void use_gpu(World& w) {
    w.sim->set_backend(std::make_shared<GpuPhysics>(make_emulated_device(), *w.sim));
}

// A device whose buffers cannot be created (simulates an out-of-memory GPU).
struct BrokenDevice : ComputeDevice {
    std::string name() const override { return "broken"; }
    int create_buffer(size_t) override { throw std::runtime_error("out of device memory"); }
    void write(int, const void*, size_t) override {}
    void read(int, void*, size_t) override {}
    void launch(const char*, size_t, const std::vector<KernelArg>&) override {}
    void finish() override {}
};

DeviceFactory emulated_factory() {
    return [](int, std::string*) { return make_emulated_device(); };
}

}  // namespace

TEST(gpu_backend_reports_its_device_name) {
    auto w = sand(100);
    use_gpu(*w);
    CHECK(w->sim->backend() != nullptr);
    CHECK(w->sim->backend()->name().find("CPU-emulated OpenCL kernels") != std::string::npos);
    CHECK(w->sim->backend()->name().find("GPU") != std::string::npos);
}

TEST(gpu_matches_the_cpu_reference_statistically) {
    auto cpu = sand(300), gpu = sand(300);
    use_gpu(*gpu);
    run(*cpu->sim, 4.0);
    run(*gpu->sim, 4.0);
    CHECK(gpu->sim->time > 3.9);
    CHECK(min_clearance(*gpu->sim) > -3.0);
    for (int i = 0; i < gpu->sim->n; ++i)
        CHECK(std::isfinite(gpu->sim->px[i]) && std::isfinite(gpu->sim->py[i]));
    CHECK(gpu->sim->counts().second > 0);
    // single precision and different contact ordering: same behaviour, not identical grains
    CHECK_NEAR(mean_y(*gpu->sim), mean_y(*cpu->sim), 40.0);
    const int a = cpu->sim->counts().second, b = gpu->sim->counts().second;
    CHECK(std::abs(a - b) < 80);
    CHECK_NEAR(kinetic(*gpu->sim) / std::max(1.0, kinetic(*cpu->sim)), 1.0, 5.0);
}

TEST(gpu_sand_settles_in_the_bottom_bulb) {
    auto w = sand(150);
    use_gpu(*w);
    run(*w->sim, 14.0);
    CHECK_EQ(w->sim->counts().first, 0);
    CHECK(min_clearance(*w->sim) > -3.0);
}

TEST(gpu_pair_forces_moisture_and_static) {
    for (const char* extra : {"physics.moisture=1", "physics.static_electricity=1"}) {
        auto w = sand(150, {extra});
        use_gpu(*w);
        run(*w->sim, 2.0);
        CHECK(min_clearance(*w->sim) > -4.0);
        for (int i = 0; i < w->sim->n; ++i) CHECK(std::isfinite(w->sim->px[i]));
    }
    auto both = sand(120, {"physics.moisture=0.5", "physics.static_electricity=0.5"});
    use_gpu(*both);
    run(*both->sim, 1.5);
    CHECK(min_clearance(*both->sim) > -4.0);
}

TEST(gpu_wet_sand_flows_slower_than_dry_sand) {
    auto dry = sand(200), wet = sand(200, {"physics.moisture=1"});
    use_gpu(*dry);
    use_gpu(*wet);
    run(*dry->sim, 3.0);
    run(*wet->sim, 3.0);
    CHECK(wet->sim->counts().second < dry->sim->counts().second);
}

TEST(gpu_restitution_toggles_the_bounce_kernels) {
    auto bouncy = sand(100, {"particle.restitution=0.9", "hourglass.neck_width=200"});
    auto dead = sand(100, {"particle.restitution=0", "hourglass.neck_width=200"});
    use_gpu(*bouncy);
    use_gpu(*dead);
    double kb = 0, kd = 0;
    for (int k = 0; k < 300; ++k) {
        bouncy->sim->step(1.0 / 60);
        dead->sim->step(1.0 / 60);
        if (k > 100) {
            kb += kinetic(*bouncy->sim);
            kd += kinetic(*dead->sim);
        }
    }
    CHECK(kb > kd);
}

TEST(gpu_choke_and_kick) {
    auto open = sand(200), choked = sand(200), kicked = sand(200);
    for (auto* w : {open.get(), choked.get(), kicked.get()}) use_gpu(*w);
    choked->sim->choke = 5000;
    kicked->sim->choke = 5000;
    kicked->sim->kick = 0.06;
    for (auto* w : {open.get(), choked.get(), kicked.get()}) run(*w->sim, 2.5);
    CHECK(choked->sim->counts().second < open->sim->counts().second);
    CHECK(min_clearance(*choked->sim) > -3.0);
    CHECK(min_clearance(*kicked->sim) > -3.0);
}

TEST(gpu_vibration_tilt_and_viscosity) {
    auto w = sand(150, {"physics.vibration.amplitude=1", "physics.vibration.axis=\"random\"",
                        "physics.viscosity=5", "physics.tilt=20"});
    use_gpu(*w);
    run(*w->sim, 1.5);
    CHECK(min_clearance(*w->sim) > -4.0);
    for (int i = 0; i < w->sim->n; ++i) CHECK(std::isfinite(w->sim->vx[i]));
}

TEST(gpu_flipping_the_glass_makes_the_sand_run_the_other_way) {
    auto w = sand(150);
    use_gpu(*w);
    run(*w->sim, 14.0);
    REQUIRE(w->sim->counts().first == 0);
    w->sim->tilt = kPi;  // glass turned over: the sand is now in the upper bulb again
    CHECK_EQ(w->sim->counts().first, 150);
    run(*w->sim, 3.0);
    CHECK(w->sim->counts().second > 0);
}

TEST(gpu_picks_up_changes_made_on_the_host) {
    auto w = sand(100);
    use_gpu(*w);
    run(*w->sim, 0.2);
    Simulation& s = *w->sim;
    for (int i = 0; i < s.n; ++i) {  // mirror the sand into the lower bulb
        s.py[i] = -std::fabs(s.py[i]);
        s.prevy[i] = s.py[i];
        s.vx[i] = s.vy[i] = 0;
    }
    s.mark_dirty();
    run(s, 0.1);
    CHECK(mean_y(s) < 0);  // the GPU saw the new positions instead of its own copy
}

TEST(gpu_rejects_a_simulation_that_outgrew_its_buffers) {
    auto small = sand(80), big = sand(160);
    GpuPhysics gp(make_emulated_device(), *small->sim);
    CHECK_THROWS_MSG(gp.step(*big->sim, 1.0 / 60), std::runtime_error, "grew beyond the GPU buffers");
}

TEST(gpu_step_with_no_grains_is_a_no_op) {
    auto w = sand(60);
    GpuPhysics gp(make_emulated_device(), *w->sim);
    w->sim->n = 0;
    gp.step(*w->sim, 1.0 / 60);
    CHECK_NEAR(w->sim->time, 0.0, 0.0);
}

TEST(gpu_failure_at_run_time_falls_back_to_the_cpu) {
    auto w = sand(100);
    Simulation& s = *w->sim;
    auto gp = std::make_shared<GpuPhysics>(make_emulated_device(), s);
    s.set_backend(gp);
    s.n = 100;
    WarnCapture cap;
    // make the backend fail: more grains than it has buffers for
    auto big = sand(200);
    s.px = big->sim->px; s.py = big->sim->py;
    s.n = 200;
    s.mark_dirty();
    s.r.resize(200); s.invm.resize(200); s.size_ratio.resize(200); s.mass.resize(200);
    s.vx.assign(200, 0); s.vy.assign(200, 0); s.prevx = s.px; s.prevy = s.py;
    for (int i = 0; i < 200; ++i) { s.r[i] = big->sim->r[i]; s.invm[i] = 1; s.size_ratio[i] = 1; s.mass[i] = 1; }
    s.step(1.0 / 60);
    CHECK(cap.contains("GPU physics failed"));
    CHECK(s.backend() == nullptr);
}

TEST(emulated_device_validates_kernel_arguments) {
    auto dev = make_emulated_device();
    const int b = dev->create_buffer(16);
    float f[4] = {1, 2, 3, 4}, back[4] = {0, 0, 0, 0};
    dev->write(b, f, sizeof f);
    dev->read(b, back, sizeof back);
    CHECK_NEAR(back[3], 4.0, 0.0);
    CHECK_THROWS_MSG(dev->write(99, f, 4), std::runtime_error, "bad buffer");
    CHECK_THROWS_MSG(dev->read(b, back, 1000), std::runtime_error, "bad buffer");
    CHECK_THROWS_MSG(dev->launch("nope", 1, {}), std::runtime_error, "unknown kernel");
    CHECK_THROWS_MSG(dev->launch("k_clear_grid", 1, {}), std::runtime_error, "wrong number");
    CHECK_THROWS_MSG(dev->launch("k_clear_grid", 1, {KernelArg::of(1), KernelArg::of(1)}),
                     std::runtime_error, "must be a buffer");
    CHECK_THROWS_MSG(dev->launch("k_clear_grid", 1, {KernelArg::buf(b), KernelArg::of(1.5f)}),
                     std::runtime_error, "must be an int");
    CHECK_THROWS_MSG(dev->launch("k_clear_grid", 1, {KernelArg::buf(77), KernelArg::of(1)}),
                     std::runtime_error, "bad buffer handle");
    dev->finish();
}

// ------------------------------------------------------------------ selection policy
TEST(gpu_select_off_and_small_counts_stay_on_the_cpu) {
    auto w = sand(100);
    GpuCfg cfg;
    cfg.physics = "off";
    CHECK(attach_gpu_physics(*w->sim, cfg, emulated_factory()).find("gpu.physics is off") != std::string::npos);
    CHECK(w->sim->backend() == nullptr);
    cfg.physics = "auto";
    cfg.min_particles = 500;
    const std::string why = attach_gpu_physics(*w->sim, cfg, emulated_factory());
    CHECK(why.find("below gpu.min_particles 500") != std::string::npos);
    CHECK(w->sim->backend() == nullptr);
}

TEST(gpu_select_auto_uses_a_device_when_the_scene_is_big_enough) {
    auto w = sand(100);
    GpuCfg cfg;
    cfg.physics = "auto";
    cfg.min_particles = 50;
    const std::string name = attach_gpu_physics(*w->sim, cfg, emulated_factory());
    CHECK(name.find("GPU") != std::string::npos);
    CHECK(w->sim->backend() != nullptr);
    cfg.physics = "on";
    cfg.min_particles = 100000;  // "on" ignores the size threshold
    auto w2 = sand(60);
    CHECK(attach_gpu_physics(*w2->sim, cfg, emulated_factory()).find("GPU") != std::string::npos);
}

TEST(gpu_select_falls_back_or_fails_depending_on_the_mode) {
    GpuCfg cfg;
    cfg.min_particles = 0;
    DeviceFactory none = [](int, std::string* e) -> std::unique_ptr<ComputeDevice> {
        if (e) *e = "no such device";
        return nullptr;
    };
    auto w = sand(80);
    cfg.physics = "auto";
    CHECK(attach_gpu_physics(*w->sim, cfg, none).find("CPU (no usable GPU: no such device)") != std::string::npos);
    CHECK(w->sim->backend() == nullptr);
    cfg.physics = "on";
    CHECK_THROWS_MSG(attach_gpu_physics(*w->sim, cfg, none), ConfigError, "no GPU could be used: no such device");

    // a device that opens but cannot allocate: same policy
    DeviceFactory broken = [](int, std::string*) -> std::unique_ptr<ComputeDevice> {
        return std::make_unique<BrokenDevice>();
    };
    cfg.physics = "auto";
    CHECK(attach_gpu_physics(*w->sim, cfg, broken).find("out of device memory") != std::string::npos);
    cfg.physics = "on";
    CHECK_THROWS_MSG(attach_gpu_physics(*w->sim, cfg, broken), ConfigError, "out of device memory");
}

TEST(gpu_select_passes_the_device_index_to_the_factory) {
    auto w = sand(80);
    GpuCfg cfg;
    cfg.min_particles = 0;
    cfg.device = 3;
    int seen = -1;
    DeviceFactory f = [&](int idx, std::string*) { seen = idx; return make_emulated_device(); };
    attach_gpu_physics(*w->sim, cfg, f);
    CHECK_EQ(seen, 3);
}

// ------------------------------------------------------------------ real driver (if any)
TEST(opencl_default_factory_never_throws_and_reports_a_reason) {
    auto w = sand(100);
    GpuCfg cfg;
    cfg.physics = "auto";
    cfg.min_particles = 0;
    const std::string r = attach_gpu_physics(*w->sim, cfg);  // real OpenCL: GPU or a CPU fallback
    CHECK(r.rfind("CPU (no usable GPU:", 0) == 0 || r.find("GPU") != std::string::npos || r.find("CPU") == 0);
    if (w->sim->backend()) run(*w->sim, 0.5);  // a real GPU, if present, must actually work
    CHECK(min_clearance(*w->sim) > -3.0);
}

TEST(opencl_listing_and_bad_index) {
    std::string err;
    const auto devs = list_gpu_devices(&err);
    const std::string text = describe_gpus();
    if (devs.empty()) {
        CHECK(!err.empty());
        CHECK(text.find("No OpenCL GPU found") == 0);
    } else {
        CHECK(text.find("gpu.device 0:") != std::string::npos);
        CHECK(!devs[0].name.empty());
    }
    std::string err2;
    CHECK(open_opencl_device(9999, &err2) == nullptr);
    CHECK(!err2.empty());
    CHECK(open_opencl_device(-1, nullptr) == nullptr);
    CHECK(list_gpu_devices(nullptr).size() == devs.size());
}

TEST(opencl_kernel_source_is_the_kernel_file) {
    const std::string embedded = kernel_source();
    CHECK(embedded.find("k_integrate") != std::string::npos);
    CHECK(embedded.find("k_finalize") != std::string::npos);
    std::ifstream f(std::string(HG_SOURCE_DIR) + "/src/gpu/kernels.cl");
    REQUIRE(static_cast<bool>(f));
    std::stringstream ss;
    ss << f.rdbuf();
    CHECK_EQ(embedded, ss.str());
}
