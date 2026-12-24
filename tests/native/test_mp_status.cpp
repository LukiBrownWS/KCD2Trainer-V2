#include "test.hpp"

#include "data/mp_status.hpp"

using kt::parse_server_status;
using kt::parse_vitals_reply;
using kt::VitalsOutcome;

namespace {
const char* kRealBody =
    R"({"name":"kt-local-test","motd":"","level":"klaster","gamemode":"freeroam","version":"0.52.0",)"
    R"("protocol":128,"port":27811,"players":0,"maxPlayers":32,"passworded":false,"pvp":true,"voice":true,)"
    R"("uptimeSeconds":6,"worldTime":"07:31","playerList":[],"stalled":null,"description":"","website":"",)"
    R"("discord":"","tags":[],"language":""})";
}

TEST(mp_status_parses_real_status_body) {
    const auto s = parse_server_status(200, kRealBody);
    CHECK(s.ok);
    CHECK(s.error.empty());
    CHECK_EQ(s.name, std::string("kt-local-test"));
    CHECK_EQ(s.level, std::string("klaster"));
    CHECK_EQ(s.gamemode, std::string("freeroam"));
    CHECK_EQ(s.version, std::string("0.52.0"));
    CHECK_EQ(s.players, 0);
    CHECK_EQ(s.max_players, 32);
    CHECK_EQ(s.uptime_seconds, 6L);
    CHECK_EQ(s.world_time, std::string("07:31"));
    CHECK(s.player_list.empty());
}

TEST(mp_status_reads_player_list_as_strings_or_name_objects) {
    auto s = parse_server_status(200, R"({"name":"n","players":2,"playerList":["Ann","Bob"]})");
    CHECK(s.ok && s.player_list.size() == 2 && s.player_list[1] == "Bob");
    s = parse_server_status(200, R"({"name":"n","players":1,"playerList":[{"name":"Ann","ping":20},7]})");
    CHECK(s.ok && s.player_list.size() == 1 && s.player_list[0] == "Ann");
    CHECK(s.player_list_shape_unrecognised);  // the bare 7 is not understood - said so, not guessed
}

TEST(mp_status_reads_the_protocol_of_a_real_0_54_0_server) {
    // Verbatim body captured 2026-12-24 from KcdMp.Server 0.54.0 (protocol 138), a private local copy.
    const char* body =
        R"({"name":"kt live test","motd":"","level":"klaster","gamemode":"live_gamemode","version":"0.54.0",)"
        R"("protocol":138,"port":7793,"players":0,"maxPlayers":32,"passworded":false,"pvp":true,"voice":true,)"
        R"("uptimeSeconds":5,"worldTime":"07:31","playerList":[],"stalled":null,"description":"","website":"",)"
        R"("discord":"","tags":[],"language":""})";
    const auto s = parse_server_status(200, body);
    CHECK(s.ok);
    CHECK_EQ(s.version, std::string("0.54.0"));
    CHECK_EQ(s.protocol, 138);
    CHECK_EQ(s.max_players, 32);
    // the 0.52.0 reference body carries its own protocol number, not 138
    CHECK_EQ(parse_server_status(200, kRealBody).protocol, 128);
}

TEST(mp_status_protocol_stays_unknown_when_absent_or_not_a_number) {
    CHECK_EQ(parse_server_status(200, R"({"name":"n"})").protocol, -1);
    CHECK_EQ(parse_server_status(200, R"({"name":"n","protocol":"138"})").protocol, -1);
    CHECK_EQ(parse_server_status(200, R"({"name":"n","protocol":-4})").protocol, -1);
    CHECK_EQ(parse_server_status(200, R"({"name":"n","protocol":1e30})").protocol, -1);
}

TEST(mp_status_missing_keys_stay_unknown) {
    const auto s = parse_server_status(200, R"({"name":"n"})");
    CHECK(s.ok);
    CHECK_EQ(s.players, -1);
    CHECK_EQ(s.max_players, -1);
    CHECK_EQ(s.uptime_seconds, -1L);
    CHECK(s.level.empty());
}

TEST(mp_status_error_cases) {
    auto s = parse_server_status(503, "");
    CHECK(!s.ok);
    CHECK(s.error.find("503") != std::string::npos);
    s = parse_server_status(404, "nope");
    CHECK(!s.ok && s.error.find("404") != std::string::npos);
    s = parse_server_status(200, "<html>");
    CHECK(!s.ok && s.error.find("JSON") != std::string::npos);
    s = parse_server_status(200, "[1,2]");
    CHECK(!s.ok && s.error.find("object") != std::string::npos);
}

TEST(mp_vitals_parses_linked_reply) {
    const auto v = parse_vitals_reply(
        200, R"({"v":1,"linked":true,"inWorld":true,"dead":false,"health":73.5,"maxHealth":100,"stamina":40,"maxStamina":120})");
    CHECK(v.outcome == VitalsOutcome::Ok);
    CHECK_EQ(v.health, 73.5);
    CHECK_EQ(v.max_health, 100.0);
    CHECK_EQ(v.stamina, 40.0);
    CHECK_EQ(v.max_stamina, 120.0);
    CHECK(v.in_world && !v.dead);
}

TEST(mp_vitals_not_in_world_is_its_own_outcome) {
    const auto v = parse_vitals_reply(200, R"({"v":1,"linked":true,"inWorld":false,"dead":false})");
    CHECK(v.outcome == VitalsOutcome::NotInWorld);
}

TEST(mp_vitals_refusals_are_named_not_masked) {
    CHECK(parse_vitals_reply(403, R"({"v":1,"error":"not_linked"})").outcome == VitalsOutcome::NotLinked);
    CHECK(parse_vitals_reply(429, R"({"v":1,"error":"rate_limited"})").outcome == VitalsOutcome::RateLimited);
    CHECK(parse_vitals_reply(400, R"({"v":1,"error":"bad_request"})").outcome == VitalsOutcome::ProtocolError);
    CHECK(parse_vitals_reply(200, R"({"v":2,"linked":true,"inWorld":true})").outcome == VitalsOutcome::ProtocolError);
    CHECK(parse_vitals_reply(200, R"({"v":1,"linked":true,"inWorld":true,"dead":false,"health":"x"})").outcome ==
          VitalsOutcome::ProtocolError);
    CHECK(parse_vitals_reply(200, "garbage").outcome == VitalsOutcome::ProtocolError);
}

TEST(mp_status_out_of_range_numbers_are_unknown) {
    const auto s = parse_server_status(200, R"({"name":"n","players":1e30,"maxPlayers":-5,"uptimeSeconds":9e18})");
    CHECK(s.ok);
    CHECK_EQ(s.players, -1);
    CHECK_EQ(s.max_players, -1);
    CHECK_EQ(s.uptime_seconds, -1L);
}
