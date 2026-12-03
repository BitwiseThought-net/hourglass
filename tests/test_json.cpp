#include "../src/core/json.hpp"
#include "test_framework.hpp"

using namespace hg;

TEST(json_parses_scalars) {
    CHECK(Json::parse("null").is_null());
    CHECK(Json::parse("true").as_bool());
    CHECK(!Json::parse("false").as_bool());
    CHECK_NEAR(Json::parse("-12.5e1").as_number(), -125.0, 1e-12);
    CHECK_NEAR(Json::parse("0").as_number(), 0.0, 0.0);
    CHECK_NEAR(Json::parse("3E+2").as_number(), 300.0, 1e-12);
    CHECK_EQ(Json::parse("\"hi\"").as_string(), std::string("hi"));
}

TEST(json_parses_containers) {
    Json j = Json::parse("{\"a\": [1, 2, {\"b\": null}], \"c\": {}, \"d\": []}");
    REQUIRE(j.is_object());
    CHECK_EQ(j.members().size(), static_cast<size_t>(3));
    const Json* a = j.find("a");
    REQUIRE(a != nullptr && a->is_array());
    CHECK_EQ(a->items().size(), static_cast<size_t>(3));
    CHECK(a->items()[2].find("b")->is_null());
    CHECK(j.find("c")->is_object());
    CHECK(j.find("d")->items().empty());
    CHECK(j.find("zzz") == nullptr);
}

TEST(json_string_escapes_and_unicode) {
    CHECK_EQ(Json::parse("\"a\\n\\t\\r\\b\\f\\\\\\/\\\"\"").as_string(), std::string("a\n\t\r\b\f\\/\""));
    CHECK_EQ(Json::parse("\"\\u0041\"").as_string(), std::string("A"));
    CHECK_EQ(Json::parse("\"\\u00e9\"").as_string(), std::string("\xC3\xA9"));
    CHECK_EQ(Json::parse("\"\\u20ac\"").as_string(), std::string("\xE2\x82\xAC"));
    // surrogate pair (U+1F600)
    CHECK_EQ(Json::parse("\"\\ud83d\\ude00\"").as_string(), std::string("\xF0\x9F\x98\x80"));
    CHECK_EQ(Json::parse("\"\\uD83D\\uDE00\"").as_string(), std::string("\xF0\x9F\x98\x80"));
}

TEST(json_comments_and_bom_are_tolerated) {
    Json j = Json::parse("\xEF\xBB\xBF// line comment\n{ /* block */ \"a\": 1 // tail\n}");
    CHECK_NEAR(j.find("a")->as_number(), 1.0, 0.0);
    // an unterminated block comment simply ends the document
    CHECK_THROWS(Json::parse("/* never closed"), ConfigError);
    // a single slash is not a comment
    CHECK_THROWS(Json::parse("{ / }"), ConfigError);
}

TEST(json_reports_errors_with_position) {
    CHECK_THROWS_MSG(Json::parse(""), ConfigError, "unexpected end");
    CHECK_THROWS_MSG(Json::parse("{\"a\": 1,}"), ConfigError, "quoted key");
    CHECK_THROWS_MSG(Json::parse("{\"a\" 1}"), ConfigError, "':'");
    CHECK_THROWS_MSG(Json::parse("{\"a\": 1"), ConfigError, "unterminated object");
    CHECK_THROWS_MSG(Json::parse("{\"a\": 1 \"b\": 2}"), ConfigError, "',' or '}'");
    CHECK_THROWS_MSG(Json::parse("[1, 2"), ConfigError, "unterminated list");
    CHECK_THROWS_MSG(Json::parse("[1 2]"), ConfigError, "',' or ']'");
    CHECK_THROWS_MSG(Json::parse("\"abc"), ConfigError, "unterminated string");
    CHECK_THROWS_MSG(Json::parse("\"a\\"), ConfigError, "unterminated string");
    CHECK_THROWS_MSG(Json::parse("\"a\\q\""), ConfigError, "bad escape");
    CHECK_THROWS_MSG(Json::parse("\"\\u12\""), ConfigError, "bad \\u escape");
    CHECK_THROWS_MSG(Json::parse("\"\\u12zz\""), ConfigError, "bad \\u escape");
    CHECK_THROWS_MSG(Json::parse(std::string("\"a\x01\"")), ConfigError, "control character");
    CHECK_THROWS_MSG(Json::parse("1 2"), ConfigError, "after the top-level");
    CHECK_THROWS_MSG(Json::parse("@"), ConfigError, "unexpected character");
    CHECK_THROWS_MSG(Json::parse("-"), ConfigError, "bad number");
    CHECK_THROWS_MSG(Json::parse("1."), ConfigError, "bad number");
    CHECK_THROWS_MSG(Json::parse("1e"), ConfigError, "bad number");
    CHECK_THROWS_MSG(Json::parse("1e+"), ConfigError, "bad number");
    CHECK_THROWS_MSG(Json::parse("tru"), ConfigError, "unexpected character");
    // line and column
    CHECK_THROWS_MSG(Json::parse("{\n  \"a\": ?\n}"), ConfigError, "line 2, column 8");
}

TEST(json_nesting_limit) {
    std::string deep(300, '[');
    CHECK_THROWS_MSG(Json::parse(deep), ConfigError, "too deep");
    std::string ok = std::string(50, '[') + std::string(50, ']');
    CHECK(Json::parse(ok).is_array());
}

TEST(json_builders_and_mutation) {
    Json o = Json::object();
    o.set("x", Json::number(1));
    o.set("y", Json::string("s"));
    o.set("x", Json::number(2));  // replaces
    CHECK_EQ(o.members().size(), static_cast<size_t>(2));
    CHECK_NEAR(o.find("x")->as_number(), 2.0, 0.0);
    Json a = Json::array();
    a.push(Json::boolean(true));
    a.push(Json::null());
    CHECK_EQ(a.items().size(), static_cast<size_t>(2));
    CHECK(a.items()[0].is_bool());
    CHECK(Json::null().is_null());
    CHECK(Json().is_null());
}

TEST(json_type_names) {
    CHECK_EQ(Json::type_name(Json::Type::Null), std::string("null"));
    CHECK_EQ(Json::type_name(Json::Type::Bool), std::string("a boolean"));
    CHECK_EQ(Json::type_name(Json::Type::Number), std::string("a number"));
    CHECK_EQ(Json::type_name(Json::Type::String), std::string("text"));
    CHECK_EQ(Json::type_name(Json::Type::Array), std::string("a list"));
    CHECK_EQ(Json::type_name(Json::Type::Object), std::string("an object"));
}

TEST(json_dump_round_trips) {
    const char* text =
        "{\"n\": 1.5, \"i\": 42, \"big\": 1e20, \"s\": \"a\\\"b\\\\c\\n\\t\\r\\u0001\", \"t\": true, "
        "\"z\": null, \"arr\": [1, 2, 3], \"e\": [], \"o\": {}, \"nest\": {\"k\": [true]}}";
    Json a = Json::parse(text);
    for (int indent : {0, 2, 4}) {
        Json b = Json::parse(a.dump(indent));
        CHECK_EQ(b.dump(0), a.dump(0));
    }
    CHECK_EQ(Json::parse("[]").dump(2), std::string("[]"));
    CHECK_EQ(Json::parse("{}").dump(2), std::string("{}"));
    CHECK_EQ(Json::number(3).dump(0), std::string("3"));
    CHECK_EQ(Json::number(0.25).dump(0), std::string("0.25"));
    CHECK_EQ(Json::string("x").dump(0), std::string("\"x\""));
}
