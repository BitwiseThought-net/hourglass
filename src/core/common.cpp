#include "common.hpp"

#include <cstdio>
#include <iostream>

namespace hg {

namespace {
WarnSink& sink() {
    static WarnSink s;
    return s;
}
}  // namespace

void set_warn_sink(WarnSink s) { sink() = std::move(s); }

void warn(const std::string& message) {
    if (sink()) {
        sink()(message);
    } else {
        std::cerr << "[hourglass] warning: " << message << std::endl;
    }
}

double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

std::string fmt_num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.10g", v);
    return buf;
}

}  // namespace hg
