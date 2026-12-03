// Shared small types and helpers.
#pragma once
#include <cmath>
#include <functional>
#include <stdexcept>
#include <string>

namespace hg {

constexpr double kPi = 3.14159265358979323846;

// Thrown for any problem the user must fix (bad config value, bad date, ...).
struct ConfigError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Vec2 {
    double x = 0.0, y = 0.0;
};

// Warnings go to stderr by default; tests (or a GUI) can redirect them.
using WarnSink = std::function<void(const std::string&)>;
void set_warn_sink(WarnSink sink);  // empty function restores the stderr default
void warn(const std::string& message);

double clampd(double v, double lo, double hi);
std::string fmt_num(double v);  // compact number formatting for messages

}  // namespace hg
