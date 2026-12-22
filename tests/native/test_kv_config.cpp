#include "test.hpp"

#include "core/kv_config.hpp"

TEST(kv_config_parses_keys_comments_and_whitespace) {
    const auto kv = kt::parse_kv_config("# comment\n; other\n companion_port = 27880 \r\nlua_probe=off\n\nbad line\n=novalue\n");
    CHECK_EQ(kv.size(), static_cast<std::size_t>(2));
    CHECK_EQ(kv.at("companion_port"), std::string("27880"));
    CHECK_EQ(kv.at("lua_probe"), std::string("off"));
}

TEST(kv_config_later_keys_override_and_keys_are_lowercased) {
    const auto kv = kt::parse_kv_config("Companion_Port=1\ncompanion_port=2\n");
    CHECK_EQ(kv.at("companion_port"), std::string("2"));
}

TEST(kv_config_parse_port) {
    CHECK_EQ(kt::parse_port("27880"), 27880);
    CHECK_EQ(kt::parse_port("0"), 0);
    CHECK_EQ(kt::parse_port("65536"), 0);
    CHECK_EQ(kt::parse_port("12a"), 0);
    CHECK_EQ(kt::parse_port(""), 0);
    CHECK_EQ(kt::parse_port("-5"), 0);
}
