#include "cli.hpp"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>

#include "../gpu/gpu_select.hpp"
#include "../render/png.hpp"
#include "app.hpp"
#include "null_platform.hpp"
#include "screensaver.hpp"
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
      --screensaver      run as a screensaver: fullscreen, any key or mouse movement ends it
                         (Windows also passes /s, /c and /p). Without -c it looks for
                         $HOURGLASS_CONFIG, the per-user config, then config.json beside the
                         program. A top-level "screensaver" key in the file picks the section.
      --list-gpus        show the GPUs OpenCL can use, then exit
      --print-config     print the complete effective configuration, then exit
      --check            build the world, print what would run, then exit
      --headless         no window: simulate, optionally save a screenshot
      --ticks N          number of 1/60 s physics ticks to run (headless, or then quit a window)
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
    errno = 0;
    const long v = std::strtol(text.c_str(), &end, 10);
    if (text.empty() || *end != '\0' || v < 0 || errno == ERANGE || v > 1000000000L)
        throw ConfigError(name + " needs a whole number from 0 to 1000000000, got '" + text + "'");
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
        else if (a == "--screensaver") o.screensaver = true;
        else if (parse_saver_request(a) != SaverRequest::None) {
            const SaverRequest r = parse_saver_request(a);
            if (r == SaverRequest::Run) o.screensaver = true;
            if (r == SaverRequest::Configure) o.saver_configure = true;
            if (r == SaverRequest::Preview) o.saver_preview = true;
            if (i + 1 < args.size() && is_window_handle_arg(args[i + 1])) ++i;  // "/p 12345"
        }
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

        if (o.saver_preview) return 0;  // Windows asks for a tiny preview; we simply show nothing
        if (o.saver_configure) {
            // The settings are the config file: make sure a per-user copy exists and open it.
            const std::string path = ensure_user_config(user_config_dir(), find_saver_config());
            if (path.empty()) {
                err << "[hourglass] error: no config.json found to edit (expected beside the program)\n";
                return 1;
            }
            out << "config: " << path << "\n";
            open_in_editor(path);
            return 0;
        }

        std::string config_path = o.config_path;
        std::string profile = o.profile;
        if (o.screensaver && config_path.empty()) config_path = find_saver_config();

        // Picks the section of a combined file (or takes a flat file whole) and applies --set overrides.
        // Used for the first load and again whenever the file changes while the program runs.
        auto resolve = [&](const Json& file) {
            std::string prof = profile;
            if (o.screensaver && prof.empty()) {
                const Json* s = file.find("screensaver");  // optional: which section the saver runs
                if (s && s->is_string()) prof = s->as_string();
            }
            Json u = select_profile(file, prof);
            for (const std::string& s : o.sets) apply_override(u, s);
            return u;
        };

        Json user = Json::object();
        if (!config_path.empty()) {
            const Json file = read_config_json(config_path);
            if (o.list_profiles) {
                const std::string* active = nullptr;
                const Json* a = file.find("active");
                if (a && a->is_string()) active = &a->as_string();
                for (const std::string& n : profile_names(file))
                    out << (active && *active == n ? "* " : "  ") << n << "\n";
                return 0;
            }
            user = resolve(file);
        } else {
            if (o.list_profiles || !o.profile.empty())
                throw ConfigError("--profile and --list-profiles need a config file");
            for (const std::string& s : o.sets) apply_override(user, s);
        }
        Config cfg = config_from_json(user);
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
        if (!config_path.empty()) {
            // Watch the file: a saved change is re-read and applied to the running window.  A file that
            // no longer parses is reported and the settings in use are kept.
            ao.watch.path = config_path;
            ao.watch.reload = [&cfg, config_path, resolve](std::string* why) {
                try {
                    cfg = config_from_json(resolve(read_config_json(config_path)));
                    return true;
                } catch (const std::exception& e) {
                    if (why) *why = e.what();
                    return false;
                }
            };
        }
        ao.render_mode = cfg.gpu.render;
        ao.max_ticks = o.ticks;  // --ticks also bounds a windowed run (used by the CI smoke tests)
        if (o.screensaver) {
            ao.screensaver = true;
            const std::string host = embedded_window_id();
            if (!host.empty()) {
                ao.embedded = true;
                adopt_embedded_window(host);
            }
        }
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
