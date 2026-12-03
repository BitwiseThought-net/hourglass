#include "framebuffer.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace hg {

void Framebuffer::resize(int width, int height) {
    if (width < 1 || height < 1) throw std::invalid_argument("framebuffer must be at least 1x1");
    w = width;
    h = height;
    px.assign(static_cast<size_t>(w) * h * 4, 0);
}

void Framebuffer::clear(const Color& c) {
    for (size_t i = 0; i < px.size(); i += 4) {
        px[i] = static_cast<uint8_t>(c.r);
        px[i + 1] = static_cast<uint8_t>(c.g);
        px[i + 2] = static_cast<uint8_t>(c.b);
        px[i + 3] = static_cast<uint8_t>(c.a);
    }
}

namespace {
// Over operator on straight-alpha 8 bit pixels.
inline void over(uint8_t* d, int sr, int sg, int sb, double sa) {
    const double da = d[3] / 255.0;
    const double oa = sa + da * (1.0 - sa);  // sa > 0 here (callers skip empty sources), so oa > 0
    const double k = da * (1.0 - sa);
    d[0] = static_cast<uint8_t>(std::lround((sr * sa + d[0] * k) / oa));
    d[1] = static_cast<uint8_t>(std::lround((sg * sa + d[1] * k) / oa));
    d[2] = static_cast<uint8_t>(std::lround((sb * sa + d[2] * k) / oa));
    d[3] = static_cast<uint8_t>(std::lround(oa * 255.0));
}
}  // namespace

void Framebuffer::blend(int x, int y, const Color& c, double coverage) {
    if (!in_bounds(x, y)) return;
    const double a = clampd(coverage, 0.0, 1.0) * (c.a / 255.0);
    if (a <= 0.0) return;
    over(at(x, y), c.r, c.g, c.b, a);
}

void Framebuffer::composite(const Framebuffer& top) {
    if (top.w != w || top.h != h) throw std::invalid_argument("composite needs equal sizes");
    for (size_t i = 0; i < px.size(); i += 4) {
        if (top.px[i + 3] == 0) continue;
        over(&px[i], top.px[i], top.px[i + 1], top.px[i + 2], top.px[i + 3] / 255.0);
    }
}

}  // namespace hg
