#include "cli.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>

#include "../gpu/gpu_select.hpp"
#include "../render/png.hpp"
#include "app.hpp"
#include "null_platform.hpp"
#include "sdl_platform.hpp"

namespace hg {

const char* version_string() { return "hourglass 1.0.0"; }

std::string usage_text() {
    return R"(hourglass: a 2D hourglass sand simulation

usage: hourglass [config.json] [options]

  -c, --config FILE      JSON configuration (every setting is optional)
  -s, --set KEY=VALUE    override one setting, e.g. --set physics.moisture=0.4
                         (repeatable; VALUE is JSON, bare words are text)
      --mode MODE        timer or particles
      --duration TEXT    timer length, e.g. 90s, 5m, 1h30m, 01:30:00
      --until DATETIME   timer end, e.g. "2030-01-01 18:30:00" (local time)
      --particles N      grain count (particles mode)
      --seed N           random seed (repeatable runs)
      --gpu MODE         GPU physics: auto, on or off
      --gpu-render MODE  GPU drawing: auto, on or off
  -p, --profile NAME     use this section of a combined config file (default: its "active")
      --list-profiles    list the sections of the config file, then exit
      --list-gpus        show the GPUs OpenCL can use, then exit
      --print-config     print the complete effective configuration, then exit
      --check            build the world, print what would run, then exit
      --headless         no window: simulate, optionally save a screenshot
      --ticks N          headless: number of 1/60 s physics ticks to run
      --seconds S        headless: simulated seconds to run
      --screenshot FILE  headless: write the last frame as a PNG
      --bench N          time N physics ticks, print the speed, then exit
  -h, --help             this text
      --version          version number

keys in the window: Space pause, F flip, R reset, H hud, Left/Right tilt,
F11 fullscreen, Esc or Q quit.
)";
}

namespace {

// Joins `--flag value` pairs; accepts both `--flag value` and `--flag=value`.
bool take_value(const std::vector<std::string>& args, size_t& i, const std::string& name,
                std::string& value) {
    const std::string& a = args[i];
    if (a == name) {
        if (i + 1 >= args.size()) throw ConfigError("option " + name + " needs a value");
        value = args[++i];
        return true;
    }
    if (a.compare(0, name.size() + 1, name + "=") == 0) {
        value = a.substr(name.size() + 1);
        return true;
    }
    return false;
}

long parse_long(const std::string& text, const std::string& name) {
    char* end = nullptr;
    const long v = std::strtol(text.c_str(), &end, 10);
    if (text.empty() || *end != '\0' || v < 0) throw ConfigError(name + " needs a whole number, got '" + text + "'");
    return v;
}

}  // namespace

CliOptions parse_cli(const std::vector<std::string>& args) {
    CliOptions o;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        std::string v;
        if (a == "-h" || a == "--help") o.help = true;
        else if (a == "--version") o.version = true;
        else if (a == "--print-config") o.print_config = true;
        else if (a == "--check") o.check = true;
        else if (a == "--list-gpus") o.list_gpus = true;
        else if (a == "--list-profiles") o.list_profiles = true;
        else if (a == "-p") {
            if (i + 1 >= args.size()) throw ConfigError("option -p needs a value");
            o.profile = args[++i];
        } else if (take_value(args, i, "--profile", v)) o.profile = v;
        else if (a == "--headless") o.headless = true;
        else if (a == "-c" || take_value(args, i, "--config", v)) {
            if (a == "-c") {
                if (i + 1 >= args.size()) throw ConfigError("option -c needs a value");
                v = args[++i];
            }
            o.config_path = v;
        } else if (a == "-s" || take_value(args, i, "--set", v)) {
            if (a == "-s") {
                if (i + 1 >= args.size()) throw ConfigError("option -s needs a value");
                v = args[++i];
            }
            o.sets.push_back(v);
        } else if (take_value(args, i, "--mode", v)) o.sets.push_back("mode=\"" + v + "\"");
        else if (take_value(args, i, "--duration", v)) {
            o.sets.push_back("timer.duration=\"" + v + "\"");
            o.sets.push_back("mode=\"timer\"");
        } else if (take_value(args, i, "--until", v)) {
            o.sets.push_back("timer.until=\"" + v + "\"");
            o.sets.push_back("mode=\"timer\"");
        } else if (take_value(args, i, "--particles", v)) {
            o.sets.push_back("particles.count=" + std::to_string(parse_long(v, "--particles")));
            o.sets.push_back("mode=\"particles\"");
        } else if (take_value(args, i, "--seed", v)) {
            o.has_seed = true;
            o.seed = static_cast<unsigned long long>(parse_long(v, "--seed"));
        } else if (take_value(args, i, "--gpu", v)) o.sets.push_back("gpu.physics=\"" + v + "\"");
        else if (take_value(args, i, "--gpu-render", v)) o.sets.push_back("gpu.render=\"" + v + "\"");
        else if (take_value(args, i, "--ticks", v)) o.ticks = parse_long(v, "--ticks");
        else if (take_value(args, i, "--seconds", v)) o.ticks = parse_long(v, "--seconds") * 60;
        else if (take_value(args, i, "--screenshot", v)) o.screenshot = v;
        else if (take_value(args, i, "--bench", v)) o.bench = parse_long(v, "--bench");
        else if (!a.empty() && a[0] == '-') throw ConfigError("unknown option '" + a + "' (try --help)");
        else if (o.config_path.empty()) o.config_path = a;
        else throw ConfigError("unexpected argument '" + a + "'");
    }
    return o;
}

namespace {

std::string physics_label(const std::string& s) { return s; }

}  // namespace

int run_cli(const std::vector<std::string>& args, std::ostream& out, std::ostream& err,
            Platform* platform_override) {
    try {
        const CliOptions o = parse_cli(args);
        if (o.help) {
            out << usage_text();
            return 0;
        }
        if (o.version) {
            out << version_string() << "\n";
            return 0;
        }
        if (o.list_gpus) {
            out << describe_gpus();
            return 0;
        }

        Json user = Json::object();
        if (!o.config_path.empty()) {
            const Json file = read_config_json(o.config_path);
            if (o.list_profiles) {
                const std::string* active = nullptr;
                const Json* a = file.find("active");
                if (a && a->is_string()) active = &a->as_string();
                for (const std::string& n : profile_names(file))
                    out << (active && *active == n ? "* " : "  ") << n << "\n";
                return 0;
            }
            user = select_profile(file, o.profile);
        } else if (o.list_profiles || !o.profile.empty()) {
            throw ConfigError("--profile and --list-profiles need a config file");
        }
        for (const std::string& s : o.sets) apply_override(user, s);
        const Config cfg = config_from_json(user);
        if (o.print_config) {
            out << cfg.merged.dump(2) << "\n";
            return 0;
        }

        BuildOptions bo;
        bo.has_seed = o.has_seed;
        bo.seed = o.seed;
        WorldFactory factory = [&]() {
            std::unique_ptr<World> w = build_world(cfg, bo);
            std::string phys = attach_gpu_physics(*w->sim, cfg.gpu);
            return std::make_pair(std::move(w), physics_label(phys));
        };

        if (o.check) {
            auto made = factory();
            out << made.first->describe() << "\nphysics         : " << made.second << "\n";
            return 0;
        }

        if (o.bench >= 0) {
            auto made = factory();
            World& w = *made.first;
            out << w.describe() << "\n";
            out << "physics         : " << made.second << "\n";
            const double dt = 1.0 / 60.0;
            if (w.gov) w.gov->start_run(w.sim->counts().first, w.sim->n);
            const auto t0 = std::chrono::steady_clock::now();
            for (long i = 0; i < o.bench; ++i) {
                w.sim->step(dt);
                if (w.gov) w.gov->update(dt, w.sim->counts().first);
            }
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            const double rate = secs > 0 ? static_cast<double>(o.bench) / secs : 0.0;
            char buf[160];
            std::snprintf(buf, sizeof buf, "benchmark       : %ld ticks in %.2f s = %.1f ticks/s (%.1fx real time)\n",
                          o.bench, secs, rate, rate / 60.0);
            out << buf;
            return 0;
        }

        AppOptions ao;
        ao.render_mode = cfg.gpu.render;
        if (o.headless) {
            NullPlatform null_platform;
            Platform& platform = platform_override ? *platform_override : null_platform;
            App app(factory, platform, ao);
            out << app.world().describe() << "\nphysics         : " << app.physics_name() << "\n";
            long ticks = o.ticks;
            if (ticks < 0) ticks = app.world().gov ? 60L * 60 * 20 : 600;
            for (long i = 0; i < ticks; ++i) {
                app.tick(ao.physics_dt);
                if (o.ticks < 0 && app.state() == App::State::Finished) break;
            }
            char buf[160];
            const auto c = app.world().sim->counts();
            std::snprintf(buf, sizeof buf, "ran %ld ticks (%.1f s simulated); grains above %d, below %d\n", app.ticks(),
                          static_cast<double>(app.ticks()) * ao.physics_dt, c.first, c.second);
            out << buf;
            if (!o.screenshot.empty()) {
                Framebuffer fb;
                app.render_software(fb);
                if (!write_png(o.screenshot, fb)) {
                    err << "[hourglass] error: cannot write '" << o.screenshot << "'\n";
                    return 2;
                }
                out << "wrote " << o.screenshot << "\n";
            }
            return 0;
        }

        std::unique_ptr<Platform> sdl;
        if (!platform_override) {
            sdl = make_sdl_platform();
            if (!sdl) {
                err << "[hourglass] error: this build has no window support (SDL2 was not found when it was "
                       "built). Rebuild with SDL2 installed, or use --headless.\n";
                return 2;
            }
        }
        Platform& platform = platform_override ? *platform_override : *sdl;
        App app(factory, platform, ao);
        out << app.world().describe() << "\nphysics         : " << app.physics_name() << "\n";
        out.flush();
        const int rc = app.run();
        if (rc != 0 && !app.error().empty()) err << "[hourglass] error: " << app.error() << "\n";
        return rc;
    } catch (const ConfigError& e) {
        err << "[hourglass] error: " << e.what() << "\n";
        return 1;
    } catch (const std::exception& e) {
        err << "[hourglass] error: " << e.what() << "\n";
        return 2;
    }
}

}  // namespace hg
