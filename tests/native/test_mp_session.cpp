#include "test.hpp"

#include "data/mp_session.hpp"

using kt::GameMode;
using kt::classify_session;
using kt::parse_kcdmp_connect;

TEST(mp_session_parses_connect_argument) {
    // Same shape as KcdMp_launcher's real command line (values here are synthetic test data).
    const auto ep = parse_kcdmp_connect(
        L"\"C:\\Games\\KingdomCome.exe\" -KcdMp_connect 203.0.113.7:7777 -KcdMp_name \"Test Name\" +map kutnohorsko");
    CHECK(ep.has_value());
    CHECK_EQ(ep->host, std::string("203.0.113.7"));
    CHECK_EQ(ep->port, 7777);
}

TEST(mp_session_parses_hostname_and_bracketed_ipv6) {
    auto ep = parse_kcdmp_connect(L"x.exe -KcdMp_connect play.example.org:27801");
    CHECK(ep && ep->host == "play.example.org" && ep->port == 27801);
    ep = parse_kcdmp_connect(L"x.exe -KcdMp_connect [2001:db8::1]:7777");
    CHECK(ep && ep->host == "2001:db8::1" && ep->port == 7777);
}

TEST(mp_session_rejects_bad_connect_values) {
    CHECK(!parse_kcdmp_connect(L"x.exe"));
    CHECK(!parse_kcdmp_connect(L"x.exe -KcdMp_connect"));
    CHECK(!parse_kcdmp_connect(L"x.exe -KcdMp_connect host"));
    CHECK(!parse_kcdmp_connect(L"x.exe -KcdMp_connect host:0"));
    CHECK(!parse_kcdmp_connect(L"x.exe -KcdMp_connect host:99999"));
    CHECK(!parse_kcdmp_connect(L"x.exe -KcdMp_connect ho/st:7777"));
    CHECK(!parse_kcdmp_connect(L"x.exe -KcdMp_connect h\u00f3st:7777"));
    CHECK(!parse_kcdmp_connect(L"x.exe -NotKcdMp_connect host:7777"));
}

TEST(mp_session_parses_quoted_player_name) {
    const auto name = kt::parse_kcdmp_name(L"x.exe -KcdMp_connect h:1 -KcdMp_name \"Jan Z\u00e9\" +map x");
    CHECK(name.has_value());
    CHECK_EQ(*name, std::string("Jan Z\xC3\xA9"));
    CHECK(!kt::parse_kcdmp_name(L"x.exe -KcdMp_connect h:1"));
}

TEST(mp_session_classifies_modes) {
    auto s = classify_session(false, L"KingdomCome.exe");
    CHECK(s.mode == GameMode::SinglePlayer);
    s = classify_session(true, L"KingdomCome.exe");  // client loaded, no connect argument
    CHECK(s.mode == GameMode::Multiplayer);
    CHECK(!s.endpoint);
    s = classify_session(false, L"KingdomCome.exe -KcdMp_connect h:7777");
    CHECK(s.mode == GameMode::Multiplayer);
    CHECK(s.endpoint && s.endpoint->port == 7777);
    CHECK(s.kcdmp_module_loaded == false);
}

TEST(mp_session_mode_names) {
    CHECK_EQ(std::string(kt::to_string(GameMode::SinglePlayer)), std::string("single-player"));
    CHECK_EQ(std::string(kt::to_string(GameMode::Multiplayer)), std::string("multiplayer (KCD:MP)"));
}
