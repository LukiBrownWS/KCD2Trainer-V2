// Pure logic: the Lua chunk sent to read health/stamina, and parsing of its reply. No game, no
// process, no engine needed.
#include "engine/player_state.hpp"
#include "test.hpp"

using namespace kt;

TEST(player_state_query_guards_against_no_player_and_uses_soul_get_state) {
    const std::string q = build_player_state_query();
    CHECK(q.find("player") != std::string::npos);
    CHECK(q.find("GetState") != std::string::npos);
    CHECK(q.find("'health'") != std::string::npos);
    CHECK(q.find("'stamina'") != std::string::npos);
    CHECK(q.find("pcall") != std::string::npos);        // never calls GetState unguarded
    CHECK(q.find("no_player") != std::string::npos);    // the guard's own sentinel
    CHECK(q.find("read_failed") != std::string::npos);  // the pcall-failure sentinel
}

TEST(player_state_reply_parses_two_numbers) {
    PlayerState s = parse_player_state_reply("63.5,40.25");
    CHECK(s.available);
    CHECK(s.error.empty());
    CHECK(s.health > 63.4 && s.health < 63.6);
    CHECK(s.stamina > 40.2 && s.stamina < 40.3);
}

TEST(player_state_reply_parses_integers_and_negative_looking_edge_values) {
    PlayerState s = parse_player_state_reply("0,100");
    CHECK(s.available);
    CHECK_EQ(s.health, 0.0);
    CHECK_EQ(s.stamina, 100.0);
}

TEST(player_state_reply_empty_string_is_no_reply) {
    PlayerState s = parse_player_state_reply("");
    CHECK(!s.available);
    CHECK(!s.error.empty());
}

TEST(player_state_reply_no_player_sentinel_is_reported_honestly) {
    PlayerState s = parse_player_state_reply("no_player");
    CHECK(!s.available);
    CHECK(s.error.find("player") != std::string::npos);
}

TEST(player_state_reply_read_failed_sentinel_is_reported_honestly) {
    PlayerState s = parse_player_state_reply("read_failed");
    CHECK(!s.available);
    CHECK(s.error.find("GetState") != std::string::npos);
}

TEST(player_state_reply_rejects_malformed_numbers_instead_of_guessing) {
    PlayerState s = parse_player_state_reply("12abc,34");
    CHECK(!s.available);
    CHECK(s.error.find("12abc,34") != std::string::npos);  // quotes the unexpected text verbatim
}

TEST(player_state_reply_rejects_missing_comma) {
    PlayerState s = parse_player_state_reply("63.5");
    CHECK(!s.available);
}

TEST(player_state_reply_rejects_comma_at_either_edge) {
    CHECK(!parse_player_state_reply(",63.5").available);
    CHECK(!parse_player_state_reply("63.5,").available);
}

TEST(player_state_reply_rejects_a_stale_or_unrelated_reply_rather_than_misreading_it) {
    PlayerState s = parse_player_state_reply("some,other,request,entirely");
    CHECK(!s.available);
}

// Independent review (Minor): strtod accepts "nan"/"inf" as fully-consumed, "valid" tokens - these
// must still be rejected as unavailable, never shown as a player stat.
TEST(player_state_reply_rejects_nan_and_infinity_rather_than_displaying_them) {
    CHECK(!parse_player_state_reply("nan,50").available);
    CHECK(!parse_player_state_reply("50,nan").available);
    CHECK(!parse_player_state_reply("inf,50").available);
    CHECK(!parse_player_state_reply("-inf,50").available);
}
