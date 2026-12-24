#include "test.hpp"

#include <cstdint>
#include <optional>
#include <vector>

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

// --- KCD:MP 0.54.0 migration (DECISIONS.md D16): which client build is in the process -----------------

namespace {
// A synthetic VS_VERSIONINFO payload: some leading bytes, then the 52-byte VS_FIXEDFILEINFO.
std::vector<unsigned char> version_resource(std::uint32_t ms, std::uint32_t ls, std::size_t lead = 40) {
    std::vector<unsigned char> b(lead, 0x20);
    const std::uint32_t fixed[13] = {0xFEEF04BDu, 0x00010000u, ms, ls, ms, ls, 0x3F, 0, 0x40004, 1, 0, 0, 0};
    const unsigned char* p = reinterpret_cast<const unsigned char*>(fixed);
    for (std::size_t i = 0; i < sizeof(fixed); ++i) b.push_back(p[i]);
    return b;
}
}  // namespace

TEST(mp_client_version_read_from_a_version_resource) {
    auto r = version_resource((0u << 16) | 54u, (0u << 16) | 0u);
    CHECK_EQ(kt::file_version_from_resource(r.data(), r.size()), std::string("0.54.0"));
    r = version_resource((0u << 16) | 53u, (2u << 16) | 7u);  // a fourth component is kept, never dropped
    CHECK_EQ(kt::file_version_from_resource(r.data(), r.size()), std::string("0.53.2.7"));
}

TEST(mp_client_version_rejects_missing_or_truncated_resources) {
    CHECK_EQ(kt::file_version_from_resource(nullptr, 0), std::string());
    const std::vector<unsigned char> junk(200, 0x41);
    CHECK_EQ(kt::file_version_from_resource(junk.data(), junk.size()), std::string());
    auto r = version_resource(54u, 0u);
    CHECK_EQ(kt::file_version_from_resource(r.data(), r.size() - 4), std::string());  // cut inside the struct
    // the signature at an unaligned offset is a coincidence, not a header
    r = version_resource(54u, 0u, 41);
    CHECK_EQ(kt::file_version_from_resource(r.data(), r.size()), std::string());
}

TEST(mp_client_protocol_follows_the_published_release_table) {
    CHECK(kt::kcdmp_protocol_for_version("0.54.0") == std::optional<int>(138));
    CHECK(kt::kcdmp_protocol_for_version("0.53.0") == std::optional<int>(138));
    CHECK(kt::kcdmp_protocol_for_version("0.52.1") == std::optional<int>(128));
    CHECK(kt::kcdmp_protocol_for_version("0.52.0") == std::optional<int>(128));
    CHECK(kt::kcdmp_protocol_for_version("0.51.1") == std::optional<int>(126));
    // never guessed: a build the table does not list has no protocol
    CHECK(!kt::kcdmp_protocol_for_version("0.55.0"));
    CHECK(!kt::kcdmp_protocol_for_version("0.54.0.1"));
    CHECK(!kt::kcdmp_protocol_for_version(""));
}

TEST(mp_session_keeps_the_client_version_it_is_given) {
    auto s = classify_session(true, L"KingdomCome.exe -KcdMp_connect h:7777", "0.54.0");
    CHECK_EQ(s.client_version, std::string("0.54.0"));
    s = classify_session(true, L"KingdomCome.exe");
    CHECK(s.client_version.empty());
}
