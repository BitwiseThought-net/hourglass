#include <cstdio>
#include <fstream>
#include <sstream>

#include "../src/app/cli.hpp"
#include "../src/app/null_platform.hpp"
#include "../src/app/sdl_platform.hpp"
#include "test_framework.hpp"

using namespace hg;

namespace {
struct Result {
    int code;
    std::string out, err;
};
Result cli(std::vector<std::string> args, Platform* platform = nullptr) {
    std::ostringstream o, e;
    const int code = run_cli(args, o, e, platform);
    return {code, o.str(), e.str()};
}
std::string write_file(const std::string& name, const std::string& text) {
    const std::string path = "hg_test_" + name;
    std::ofstream(path, std::ios::binary) << text;
    return path;
}
// Settings that keep every CLI test fast.
const std::vector<std::string> kFast = {"-s", "performance.sdf_resolution=5", "-s", "performance.seed=3",
                                        "-s", "gpu.physics=\"off\"", "-s", "display.width=320",
                                        "-s", "display.height=360"};
std::vector<std::string> with_fast(std::vector<std::string> args) {
    args.insert(args.end(), kFast.begin(), kFast.end());
    return args;
}
}  // namespace

TEST(cli_parses_every_option) {
    CliOptions o = parse_cli({"cfg.json", "-s", "a.b=1", "--set", "c.d=2", "--set=e.f=3", "--mode", "particles",
                              "--seed", "42", "--gpu", "off", "--gpu-render=on", "--ticks", "120",
                              "--screenshot", "x.png", "--bench", "5", "--headless", "--check",
                              "--print-config", "--list-gpus", "--help", "--version"});
    CHECK_EQ(o.config_path, std::string("cfg.json"));
    CHECK(o.has_seed);
    CHECK_EQ(o.seed, 42ULL);
    CHECK_EQ(o.ticks, 120L);
    CHECK_EQ(o.bench, 5L);
    CHECK_EQ(o.screenshot, std::string("x.png"));
    CHECK(o.headless && o.check && o.print_config && o.list_gpus && o.help && o.version);
    REQUIRE(o.sets.size() == 6);
    CHECK_EQ(o.sets[0], std::string("a.b=1"));
    CHECK_EQ(o.sets[2], std::string("e.f=3"));
    CHECK_EQ(o.sets[3], std::string("mode=\"particles\""));
    CHECK_EQ(o.sets[4], std::string("gpu.physics=\"off\""));
    CHECK_EQ(o.sets[5], std::string("gpu.render=\"on\""));
}

TEST(cli_shortcuts_imply_the_mode) {
    CliOptions d = parse_cli({"--duration", "90s"});
    CHECK_EQ(d.sets[0], std::string("timer.duration=\"90s\""));
    CHECK_EQ(d.sets[1], std::string("mode=\"timer\""));
    CliOptions u = parse_cli({"--until=2031-01-01 10:00:00"});
    CHECK_EQ(u.sets[0], std::string("timer.until=\"2031-01-01 10:00:00\""));
    CHECK_EQ(u.sets[1], std::string("mode=\"timer\""));
    CliOptions p = parse_cli({"--particles", "500"});
    CHECK_EQ(p.sets[0], std::string("particles.count=500"));
    CHECK_EQ(p.sets[1], std::string("mode=\"particles\""));
    CliOptions s = parse_cli({"--seconds", "3", "-c", "x.json"});
    CHECK_EQ(s.ticks, 180L);
    CHECK_EQ(s.config_path, std::string("x.json"));
    CliOptions c = parse_cli({"--config", "y.json"});
    CHECK_EQ(c.config_path, std::string("y.json"));
    CliOptions e = parse_cli({"--config=z.json"});
    CHECK_EQ(e.config_path, std::string("z.json"));
}

TEST(cli_parse_errors) {
    CHECK_THROWS_MSG(parse_cli({"--bogus"}), ConfigError, "unknown option '--bogus'");
    CHECK_THROWS_MSG(parse_cli({"a.json", "b.json"}), ConfigError, "unexpected argument 'b.json'");
    CHECK_THROWS_MSG(parse_cli({"--mode"}), ConfigError, "--mode needs a value");
    CHECK_THROWS_MSG(parse_cli({"-c"}), ConfigError, "-c needs a value");
    CHECK_THROWS_MSG(parse_cli({"-s"}), ConfigError, "-s needs a value");
    CHECK_THROWS_MSG(parse_cli({"--particles", "many"}), ConfigError, "whole number");
    CHECK_THROWS_MSG(parse_cli({"--ticks", "-4"}), ConfigError, "whole number");
    CHECK_THROWS_MSG(parse_cli({"--seed", ""}), ConfigError, "whole number");
    CHECK_THROWS_MSG(parse_cli({"--ticks"}), ConfigError, "needs a value");
}

TEST(cli_help_and_version) {
    Result h = cli({"--help"});
    CHECK_EQ(h.code, 0);
    CHECK(h.out.find("usage: hourglass") != std::string::npos);
    CHECK(h.out.find("--print-config") != std::string::npos);
    CHECK_EQ(cli({"-h"}).out, h.out);
    Result v = cli({"--version"});
    CHECK_EQ(v.code, 0);
    CHECK(v.out.find(version_string()) != std::string::npos);
    CHECK(usage_text().find("--gpu MODE") != std::string::npos);
}

TEST(cli_list_gpus_always_succeeds) {
    Result r = cli({"--list-gpus"});
    CHECK_EQ(r.code, 0);
    CHECK(r.out.find("OpenCL") != std::string::npos || r.out.find("gpu.device") != std::string::npos);
}

TEST(cli_print_config_shows_the_effective_settings) {
    const std::string path = write_file("pc.json", "{\"physics\": {\"moisture\": 0.25}}");
    Result r = cli({path, "--print-config", "-s", "display.title=Demo"});
    CHECK_EQ(r.code, 0);
    Json j = Json::parse(r.out);
    CHECK_NEAR(j.find("physics")->find("moisture")->as_number(), 0.25, 0.0);
    CHECK_EQ(j.find("display")->find("title")->as_string(), std::string("Demo"));
    CHECK(j.find("gpu") != nullptr);
    std::remove(path.c_str());
}

TEST(cli_check_describes_the_world_without_running_it) {
    Result r = cli(with_fast({"--duration", "20s", "--check"}));
    CHECK_EQ(r.code, 0);
    CHECK(r.out.find("mode            : timer") != std::string::npos);
    CHECK(r.out.find("00:00:20") != std::string::npos);
    CHECK(r.out.find("physics         : CPU (gpu.physics is off)") != std::string::npos);
    Result p = cli(with_fast({"--particles", "150", "--check"}));
    CHECK(p.out.find("grains          : 150") != std::string::npos);
}

TEST(cli_errors_use_the_right_exit_codes) {
    Result bad = cli({"--bogus"});
    CHECK_EQ(bad.code, 1);
    CHECK(bad.err.find("[hourglass] error:") != std::string::npos);
    Result missing = cli({"hg_test_not_there.json"});
    CHECK_EQ(missing.code, 1);
    CHECK(missing.err.find("cannot read config file") != std::string::npos);
    const std::string badjson = write_file("bad.json", "{ nope");
    Result bj = cli({badjson, "--check"});
    CHECK_EQ(bj.code, 1);
    CHECK(bj.err.find("not valid JSON") != std::string::npos);
    std::remove(badjson.c_str());
    Result badval = cli({"-s", "physics.gravity=\"x\"", "--check"});
    CHECK_EQ(badval.code, 1);
    // an exception that is not a ConfigError is an internal error (exit 2): a window that was asked for
    // but cannot be written is reported as such, and std exceptions are caught too
    Result nofit = cli(with_fast({"--particles", "50", "-s", "particle.size=200", "--check"}));
    CHECK_EQ(nofit.code, 1);
    CHECK(nofit.err.find("no grains fit") != std::string::npos);
}

TEST(cli_gpu_on_without_a_gpu_is_a_clear_error) {
    Result r = cli({"--gpu", "on", "--check", "-s", "performance.sdf_resolution=5"});
    if (r.code != 0) {  // machines without OpenCL: the message says why
        CHECK_EQ(r.code, 1);
        CHECK(r.err.find("gpu.physics is \"on\" but no GPU could be used") != std::string::npos);
    } else {
        CHECK(r.out.find("GPU") != std::string::npos);  // a real GPU was found and used
    }
}

TEST(cli_bench_reports_speed) {
    Result r = cli(with_fast({"--particles", "100", "--bench", "20"}));
    CHECK_EQ(r.code, 0);
    CHECK(r.out.find("benchmark       : 20 ticks") != std::string::npos);
    CHECK(r.out.find("real time") != std::string::npos);
    Result t = cli(with_fast({"--duration", "10s", "--bench", "10"}));  // timer mode runs the governor too
    CHECK_EQ(t.code, 0);
}

TEST(cli_headless_particles_writes_a_screenshot) {
    const std::string png = "hg_test_headless.png";
    Result r = cli(with_fast({"--particles", "120", "--headless", "--ticks", "60", "--screenshot", png}));
    CHECK_EQ(r.code, 0);
    CHECK(r.out.find("ran 60 ticks (1.0 s simulated)") != std::string::npos);
    CHECK(r.out.find("wrote " + png) != std::string::npos);
    std::ifstream f(png, std::ios::binary);
    char sig[4] = {0, 0, 0, 0};
    f.read(sig, 4);
    CHECK_EQ(std::string(sig + 1, 3), std::string("PNG"));
    f.close();
    std::remove(png.c_str());

    Result bad = cli(with_fast({"--particles", "60", "--headless", "--ticks", "5", "--screenshot",
                                "/nonexistent_dir_for_hourglass/x.png"}));
    CHECK_EQ(bad.code, 2);
    CHECK(bad.err.find("cannot write") != std::string::npos);
}

TEST(cli_headless_runs_particles_for_600_ticks_by_default_and_timers_to_the_end) {
    Result p = cli(with_fast({"--particles", "60", "--headless"}));
    CHECK_EQ(p.code, 0);
    CHECK(p.out.find("ran 600 ticks") != std::string::npos);
    Result t = cli(with_fast({"--duration", "3s", "-s", "timer.min_grains=60", "--headless"}));
    CHECK_EQ(t.code, 0);
    CHECK(t.out.find("grains above 0") != std::string::npos);  // ran until the timer finished
}

TEST(cli_window_mode_runs_through_a_supplied_platform) {
    NullPlatform p;
    p.at_poll(30, Event::quit());
    Result r = cli(with_fast({"--particles", "80"}), &p);
    CHECK_EQ(r.code, 0);
    CHECK(r.out.find("grains          : 80") != std::string::npos);
    CHECK(p.presented > 5);
    NullPlatform headless_p;
    Result h = cli(with_fast({"--particles", "60", "--headless", "--ticks", "10"}), &headless_p);
    CHECK_EQ(h.code, 0);
    CHECK_EQ(headless_p.presented, 0L);  // the supplied platform is only used for rendering
    NullPlatform dead;
    dead.fail_open = true;
    Result f = cli(with_fast({"--particles", "60"}), &dead);
    CHECK_EQ(f.code, 2);
    CHECK(f.err.find("cannot open the window: scripted open failure") != std::string::npos);
}

#ifndef HOURGLASS_WITH_SDL
TEST(cli_without_sdl_explains_how_to_get_a_window) {
    CHECK(!built_with_sdl());
    Result r = cli(with_fast({"--particles", "60"}));
    CHECK_EQ(r.code, 2);
    CHECK(r.err.find("no window support") != std::string::npos);
    CHECK(make_sdl_platform() == nullptr);
}
#else
TEST(cli_with_sdl_reports_it) { CHECK(built_with_sdl()); }
#endif

namespace {
const char* kCombined =
    "{\"active\": \"two\", \"display\": {\"title\": \"Shared\"},"
    " \"one\": {\"mode\": \"particles\", \"particles\": {\"count\": 80}},"
    " \"two\": {\"mode\": \"particles\", \"particles\": {\"count\": 90}}}";
}

TEST(cli_selects_a_section_of_a_combined_file) {
    const std::string path = write_file("combined.json", kCombined);
    Result r = cli({path, "--print-config"});
    CHECK_EQ(r.code, 0);
    Json j = Json::parse(r.out);
    CHECK_EQ(static_cast<int>(j.find("particles")->find("count")->as_number()), 90);
    CHECK_EQ(j.find("display")->find("title")->as_string(), std::string("Shared"));
    r = cli({"-c", path, "-p", "one", "--print-config"});
    CHECK_EQ(static_cast<int>(Json::parse(r.out).find("particles")->find("count")->as_number()), 80);
    r = cli({"-c", path, "--profile=one", "--print-config"});
    CHECK_EQ(static_cast<int>(Json::parse(r.out).find("particles")->find("count")->as_number()), 80);
    r = cli({"-c", path, "--list-profiles"});
    CHECK_EQ(r.code, 0);
    CHECK(r.out.find("  one\n") != std::string::npos);
    CHECK(r.out.find("* two\n") != std::string::npos);
    r = cli({"-c", path, "-p", "missing", "--check"});
    CHECK_EQ(r.code, 1);
    CHECK(r.err.find("available: one, two") != std::string::npos);
    std::remove(path.c_str());
}

TEST(cli_profile_options_need_a_file_and_a_value) {
    CHECK_EQ(cli({"--list-profiles"}).code, 1);
    CHECK_EQ(cli({"-p", "x"}).code, 1);
    CHECK_EQ(cli({"-p"}).code, 1);
    // a flat file listed as profiles prints nothing but succeeds
    const std::string path = write_file("flat.json", "{\"mode\": \"particles\"}");
    Result r = cli({path, "--list-profiles"});
    CHECK_EQ(r.code, 0);
    CHECK(r.out.empty());
    std::remove(path.c_str());
}

TEST(cli_rejects_overflowing_numbers) {
    CHECK_EQ(cli({"--ticks", "99999999999999999999"}).code, 1);
    CHECK_EQ(cli({"--seconds", "2000000000"}).code, 1);
    CHECK_EQ(cli({"--particles", "-5"}).code, 1);
}

namespace {
// Rewrites a file after a given number of polls, like an editor saving while the window runs.
struct EditingPlatform : NullPlatform {
    std::string path, first, second;
    long at = 0;
    std::vector<Event> poll() override {
        if (polls + 1 == at) std::ofstream(path, std::ios::binary | std::ios::trunc) << second;
        return NullPlatform::poll();
    }
};
}  // namespace

TEST(cli_applies_config_edits_while_running) {
    const std::string good_a = R"({"display":{"title":"AAA"},"performance":{"sdf_resolution":5,"seed":3},"gpu":{"physics":"off"},"timer":{"duration":"3s","min_grains":60}})";
    const std::string good_b = R"({"display":{"title":"BBB"},"performance":{"sdf_resolution":5,"seed":3},"gpu":{"physics":"off"},"timer":{"duration":"3s","min_grains":60}})";
    const std::string path = write_file("live.json", good_a);
    EditingPlatform p;
    p.path = path;
    p.second = good_b;
    p.at = 20;
    Result r = cli({path, "--ticks", "120"}, &p);
    CHECK_EQ(r.code, 0);
    CHECK_EQ(p.title, std::string("BBB"));

    EditingPlatform q;  // a save that does not parse: reported, old settings stay
    write_file("live.json", good_a);
    q.path = path;
    q.second = "{ not json";
    q.at = 20;
    r = cli({path, "--ticks", "120"}, &q);
    CHECK_EQ(r.code, 0);
    CHECK_EQ(q.title, std::string("AAA"));
    std::remove(path.c_str());
}
