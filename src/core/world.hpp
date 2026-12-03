// Builds the simulated world (geometry, grains, governor) from a config.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "config.hpp"
#include "geometry.hpp"
#include "physics.hpp"
#include "timer.hpp"

namespace hg {

struct BuildOptions {
    bool has_seed = false;  // overrides performance.seed when set
    uint64_t seed = 0;
    double now_epoch = -1;  // for timer.until; negative = system clock
};

struct World {
    Config cfg;
    std::unique_ptr<Geometry> geom;
    std::unique_ptr<Simulation> sim;
    std::unique_ptr<Governor> gov;  // timer mode only
    std::string mode;
    int n = 0;
    double radius = 0;
    double total_seconds = 0;
    bool has_until = false;
    std::string until_text;
    std::vector<std::string> notes;

    std::string describe() const;
};

std::unique_ptr<World> build_world(const Config& cfg, const BuildOptions& opts = {});

}  // namespace hg
