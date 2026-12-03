// RGBA8 pixel buffer (bytes in memory are R, G, B, A, straight alpha).
#pragma once
#include <cstdint>
#include <vector>

#include "../core/config.hpp"

namespace hg {

struct Framebuffer {
    int w = 0, h = 0;
    std::vector<uint8_t> px;

    Framebuffer() = default;
    Framebuffer(int width, int height) { resize(width, height); }
    void resize(int width, int height);
    void clear(const Color& c);  // transparent when c.a == 0
    uint8_t* at(int x, int y) { return &px[(static_cast<size_t>(y) * w + x) * 4]; }
    const uint8_t* at(int x, int y) const { return &px[(static_cast<size_t>(y) * w + x) * 4]; }
    bool in_bounds(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }

    // Source-over blend of colour c with extra coverage in [0,1] onto pixel (x, y).
    void blend(int x, int y, const Color& c, double coverage);
    // Draw `top` over this buffer (same size required).
    void composite(const Framebuffer& top);
};

}  // namespace hg
