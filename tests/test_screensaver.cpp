#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../src/app/app.hpp"
#include "../src/app/cli.hpp"
#include "../src/app/null_platform.hpp"
#include "../src/app/screensaver.hpp"
#include "test_framework.hpp"
#include "test_helpers.hpp"

using namespace hg;
namespace fs = std::filesystem;

namespace {
void set_env(const char* name, const char* value) {
#if defined(_WIN32)
    _putenv_s(name, value ? value : "");
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}
struct EnvGuard {
    EnvGuard(const char* n, const char* v) : name(n) {
        const char* old = std::getenv(n);
        had = old != nullptr;
        if (had) saved = old;
        set_env(n, v);
    }
    ~EnvGuard() { set_env(name.c_str(), had ? saved.c_str() : nullptr); }
    std::string name, saved;
    bool had = false;
};
// Removing never throws: a leftover temp folder must not fail a test.
void cleanup(const std::string& path) {
    std::error_code ec;
    fs::remove_all(path, ec);
}
std::string temp_dir(const std::string& name) {
    const fs::path p = fs::temp_directory_path() / ("hg_saver_" + name);
    cleanup(p.string());
    fs::create_directories(p);
    return p.string();
}
void write(const std::string& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }
}  // namespace

TEST(saver_parses_the_windows_command_line) {
    CHECK(parse_saver_request("/s") == SaverRequest::Run);
    CHECK(parse_saver_request("/S") == SaverRequest::Run);
    CHECK(parse_saver_request("/c") == SaverRequest::Configure);
    CHECK(parse_saver_request("/C:12345") == SaverRequest::Configure);
    CHECK(parse_saver_request("/p") == SaverRequest::Preview);
    CHECK(parse_saver_request("/P:99") == SaverRequest::Preview);
    CHECK(parse_saver_request("/x") == SaverRequest::None);
    CHECK(parse_saver_request("--screensaver") == SaverRequest::None);
    CHECK(parse_saver_request("") == SaverRequest::None);
    CHECK(is_window_handle_arg("65538"));
    CHECK(!is_window_handle_arg(""));
    CHECK(!is_window_handle_arg("12a"));
    CHECK(!is_window_handle_arg("-5"));
}

TEST(saver_dismiss_detector_grace_threshold_and_activity) {
    DismissDetector d(0.5, 12);
    d.start(10.0);
    CHECK(!d.on_activity(10.2));       // inside the grace period: ignored
    CHECK(!d.on_motion(50, 50, 10.3)); // also ignored, and not counted
    CHECK(!d.on_motion(3, -4, 10.6));  // 7 pixels so far
    CHECK(!d.dismissed());
    CHECK(d.on_motion(-4, 2, 10.7));   // 13 pixels: over the threshold
    CHECK(d.dismissed());
    CHECK(d.on_activity(10.8));        // stays dismissed
    CHECK(d.on_motion(0, 0, 10.9));
    d.start(20.0);                     // restart clears everything
    CHECK(!d.dismissed());
    CHECK(d.on_activity(20.6));        // a key after the grace period ends it
    DismissDetector e;
    e.start(0);
    CHECK(!e.on_motion(1, 1, 5.0));
    CHECK(e.on_activity(5.0));
}

TEST(saver_config_candidates_and_lookup) {
    const auto c = config_candidates("/env/c.json", "/home/u/.config/hourglass", "/opt/hg");
    REQUIRE(c.size() == 4);
    CHECK_EQ(c[0], std::string("/env/c.json"));
    CHECK(c[1].find("hourglass") != std::string::npos && c[1].find("config.json") != std::string::npos);
    CHECK(c[2].find("/opt/hg") != std::string::npos);
    CHECK_EQ(c[3], std::string("config.json"));
    CHECK_EQ(config_candidates("", "", "").size(), size_t(1));

    const std::string dir = temp_dir("lookup");
    const std::string a = dir + "/a.json", b = dir + "/b.json";
    write(b, "{}");
    CHECK_EQ(first_existing({"", dir + "/missing.json", a, b}), b);
    CHECK_EQ(first_existing({}), std::string());
    CHECK_EQ(first_existing({dir}), std::string());  // a directory is not a config file
    cleanup(dir);
}

TEST(saver_find_config_honours_the_environment_first) {
    const std::string dir = temp_dir("findcfg");
    write(dir + "/mine.json", "{}");
    {
        EnvGuard g("HOURGLASS_CONFIG", (dir + "/mine.json").c_str());
        CHECK_EQ(find_saver_config(), dir + "/mine.json");
    }
    {
        EnvGuard g("HOURGLASS_CONFIG", (dir + "/none.json").c_str());
        const std::string found = find_saver_config();
        CHECK(found != dir + "/none.json");  // falls through to the later candidates
    }
    cleanup(dir);
}

TEST(saver_user_config_dir_and_executable_dir) {
    {
        EnvGuard x("XDG_CONFIG_HOME", "/tmp/xdgtest");
        EnvGuard a("APPDATA", "/tmp/appdata");
        const std::string d = user_config_dir();
        CHECK(!d.empty());
        CHECK(d.find("xdgtest") != std::string::npos || d.find("appdata") != std::string::npos);
    }
#if !defined(_WIN32)
    {
        EnvGuard x("XDG_CONFIG_HOME", nullptr);
        EnvGuard h("HOME", "/tmp/hometest");
        CHECK(user_config_dir().find("hometest/.config/hourglass") != std::string::npos);
        EnvGuard none("HOME", nullptr);
        CHECK_EQ(user_config_dir(), std::string());
    }
#endif
    CHECK(!executable_dir().empty());
}

TEST(saver_ensure_user_config_copies_once) {
    const std::string dir = temp_dir("ensure");
    write(dir + "/source.json", "{\"mode\": \"particles\"}");
    const std::string target = dir + "/user/hourglass";
    const std::string made = ensure_user_config(target, dir + "/source.json");
    CHECK(!made.empty());
    CHECK(fs::exists(made));
    write(made, "{\"mode\": \"timer\"}");                       // the user edits it
    CHECK_EQ(ensure_user_config(target, dir + "/source.json"), made);  // never overwritten
    std::string text;
    {
        std::ifstream in(made);  // closed before the folder is removed (Windows locks open files)
        std::stringstream ss;
        ss << in.rdbuf();
        text = ss.str();
    }
    CHECK(text.find("timer") != std::string::npos);
    CHECK_EQ(ensure_user_config("", dir + "/source.json"), std::string());
    CHECK_EQ(ensure_user_config(dir + "/other", ""), std::string());
    CHECK_EQ(ensure_user_config(dir + "/other", dir + "/missing.json"), std::string());
    write(dir + "/blocker", "x");  // a file where a folder is needed
    CHECK_EQ(ensure_user_config(dir + "/blocker/sub", dir + "/source.json"), std::string());
    cleanup(dir);
}

TEST(saver_editor_command_and_opt_out) {
    const auto a = editor_argv("/a b/it's; rm -rf x/c.json");
    REQUIRE(a.size() == 2);
    CHECK_EQ(a[0], std::string("xdg-open"));
    CHECK_EQ(a[1], std::string("/a b/it's; rm -rf x/c.json"));  // passed as one argument, never parsed
    CHECK_EQ(editor_argv("-evil.json")[1], std::string("./-evil.json"));
    CHECK(editor_argv("").empty());
    {
        EnvGuard g("HOURGLASS_NO_EDITOR", "1");
        CHECK(open_in_editor("/anything"));
    }
#if !defined(_WIN32)
    EnvGuard g("HOURGLASS_NO_EDITOR", nullptr);
    CHECK(!open_in_editor(""));  // nothing to open: no program is started
#endif
}

TEST(saver_embedded_window_environment) {
    {
        EnvGuard g("XSCREENSAVER_WINDOW", nullptr);
        CHECK_EQ(embedded_window_id(), std::string());
    }
    EnvGuard g("XSCREENSAVER_WINDOW", "0x4a00007");
    CHECK_EQ(embedded_window_id(), std::string("0x4a00007"));
    EnvGuard sdl("SDL_VIDEO_X11_WINDOWID", nullptr);
    adopt_embedded_window("");
    CHECK(std::getenv("SDL_VIDEO_X11_WINDOWID") == nullptr);
    adopt_embedded_window("0x4a00007");
    REQUIRE(std::getenv("SDL_VIDEO_X11_WINDOWID") != nullptr);
    CHECK_EQ(std::string(std::getenv("SDL_VIDEO_X11_WINDOWID")), std::string("0x4a00007"));
}

// ------------------------------------------------------------------ the app in screensaver mode
namespace {
App make_saver(NullPlatform& p, bool embedded = false) {
    AppOptions o;
    o.screensaver = true;
    o.embedded = embedded;
    return App(
        [] {
            return std::make_pair(hg_test::fast_world({"mode=\"particles\"", "particles.count=60"}), std::string("CPU"));
        },
        p, o);
}
}  // namespace

TEST(saver_app_opens_fullscreen_without_a_cursor_and_ends_on_a_key) {
    NullPlatform p;
    App app = make_saver(p);
    p.at_poll(90, Event::key_down(Key::None));  // 1.5 s in: any key, even one the app does not use
    CHECK_EQ(app.run(), 0);
    CHECK(p.opened_cfg.fullscreen);
    CHECK(!p.cursor_visible);
    CHECK(app.quit_requested());
    CHECK(app.ticks() > 60);
}

TEST(saver_app_ignores_input_in_the_first_moments_and_small_mouse_jiggles) {
    NullPlatform p;
    App app = make_saver(p);
    p.at_poll(5, Event::key_down(Key::Space));
    p.at_poll(6, Event::mouse_move(200, 200));
    p.at_poll(60, Event::mouse_move(2, 2));
    p.at_poll(61, Event::mouse_move(-3, 1));
    p.at_poll(120, Event::mouse_move(30, 0));  // a real movement ends it
    CHECK_EQ(app.run(), 0);
    CHECK(app.ticks() >= 100);
    CHECK(app.ticks() < 125);
}

TEST(saver_app_ends_on_a_click_and_ignores_the_normal_keys) {
    NullPlatform p;
    App app = make_saver(p);
    p.at_poll(90, Event::mouse_button());
    CHECK_EQ(app.run(), 0);
    CHECK(app.quit_requested());
    NullPlatform p2;
    App a2 = make_saver(p2);
    a2.handle(Event::key_down(Key::Flip));  // inside the grace period: ignored, and Flip must not run
    CHECK(a2.state() == App::State::Running);
    CHECK(!a2.quit_requested());
    a2.handle(Event::resize(300, 200));
    CHECK_EQ(a2.width(), 300);
    a2.handle(Event::quit());
    CHECK(a2.quit_requested());
}

TEST(saver_embedded_app_does_not_ask_for_fullscreen) {
    NullPlatform p;
    App app = make_saver(p, true);
    p.at_poll(60, Event::key_down(Key::Escape));
    CHECK_EQ(app.run(), 0);
    CHECK(!p.opened_cfg.fullscreen);
}

TEST(saver_normal_mode_still_shows_the_cursor_and_keeps_its_keys) {
    NullPlatform p;
    App app(
        [] { return std::make_pair(hg_test::fast_world({"mode=\"particles\"", "particles.count=60"}), std::string("CPU")); },
        p);
    app.handle(Event::mouse_move(500, 500));
    app.handle(Event::mouse_button());
    CHECK(!app.quit_requested());
    const bool hud_before = app.hud_visible();
    app.handle(Event::key_down(Key::Hud));
    CHECK(app.hud_visible() != hud_before);  // the normal keys still work outside screensaver mode
    CHECK(p.cursor_visible);
}

// ------------------------------------------------------------------ through the command line
namespace {
struct Out {
    int code;
    std::string out, err;
};
Out run(std::vector<std::string> args, Platform* p = nullptr) {
    std::ostringstream o, e;
    const int code = run_cli(args, o, e, p);
    return {code, o.str(), e.str()};
}
const char* kFastSets[] = {"-s", "performance.sdf_resolution=5", "-s", "gpu.physics=\"off\"", "-s", "display.width=320",
                           "-s", "display.height=360"};
std::vector<std::string> fast(std::vector<std::string> a) {
    for (const char* s : kFastSets) a.push_back(s);
    return a;
}
const char* kSaverCfg =
    "{\"active\": \"a\", \"screensaver\": \"b\","
    " \"a\": {\"mode\": \"particles\", \"particles\": {\"count\": 70}},"
    " \"b\": {\"mode\": \"particles\", \"particles\": {\"count\": 90}}}";
}  // namespace

TEST(saver_cli_runs_the_screensaver_section_of_the_found_config) {
    const std::string dir = temp_dir("cli_run");
    write(dir + "/cfg.json", kSaverCfg);
    EnvGuard g("HOURGLASS_CONFIG", (dir + "/cfg.json").c_str());
    EnvGuard x("XSCREENSAVER_WINDOW", nullptr);
    NullPlatform p;
    p.at_poll(90, Event::key_down(Key::None));
    Out r = run(fast({"/s"}), &p);
    CHECK_EQ(r.code, 0);
    CHECK(r.out.find("grains          : 90") != std::string::npos);  // "screensaver": "b"
    CHECK(p.opened_cfg.fullscreen);
    CHECK(!p.cursor_visible);
    // an explicit profile still wins over the "screensaver" key
    NullPlatform p2;
    p2.at_poll(90, Event::mouse_button());
    r = run(fast({"--screensaver", "-p", "a"}), &p2);
    CHECK(r.out.find("grains          : 70") != std::string::npos);
    // and so does an explicit file
    write(dir + "/flat.json", "{\"mode\": \"particles\", \"particles\": {\"count\": 55}}");
    NullPlatform p3;
    p3.at_poll(90, Event::mouse_button());
    r = run(fast({"-c", dir + "/flat.json", "--screensaver"}), &p3);
    CHECK(r.out.find("grains          : 55") != std::string::npos);
    cleanup(dir);
}

TEST(saver_cli_embedded_window_from_xscreensaver) {
    const std::string dir = temp_dir("cli_embed");
    write(dir + "/cfg.json", kSaverCfg);
    EnvGuard g("HOURGLASS_CONFIG", (dir + "/cfg.json").c_str());
    EnvGuard x("XSCREENSAVER_WINDOW", "0x1234");
    EnvGuard sdl("SDL_VIDEO_X11_WINDOWID", nullptr);
    NullPlatform p;
    p.at_poll(90, Event::key_down(Key::None));
    CHECK_EQ(run(fast({"--screensaver"}), &p).code, 0);
    CHECK(!p.opened_cfg.fullscreen);
    REQUIRE(std::getenv("SDL_VIDEO_X11_WINDOWID") != nullptr);
    CHECK_EQ(std::string(std::getenv("SDL_VIDEO_X11_WINDOWID")), std::string("0x1234"));
    cleanup(dir);
}

TEST(saver_cli_preview_does_nothing_and_swallows_the_window_handle) {
    NullPlatform p;
    Out r = run({"/p", "65538"}, &p);
    CHECK_EQ(r.code, 0);
    CHECK(r.out.empty());
    CHECK_EQ(p.polls, 0L);
    CHECK_EQ(run({"/P:123"}, &p).code, 0);
    CHECK_EQ(run({"/s", "--help"}).code, 0);  // /s is just a flag; help still works
}

TEST(saver_cli_configure_creates_and_reports_the_user_config) {
    const std::string dir = temp_dir("cli_cfg");
    write(dir + "/cfg.json", kSaverCfg);
    EnvGuard g("HOURGLASS_CONFIG", (dir + "/cfg.json").c_str());
    EnvGuard e("HOURGLASS_NO_EDITOR", "1");
    EnvGuard x("XDG_CONFIG_HOME", (dir + "/xdg").c_str());
    EnvGuard a("APPDATA", (dir + "/appdata").c_str());
    Out r = run({"/c:4242"});
    CHECK_EQ(r.code, 0);
    CHECK(r.out.find("config: ") != std::string::npos);
    CHECK(fs::exists(dir + "/xdg/hourglass/config.json") || fs::exists(dir + "/appdata/Hourglass/config.json"));
    // nothing to edit anywhere: a clear error
    const fs::path old = fs::current_path();
    fs::create_directories(dir + "/empty");
    fs::current_path(dir + "/empty");
    EnvGuard none("HOURGLASS_CONFIG", nullptr);
    EnvGuard x2("XDG_CONFIG_HOME", (dir + "/xdg2").c_str());
    EnvGuard a2("APPDATA", (dir + "/appdata2").c_str());
    r = run({"/c"});
    fs::current_path(old);
    CHECK_EQ(r.code, 1);
    CHECK(r.err.find("no config.json found") != std::string::npos);
    cleanup(dir);
}

TEST(saver_cli_ticks_bound_a_windowed_run) {
    const std::string dir = temp_dir("cli_ticks");
    write(dir + "/cfg.json", kSaverCfg);
    EnvGuard g("HOURGLASS_CONFIG", (dir + "/cfg.json").c_str());
    EnvGuard x("XSCREENSAVER_WINDOW", nullptr);
    NullPlatform p;  // nobody touches the keyboard: only --ticks can end the run
    Out r = run(fast({"/s", "--ticks", "45"}), &p);
    CHECK_EQ(r.code, 0);
    CHECK(p.presented > 0 || p.layer_frames > 0);
    NullPlatform p2;
    r = run(fast({"-c", dir + "/cfg.json", "--ticks", "30"}), &p2);  // plain window mode too
    CHECK_EQ(r.code, 0);
    CHECK(p2.cursor_visible);
    cleanup(dir);
}
