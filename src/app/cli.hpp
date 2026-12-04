// Command line handling.  run_cli does everything main() does, writing to the given
// streams, so the tests can drive the whole program.
#pragma once
#include <iosfwd>
#include <string>
#include <vector>

#include "platform.hpp"

namespace hg {

struct CliOptions {
    std::string config_path;
    std::string profile;     // section of a combined config file (default: its "active")
    bool list_profiles = false;
    std::vector<std::string> sets;  // "section.key=value", applied in order
    bool help = false, version = false, print_config = false, check = false, list_gpus = false;
    bool headless = false;
    bool screensaver = false;   // run as a screensaver (--screensaver or Windows /s)
    bool saver_configure = false, saver_preview = false;  // Windows /c and /p
    long ticks = -1;        // headless / bench: physics ticks to run
    long bench = -1;        // run this many ticks, print timing, exit
    std::string screenshot; // headless: write a PNG of the last frame
    bool has_seed = false;
    unsigned long long seed = 0;
};

// Throws ConfigError on a usage mistake.
CliOptions parse_cli(const std::vector<std::string>& args);
std::string usage_text();
const char* version_string();

// Runs the program.  `platform_override` replaces the SDL window (tests pass a NullPlatform).
// Returns the process exit code: 0 ok, 1 configuration or usage error, 2 runtime error.
int run_cli(const std::vector<std::string>& args, std::ostream& out, std::ostream& err,
            Platform* platform_override = nullptr);

}  // namespace hg
