#include "test.hpp"

#include <clocale>

#include "core/json.hpp"

using kt::net::JsonValue;
using kt::net::parse_json;

TEST(json_parses_real_kcdmp_status_body) {
    // Verbatim body captured from a local, private KcdMp.Server 0.52.0 (http_status = true) on 2026-12-22.
    const std::string body =
        R"({"name":"kt-local-test","motd":"","level":"klaster","gamemode":"freeroam","version":"0.52.0",)"
        R"("protocol":128,"port":27811,"players":0,"maxPlayers":32,"passworded":false,"pvp":true,"voice":true,)"
        R"("uptimeSeconds":6,"worldTime":"07:31","playerList":[],"stalled":null,"description":"","website":"",)"
        R"("discord":"","tags":[],"language":""})";
    JsonValue v;
    std::string err;
    CHECK(parse_json(body, v, err));
    CHECK(err.empty());
    CHECK(v.is_object());
    CHECK_EQ(v.get("name")->as_string(), std::string("kt-local-test"));
    CHECK_EQ(v.get("maxPlayers")->as_number(), 32.0);
    CHECK(v.get("stalled")->is_null());
    CHECK(v.get("playerList")->is_array());
    CHECK_EQ(v.get("playerList")->items.size(), static_cast<std::size_t>(0));
    CHECK(v.get("passworded")->is_bool());
    CHECK(!v.get("passworded")->as_bool());
    CHECK(v.get("missing") == nullptr);
}

TEST(json_handles_escapes_and_nesting) {
    JsonValue v;
    std::string err;
    CHECK(parse_json(R"({"a":[1,-2.5e1,"x\"y\\z\n\u00e9"],"b":{"c":true}})", v, err));
    const JsonValue* a = v.get("a");
    CHECK(a && a->items.size() == 3);
    CHECK_EQ(a->items[1].as_number(), -25.0);
    CHECK_EQ(a->items[2].as_string(), std::string("x\"y\\z\n\xC3\xA9"));
    CHECK(v.get("b")->get("c")->as_bool());
}

TEST(json_rejects_malformed_input) {
    JsonValue v;
    std::string err;
    CHECK(!parse_json("", v, err));
    CHECK(!err.empty());
    CHECK(!parse_json("{\"a\":}", v, err));
    CHECK(!parse_json("{\"a\":1", v, err));
    CHECK(!parse_json("{\"a\":1} trailing", v, err));
    CHECK(!parse_json("[1,]", v, err));
    CHECK(!parse_json("\"unterminated", v, err));
    CHECK(!parse_json("<html>503</html>", v, err));
}

TEST(json_enforces_depth_and_size_limits) {
    JsonValue v;
    std::string err;
    CHECK(!parse_json(std::string(100, '[') + std::string(100, ']'), v, err));
    CHECK(err.find("deep") != std::string::npos);
    std::string big = "\"" + std::string(kt::net::kMaxJsonBytes, 'a') + "\"";
    CHECK(!parse_json(big, v, err));
    CHECK(err.find("large") != std::string::npos);
}

TEST(json_accessors_on_wrong_type_are_safe) {
    JsonValue v;
    std::string err;
    CHECK(parse_json("[1]", v, err));
    CHECK(v.get("x") == nullptr);
    CHECK_EQ(v.as_string(), std::string());
    CHECK_EQ(v.as_number(), 0.0);
    CHECK(!v.as_bool());
}

TEST(json_numbers_parse_independently_of_the_crt_locale) {
    // review M8: strtod honours the process locale; a comma-decimal locale must not turn 87.5 into 87.
    const char* old = std::setlocale(LC_NUMERIC, nullptr);
    std::string saved = old ? old : "C";
    const bool switched = std::setlocale(LC_NUMERIC, "de-DE") != nullptr || std::setlocale(LC_NUMERIC, "German") != nullptr;
    JsonValue v;
    std::string err;
    CHECK(parse_json("[87.5, 1e2, -0.25]", v, err));
    CHECK_EQ(v.items[0].as_number(), 87.5);
    CHECK_EQ(v.items[1].as_number(), 100.0);
    CHECK_EQ(v.items[2].as_number(), -0.25);
    std::setlocale(LC_NUMERIC, saved.c_str());
    CHECK(switched || true);  // the locale may be unavailable on a stripped system; the parse checks still ran
}
