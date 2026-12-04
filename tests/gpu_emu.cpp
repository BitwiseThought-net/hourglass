#include "gpu_emu.hpp"

#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <stdexcept>
#include <type_traits>
#include <utility>

// ---- OpenCL C shim (must come before the kernel source) ----
#define __kernel
#define __global
#define restrict __restrict__
namespace emu {
inline size_t& gid() {
    static size_t g = 0;
    return g;
}
}  // namespace emu
static inline int get_global_id(int) { return static_cast<int>(emu::gid()); }
static inline int atomic_inc(int* p) { return (*p)++; }
using std::fabs;
using std::floor;
using std::fmax;
using std::fmin;
using std::sqrt;

#include "../src/gpu/kernels.cl"

namespace hg_test {
namespace {

using hg::ComputeDevice;
using hg::KernelArg;

class EmuDevice : public ComputeDevice {
public:
    EmuDevice() { register_kernels(); }
    std::string name() const override { return "CPU-emulated OpenCL kernels"; }

    int create_buffer(size_t bytes) override {
        mem_.emplace_back(bytes ? bytes : 1, 0);
        return static_cast<int>(mem_.size()) - 1;
    }
    void write(int b, const void* data, size_t bytes) override {
        check(b, bytes);
        std::memcpy(mem_[static_cast<size_t>(b)].data(), data, bytes);
    }
    void read(int b, void* data, size_t bytes) override {
        check(b, bytes);
        std::memcpy(data, mem_[static_cast<size_t>(b)].data(), bytes);
    }
    void launch(const char* kernel, size_t global, const std::vector<KernelArg>& args) override {
        auto it = kernels_.find(kernel);
        if (it == kernels_.end()) throw std::runtime_error(std::string("unknown kernel ") + kernel);
        it->second(global, args);
    }
    void finish() override {}

private:
    std::vector<std::vector<unsigned char>> mem_;
    std::map<std::string, std::function<void(size_t, const std::vector<KernelArg>&)>> kernels_;

    void check(int b, size_t bytes) {
        if (b < 0 || static_cast<size_t>(b) >= mem_.size() || bytes > mem_[static_cast<size_t>(b)].size())
            throw std::runtime_error("bad buffer access");
    }

    template <class P>
    P arg(const KernelArg& a) {
        if constexpr (std::is_pointer_v<P>) {
            if (a.kind != KernelArg::Buffer) throw std::runtime_error("kernel argument must be a buffer");
            if (a.buffer < 0 || static_cast<size_t>(a.buffer) >= mem_.size())
                throw std::runtime_error("bad buffer handle");
            return reinterpret_cast<P>(mem_[static_cast<size_t>(a.buffer)].data());
        } else if constexpr (std::is_same_v<P, int>) {
            if (a.kind != KernelArg::Int) throw std::runtime_error("kernel argument must be an int");
            return a.i;
        } else if constexpr (std::is_same_v<P, unsigned>) {
            if (a.kind != KernelArg::UInt) throw std::runtime_error("kernel argument must be unsigned");
            return a.u;
        } else {
            static_assert(std::is_same_v<P, float>, "unsupported kernel parameter type");
            if (a.kind != KernelArg::Float) throw std::runtime_error("kernel argument must be a float");
            return a.f;
        }
    }

    template <class... P, size_t... I>
    void run(void (*fn)(P...), size_t global, const std::vector<KernelArg>& a,
             std::index_sequence<I...>) {
        if (a.size() != sizeof...(P)) throw std::runtime_error("wrong number of kernel arguments");
        for (size_t g = 0; g < global; ++g) {
            emu::gid() = g;
            fn(arg<P>(a[I])...);
        }
    }

    template <class... P>
    void add(const char* name, void (*fn)(P...)) {
        kernels_[name] = [this, fn](size_t global, const std::vector<KernelArg>& a) {
            run(fn, global, a, std::index_sequence_for<P...>{});
        };
    }

    void register_kernels() {
        add("k_integrate", k_integrate);
        add("k_clear_grid", k_clear_grid);
        add("k_bin", k_bin);
        add("k_pair_force", k_pair_force);
        add("k_apply_force", k_apply_force);
        add("k_pre_bounce", k_pre_bounce);
        add("k_contacts", k_contacts);
        add("k_walls", k_walls);
        add("k_safety", k_safety);
        add("k_throat", k_throat);
        add("k_finalize", k_finalize);
    }
};

}  // namespace

std::unique_ptr<hg::ComputeDevice> make_emulated_device() { return std::make_unique<EmuDevice>(); }

}  // namespace hg_test
