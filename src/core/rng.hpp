// Small, fast, seedable random number generator (xoshiro256**).
#pragma once
#include <cstdint>

namespace hg {

class Rng {
public:
    explicit Rng(uint64_t seed = 0x9E3779B97F4A7C15ULL);
    uint64_t next();
    double uniform();                      // [0, 1)
    double uniform(double lo, double hi);  // [lo, hi)
    double normal();                       // mean 0, sd 1

private:
    uint64_t s_[4];
};

}  // namespace hg
