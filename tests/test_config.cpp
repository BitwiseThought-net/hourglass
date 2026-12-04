#include <cstdio>
#include <ctime>
#include <fstream>

#include "../src/core/config.hpp"
#include "../src/core/world.hpp"
#include "test_framework.hpp"

using namespace hg;

namespace {
Config cfg_from(const char* json) { return config_from_json(Json::parse(json)); }
std::string temp_file(const std::string& name, const std::string& text) {
    const std::string path = std::string("hg_test_") + name;
    std::ofstream(path, std::ios::binary) << text;
    return path;
}
}  // namespace

TEST(config_defaults_are_sane) {
    Config c = config_from_json(Json::object());
    CHECK_EQ(c.mode, std::string("timer"));
    CHECK_NEAR(c.timer.minutes, 1.0, 0.0);
    CHECK_EQ(c.timer.min_grains, 60);
    CHECK_EQ(c.timer.on_finish, std::string("hold"));
    CHECK(c.timer.finish_sound);
    CHECK_EQ(c.particle_count, 1500);
    CHECK(c.particle.size_auto);
    CHECK(c.hourglass.neck_auto);
    CHECK_EQ(c.hourglass.bulb_shape, std::string("classic"));
    CHECK_NEAR(c.physics.gravity, 1.0, 0.0);
    CHECK_EQ(c.physics.vibration.axis, std::string("both"));
    CHECK_EQ(c.performance.max_particles, 6000);
    CHECK(!c.performance.has_seed);
    CHECK_EQ(c.gpu.physics, std::string("auto"));
    CHECK_EQ(c.gpu.render, std::string("auto"));
    CHECK_EQ(c.gpu.min_particles, 800);
    CHECK(c.appearance.shadows.enabled);
    CHECK_NEAR(c.appearance.shadows.offset_x, 18.0, 0.0);
    CHECK_NEAR(c.appearance.shadows.offset_y, 22.0, 0.0);
    CHECK_EQ(c.display.width, 800);
    CHECK_EQ(c.display.title, std::string("Hourglass"));
    CHECK(c.merged.is_object());
}

TEST(config_user_values_override_defaults) {
    Config c = cfg_from(
        "{\"mode\": \"Particles\", \"particles\": {\"count\": 321}, \"physics\": {\"gravity\": 0.5,"
        " \"vibration\": {\"axis\": \"Vertical\", \"amplitude\": 0.3}}, \"display\": {\"title\": \"X\"},"
        " \"appearance\": {\"shadows\": {\"offset\": [3, 4]}}}");
    CHECK_EQ(c.mode, std::string("particles"));
    CHECK_EQ(c.particle_count, 321);
    CHECK_NEAR(c.physics.gravity, 0.5, 0.0);
    CHECK_EQ(c.physics.vibration.axis, std::string("vertical"));
    CHECK_NEAR(c.physics.vibration.amplitude, 0.3, 0.0);
    CHECK_EQ(c.display.title, std::string("X"));
    CHECK_NEAR(c.appearance.shadows.offset_x, 3.0, 0.0);
    CHECK_NEAR(c.appearance.shadows.offset_y, 4.0, 0.0);
}

TEST(config_unknown_keys_warn_but_underscore_keys_are_comments) {
    hg_test::WarnCapture cap;
    Config c = cfg_from("{\"_comment\": \"hello\", \"bogus\": 1, \"physics\": {\"_note\": 1, \"grvity\": 2}}");
    CHECK(cap.contains("unknown setting 'bogus'"));
    CHECK(cap.contains("unknown setting 'physics.grvity'"));
    CHECK(!cap.contains("_comment"));
    CHECK(!cap.contains("_note"));
    CHECK_NEAR(c.physics.gravity, 1.0, 0.0);
}

TEST(config_type_errors) {
    CHECK_THROWS_MSG(config_from_json(Json::parse("[]")), ConfigError, "JSON object");
    CHECK_THROWS_MSG(cfg_from("{\"timer\": 5}"), ConfigError, "'timer' must be an object");
    CHECK_THROWS_MSG(cfg_from("{\"physics\": {\"gravity\": \"high\"}}"), ConfigError, "must be a number");
    CHECK_THROWS_MSG(cfg_from("{\"timer\": {\"finish_sound\": 1}}"), ConfigError, "true or false");
    CHECK_THROWS_MSG(cfg_from("{\"display\": {\"title\": 5}}"), ConfigError, "must be text");
    CHECK_THROWS_MSG(cfg_from("{\"appearance\": {\"shadows\": {\"offset\": 5}}}"), ConfigError, "must be a list");
    CHECK_THROWS_MSG(cfg_from("{\"appearance\": {\"shadows\": {\"offset\": [1]}}}"), ConfigError, "two numbers");
    CHECK_THROWS_MSG(cfg_from("{\"appearance\": {\"shadows\": {\"offset\": [1, \"a\"]}}}"), ConfigError, "two numbers");
}

TEST(config_choices_are_validated_case_insensitively) {
    CHECK_THROWS_MSG(cfg_from("{\"mode\": \"fast\"}"), ConfigError, "must be one of");
    CHECK_THROWS_MSG(cfg_from("{\"mode\": 3}"), ConfigError, "must be one of");
    CHECK_THROWS_MSG(cfg_from("{\"hourglass\": {\"bulb_shape\": \"cube\"}}"), ConfigError, "classic");
    CHECK_THROWS_MSG(cfg_from("{\"gpu\": {\"physics\": \"maybe\"}}"), ConfigError, "auto, on, off");
    CHECK_EQ(cfg_from("{\"hourglass\": {\"bulb_shape\": \"BELL\"}}").hourglass.bulb_shape, std::string("bell"));
    CHECK_EQ(cfg_from("{\"timer\": {\"on_finish\": \"Exit\"}}").timer.on_finish, std::string("exit"));
    CHECK_THROWS_MSG(cfg_from("{\"timer\": {\"on_finish\": \"flip\"}}"), ConfigError, "hold, exit");
}

TEST(config_out_of_range_numbers_are_clamped_with_a_warning) {
    hg_test::WarnCapture cap;
    Config c = cfg_from(
        "{\"physics\": {\"moisture\": 7, \"tilt\": -1000}, \"timer\": {\"time_scale\": 0},"
        " \"performance\": {\"substeps\": 99}}");
    CHECK_NEAR(c.physics.moisture, 1.0, 0.0);
    CHECK_NEAR(c.physics.tilt, -360.0, 0.0);
    CHECK_NEAR(c.timer.time_scale, 0.01, 0.0);
    CHECK_EQ(c.performance.substeps, 20);
    CHECK(cap.contains("'physics.moisture' = 7 is outside 0..1; using 1"));
    CHECK_EQ(cap.messages.size(), static_cast<size_t>(4));
}

TEST(config_integers_are_rounded) {
    Config c = cfg_from("{\"particles\": {\"count\": 10.6}, \"display\": {\"fps\": 59.4}}");
    CHECK_EQ(c.particle_count, 11);
    CHECK_EQ(c.display.fps, 59);
}

TEST(config_flexible_fields) {
    Config c = cfg_from("{\"particle\": {\"size\": 5.5}, \"hourglass\": {\"neck_width\": 70}, "
                        "\"performance\": {\"seed\": 99}, \"timer\": {\"duration\": 90}, "
                        "\"appearance\": {\"cap_color\": \"red\", \"background_color2\": \"#000\"}, "
                        "\"display\": {\"hud_color\": \"white\"}}");
    CHECK(!c.particle.size_auto);
    CHECK_NEAR(c.particle.size, 5.5, 0.0);
    CHECK(!c.hourglass.neck_auto);
    CHECK_NEAR(c.hourglass.neck_width, 70.0, 0.0);
    CHECK(c.performance.has_seed);
    CHECK_EQ(c.performance.seed, static_cast<uint64_t>(99));
    CHECK_EQ(c.timer.duration, std::string("90s"));
    CHECK_EQ(c.appearance.cap_color, std::string("red"));
    CHECK_EQ(c.appearance.background_color2, std::string("#000"));
    CHECK_EQ(c.display.hud_color, std::string("white"));

    Config d = cfg_from("{\"particle\": {\"size\": \"AUTO\"}, \"hourglass\": {\"neck_width\": \"Auto\"}}");
    CHECK(d.particle.size_auto);
    CHECK(d.hourglass.neck_auto);

    CHECK_THROWS_MSG(cfg_from("{\"particle\": {\"size\": \"big\"}}"), ConfigError, "particle.size");
    CHECK_THROWS_MSG(cfg_from("{\"particle\": {\"size\": [1]}}"), ConfigError, "particle.size");
    CHECK_THROWS_MSG(cfg_from("{\"particle\": {\"size\": 0.1}}"), ConfigError, "particle.size must be > 0.3");
    CHECK_THROWS_MSG(cfg_from("{\"hourglass\": {\"neck_width\": \"wide\"}}"), ConfigError, "neck_width");
    CHECK_THROWS_MSG(cfg_from("{\"hourglass\": {\"neck_width\": [1]}}"), ConfigError, "neck_width");
    CHECK_THROWS_MSG(cfg_from("{\"performance\": {\"seed\": \"x\"}}"), ConfigError, "performance.seed");
    CHECK_THROWS_MSG(cfg_from("{\"timer\": {\"until\": 5}}"), ConfigError, "timer.until");
    CHECK_THROWS_MSG(cfg_from("{\"appearance\": {\"cap_color\": 5}}"), ConfigError, "cap_color");
}

TEST(config_bad_colours_fail_at_load_time) {
    CHECK_THROWS_MSG(cfg_from("{\"appearance\": {\"background_color\": \"nope\"}}"), ConfigError, "background_color");
    CHECK_THROWS_MSG(cfg_from("{\"appearance\": {\"particle_color\": \"#12\"}}"), ConfigError, "particle_color");
    CHECK_THROWS_MSG(cfg_from("{\"appearance\": {\"cap_color\": \"zzz\"}}"), ConfigError, "cap_color");
    CHECK_THROWS_MSG(cfg_from("{\"appearance\": {\"background_color2\": \"zzz\"}}"), ConfigError, "background_color2");
    CHECK_THROWS_MSG(cfg_from("{\"display\": {\"hud_color\": \"zzz\"}}"), ConfigError, "hud_color");
    CHECK_THROWS_MSG(cfg_from("{\"appearance\": {\"outline_color\": \"zzz\"}}"), ConfigError, "outline_color");
    CHECK_THROWS_MSG(cfg_from("{\"appearance\": {\"glass_color\": \"zzz\"}}"), ConfigError, "glass_color");
    CHECK_THROWS_MSG(cfg_from("{\"appearance\": {\"shadows\": {\"color\": \"zzz\"}}}"), ConfigError, "shadows.color");
}

TEST(config_parse_color_forms) {
    Color c;
    CHECK(!parse_color(Json::null(), "x", c));
    CHECK(parse_color(Json::string("#ff8000"), "x", c));
    CHECK_EQ(c.r, 255); CHECK_EQ(c.g, 128); CHECK_EQ(c.b, 0); CHECK_EQ(c.a, 255);
    CHECK(parse_color(Json::string("ff8000"), "x", c));
    CHECK_EQ(c.r, 255);
    CHECK(parse_color(Json::string("#f80"), "x", c));
    CHECK_EQ(c.r, 255); CHECK_EQ(c.g, 136); CHECK_EQ(c.b, 0);
    CHECK(parse_color(Json::string("#11223344"), "x", c));
    CHECK_EQ(c.a, 0x44);
    CHECK(parse_color(Json::string("  GOLD "), "x", c));
    CHECK_EQ(c.r, 230);
    CHECK(parse_color(Json::string("transparent"), "x", c));
    CHECK_EQ(c.a, 0);
    CHECK(parse_color(Json::string("black"), "x", c));
    CHECK_EQ(c.r + c.g + c.b, 0);
    CHECK(parse_color(Json::parse("[10, 300, -5]"), "x", c));
    CHECK_EQ(c.r, 10); CHECK_EQ(c.g, 255); CHECK_EQ(c.b, 0); CHECK_EQ(c.a, 255);
    CHECK(parse_color(Json::parse("[1, 2, 3, 4]"), "x", c));
    CHECK_EQ(c.a, 4);
    CHECK_THROWS_MSG(parse_color(Json::parse("[1, \"a\", 3]"), "col", c), ConfigError, "col: colour list");
    CHECK_THROWS_MSG(parse_color(Json::parse("[1, 2]"), "col", c), ConfigError, "col: cannot understand");
    CHECK_THROWS_MSG(parse_color(Json::number(5), "col", c), ConfigError, "col: cannot understand");
    CHECK_THROWS_MSG(parse_color(Json::string("#gg0000"), "col", c), ConfigError, "col: cannot understand");
    CHECK_EQ(color_of("#102030", "x").g, 0x20);
}

TEST(config_parse_duration) {
    CHECK_NEAR(parse_duration("90"), 90.0, 0.0);
    CHECK_NEAR(parse_duration("90s"), 90.0, 0.0);
    CHECK_NEAR(parse_duration("5m"), 300.0, 0.0);
    CHECK_NEAR(parse_duration("1h30m15s"), 5415.0, 0.0);
    CHECK_NEAR(parse_duration("1 h 30 min"), 5400.0, 0.0);
    CHECK_NEAR(parse_duration("2 hours"), 7200.0, 0.0);
    CHECK_NEAR(parse_duration("1d"), 86400.0, 0.0);
    CHECK_NEAR(parse_duration("1.5m"), 90.0, 0.0);
    CHECK_NEAR(parse_duration("  30 SECONDS "), 30.0, 0.0);
    CHECK_NEAR(parse_duration("01:30:00"), 5400.0, 0.0);
    CHECK_NEAR(parse_duration("2:30"), 150.0, 0.0);
    CHECK_NEAR(parse_duration("0:00:07.5"), 7.5, 1e-12);
    CHECK_THROWS_MSG(parse_duration(""), ConfigError, "empty duration");
    CHECK_THROWS_MSG(parse_duration("   "), ConfigError, "empty duration");
    CHECK_THROWS_MSG(parse_duration("abc"), ConfigError, "bad duration");
    CHECK_THROWS_MSG(parse_duration("5x"), ConfigError, "unknown time unit 'x'");
    CHECK_THROWS_MSG(parse_duration("1:2:3:4"), ConfigError, "bad duration");
    CHECK_THROWS_MSG(parse_duration("1:xx"), ConfigError, "bad duration");
    CHECK_THROWS_MSG(parse_duration("1:"), ConfigError, "bad duration");
    CHECK_THROWS_MSG(parse_duration("5m !"), ConfigError, "bad duration");
}

TEST(config_parse_until_formats) {
    const double base = parse_until("2031-03-04 05:06:07");
    CHECK_NEAR(parse_until("2031-03-04T05:06:07") - base, 0.0, 0.0);
    CHECK_NEAR(parse_until("2031-03-04 05:06") - base, -7.0, 0.0);
    CHECK_NEAR(parse_until("2031/03/04 05:06:07") - base, 0.0, 0.0);
    CHECK_NEAR(parse_until("2031/03/04 05:06") - base, -7.0, 0.0);
    CHECK_NEAR(parse_until("  2031-03-04 05:06:07  ") - base, 0.0, 0.0);
    CHECK(parse_until("2031-03-04") < base);  // midnight
    // day/month/year is preferred, month/day/year is the fallback when the day is above 12
    CHECK_NEAR(parse_until("04/03/2031 05:06") - parse_until("2031-03-04 05:06"), 0.0, 0.0);
    CHECK_NEAR(parse_until("03/25/2031 05:06") - parse_until("2031-03-25 05:06"), 0.0, 0.0);
    CHECK_NEAR(parse_until("04/03/2031 05:06:07") - base, 0.0, 0.0);
    // explicit offsets are absolute
    CHECK_NEAR(parse_until("2031-03-04T12:00:00Z") - parse_until("2031-03-04T13:00:00+01:00"), 0.0, 0.0);
    CHECK_NEAR(parse_until("2031-03-04T12:00:00z") - parse_until("2031-03-04T07:00:00-05:00"), 0.0, 0.0);
}

TEST(config_parse_until_rejects_garbage) {
    for (const char* bad : {"tomorrow", "", "2031-13-01 00:00", "2031-02-30 00:00", "2031-01-01 25:00",
                            "2031-01-01 10:61", "2031-01-01T10", "2031-01-01 10:00:00 extra",
                            "2031-01-01T10:00:00+0100", "2031/01/01", "2031/13/01 00:00",
                            "31/31/2031 00:00", "01/01/2031", "01/01/2031 99:00"}) {
        CHECK_THROWS_MSG(parse_until(bad), ConfigError, "cannot understand datetime");
    }
    CHECK(parse_until("2032-02-29 12:00") > 0);  // leap day is valid
    CHECK_THROWS(parse_until("2031-02-29 12:00"), ConfigError);
}

TEST(config_timer_seconds_from_hms_duration_and_until) {
    Config c = cfg_from("{\"timer\": {\"hours\": 1, \"minutes\": 2, \"seconds\": 3}}");
    TimerPlan p = timer_seconds(c, 1000);
    CHECK_NEAR(p.seconds, 3723.0, 0.0);
    CHECK(!p.has_until);

    c = cfg_from("{\"timer\": {\"duration\": \"90s\", \"hours\": 5}}");
    CHECK_NEAR(timer_seconds(c).seconds, 90.0, 0.0);  // duration wins over h/m/s

    const double now = parse_until("2031-03-04 12:00:00");
    c = cfg_from("{\"timer\": {\"until\": \"2031-03-04 12:05:00\", \"duration\": \"1s\"}}");
    p = timer_seconds(c, now);
    CHECK_NEAR(p.seconds, 300.0, 0.0);
    CHECK(p.has_until);
    CHECK_EQ(p.until_text, std::string("2031-03-04 12:05:00"));

    c = cfg_from("{\"timer\": {\"until\": \"2031-03-04 11:00:00\"}}");
    CHECK_THROWS_MSG(timer_seconds(c, now), ConfigError, "not in the future");
    c = cfg_from("{\"timer\": {\"hours\": 0, \"minutes\": 0, \"seconds\": 0}}");
    CHECK_THROWS_MSG(timer_seconds(c), ConfigError, "greater than zero");
    c = cfg_from("{\"timer\": {\"duration\": \"0s\"}}");
    CHECK_THROWS_MSG(timer_seconds(c), ConfigError, "greater than zero");
    c = cfg_from("{\"timer\": {\"duration\": \"junk\"}}");
    CHECK_THROWS_MSG(timer_seconds(c), ConfigError, "bad duration");
}

TEST(config_timer_seconds_uses_the_clock_when_now_is_unset) {
    const double soon = static_cast<double>(std::time(nullptr)) + 3600.0;
    Config c = cfg_from("{}");
    c.timer.until = format_epoch(soon);
    TimerPlan p = timer_seconds(c);
    CHECK(p.seconds > 3500 && p.seconds < 3700);
}

TEST(config_format_epoch_round_trips_through_parse_until) {
    const double t = parse_until("2031-07-08 09:10:11");
    CHECK_EQ(format_epoch(t), std::string("2031-07-08 09:10:11"));
}

TEST(config_overrides) {
    Json u = Json::object();
    apply_override(u, "physics.moisture=0.4");
    apply_override(u, "mode=particles");
    apply_override(u, "appearance.particle_color=#ff0000");
    apply_override(u, "display.title=My glass");
    apply_override(u, "physics.vibration.axis=\"vertical\"");
    apply_override(u, "appearance.shadows.offset=[1,2]");
    apply_override(u, "physics.moisture=0.5");  // replaces the earlier value
    apply_override(u, "physics=3");             // a scalar where an object was: replaced
    apply_override(u, "physics.gravity=2");     // and an object is rebuilt over it
    Config c = config_from_json(u);
    CHECK_EQ(c.mode, std::string("particles"));
    CHECK_EQ(c.appearance.particle_color, std::string("#ff0000"));
    CHECK_EQ(c.display.title, std::string("My glass"));
    CHECK_NEAR(c.physics.gravity, 2.0, 0.0);
    CHECK_NEAR(c.physics.moisture, 0.0, 0.0);  // wiped by the scalar override
    CHECK_NEAR(c.appearance.shadows.offset_y, 2.0, 0.0);
    CHECK_THROWS_MSG(apply_override(u, "novalue"), ConfigError, "section.key=value");
    CHECK_THROWS_MSG(apply_override(u, "=5"), ConfigError, "section.key=value");
}

TEST(config_load_from_file_and_errors) {
    const std::string good = temp_file("good.json", "// comment\n{\"mode\": \"particles\", \"particles\": {\"count\": 77}}");
    Config c = load_config(good);
    CHECK_EQ(c.mode, std::string("particles"));
    CHECK_EQ(c.particle_count, 77);
    CHECK_EQ(load_config("").mode, std::string("timer"));

    const std::string bad = temp_file("bad.json", "{\"mode\": }");
    CHECK_THROWS_MSG(load_config(bad), ConfigError, "is not valid JSON");
    CHECK_THROWS_MSG(load_config("hg_test_does_not_exist.json"), ConfigError, "cannot read config file");
    std::remove(good.c_str());
    std::remove(bad.c_str());
}

TEST(config_default_json_is_complete_and_loadable) {
    Json d = default_config_json();
    Config c = config_from_json(d);  // the defaults must be a valid config themselves
    CHECK_EQ(c.mode, std::string("timer"));
    CHECK(d.find("gpu") != nullptr);
    CHECK(d.find("display") != nullptr);
    // the effective config is stable: printing and reloading changes nothing
    Config again = config_from_json(Json::parse(c.merged.dump(2)));
    CHECK_EQ(again.merged.dump(0), c.merged.dump(0));
}

// Every section of the shipped config.json must load, build a world and pass validation.
TEST(all_sections_of_config_json_load_and_build) {
    const std::string path = std::string(HG_SOURCE_DIR) + "/config.json";
    const hg::Json file = hg::read_config_json(path);
    const auto names = hg::profile_names(file);
    CHECK(names.size() >= 14);
    for (const std::string& n : names) {
        hg::Config cfg = hg::load_config(path, n);
        cfg.gpu.physics = "off";
        cfg.performance.sdf_resolution = 6;
        hg::BuildOptions bo;
        bo.now_epoch = 1700000000.0;
        auto w = hg::build_world(cfg, bo);
        CHECK(w != nullptr);
    }
    // the default section runs, and the shared display defaults are the documented ones
    hg::Config def = hg::load_config(path);
    CHECK(!def.display.hud_displayed);
    CHECK(!def.display.fullscreen);
    CHECK(!def.display.auto_flip);
}

TEST(combined_config_selects_sections_and_merges_display) {
    const hg::Json file = hg::Json::parse(
        "{\"active\": \"b\", \"display\": {\"title\": \"Shared\", \"fps\": 30, \"fullscreen\": true},"
        " \"_note\": 1, \"a\": {\"mode\": \"particles\"},"
        " \"b\": {\"timer\": {\"minutes\": 2}, \"display\": {\"fps\": 45}}}");
    const auto names = hg::profile_names(file);
    CHECK_EQ(names.size(), size_t(2));
    CHECK(hg::is_combined_config(file, ""));
    CHECK(!hg::is_combined_config(hg::Json::parse("{\"mode\": \"timer\"}"), ""));
    CHECK(hg::is_combined_config(hg::Json::parse("{\"mode\": \"timer\"}"), "x"));
    std::string chosen;
    hg::Config b = hg::config_from_json(hg::select_profile(file, "", &chosen));
    CHECK_EQ(chosen, std::string("b"));
    CHECK_EQ(b.display.title, std::string("Shared"));
    CHECK_EQ(b.display.fps, 45);          // the section's own display wins
    CHECK(b.display.fullscreen);          // the shared value is inherited
    hg::Config a = hg::config_from_json(hg::select_profile(file, "a", &chosen));
    CHECK_EQ(chosen, std::string("a"));
    CHECK_EQ(a.display.fps, 30);
    CHECK(a.mode == "particles");
    // a flat file passes through untouched
    const hg::Json flat = hg::Json::parse("{\"mode\": \"particles\"}");
    CHECK(hg::select_profile(flat, "").dump() == flat.dump());
    CHECK_THROWS_MSG(hg::select_profile(file, "nope"), ConfigError, "available: a, b");
    CHECK_THROWS_MSG(hg::select_profile(hg::Json::parse("{\"active\": \"z\"}"), ""), ConfigError, "available: none");
    CHECK_THROWS_MSG(hg::select_profile(hg::Json::parse("{\"active\": 3, \"a\": {}}"), ""), ConfigError, "'active'");
    CHECK_THROWS_MSG(hg::select_profile(hg::Json::parse("{\"active\": \"a\", \"display\": 3, \"a\": {}}"), ""),
                     ConfigError, "'display'");
    CHECK(hg::profile_names(hg::Json::parse("[1]")).empty());
}

TEST(display_options_and_pause_units) {
    Config c = cfg_from("{\"display\": {\"hud_displayed\": true, \"fullscreen\": true, \"auto_flip\": true,"
                        " \"auto_flip_pause_seconds\": 2, \"auto_flip_pause_milliseconds\": 250}}");
    CHECK(c.display.hud_displayed);
    CHECK(c.display.fullscreen);
    CHECK(c.display.auto_flip);
    CHECK_NEAR(c.display.auto_flip_pause, 2.25, 1e-12);
    CHECK_NEAR(cfg_from("{}").display.auto_flip_pause, 3.0, 1e-12);
}
