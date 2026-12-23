// PlayerStatePoller against a fake IScriptChannel - no real game, no real script system.
#include "engine/player_state_poll.hpp"
#include "test.hpp"

using namespace kt;

namespace {

class FakeScriptChannel final : public IScriptChannel {
public:
    bool ensure_out_cvar() override {
        ++ensure_calls;
        return ensure_ok;
    }
    bool exec_lua(const std::string& code, const char*) override {
        ++exec_calls;
        last_code = code;
        return exec_ok;
    }
    std::string read_out() override {
        ++read_calls;
        return reply;
    }
    void write_out(const char* text) override { last_write = text; }

    bool ensure_ok = true;
    bool exec_ok = true;
    std::string reply = "50,75";
    std::string last_code;
    std::string last_write;
    int ensure_calls = 0;
    int exec_calls = 0;
    int read_calls = 0;
};

}  // namespace

TEST(player_state_poller_polls_immediately_on_the_first_call) {
    FakeScriptChannel channel;
    PlayerStatePoller poller(channel, /*poll_interval_seconds=*/10.0);
    PlayerState before = poller.snapshot();
    CHECK(!before.available);  // nothing cached yet

    poller.poll_if_due(0.0);
    PlayerState after = poller.snapshot();
    CHECK(after.available);
    CHECK_EQ(after.health, 50.0);
    CHECK_EQ(after.stamina, 75.0);
    CHECK_EQ(channel.exec_calls, 1);
}

TEST(player_state_poller_respects_the_throttle_interval) {
    FakeScriptChannel channel;
    PlayerStatePoller poller(channel, /*poll_interval_seconds=*/1.0);
    poller.poll_if_due(0.0);
    CHECK_EQ(channel.exec_calls, 1);

    poller.poll_if_due(0.5);  // before the interval elapses: no-op
    CHECK_EQ(channel.exec_calls, 1);

    poller.poll_if_due(1.0);  // interval elapsed: polls again
    CHECK_EQ(channel.exec_calls, 2);
}

TEST(player_state_poller_clears_the_channel_before_each_poll) {
    FakeScriptChannel channel;
    PlayerStatePoller poller(channel, 0.0);
    poller.poll_if_due(0.0);
    CHECK_EQ(channel.last_write, std::string(""));
}

TEST(player_state_poller_reports_unavailable_when_the_channel_is_not_ready) {
    FakeScriptChannel channel;
    channel.ensure_ok = false;
    PlayerStatePoller poller(channel, 0.0);
    poller.poll_if_due(0.0);
    PlayerState s = poller.snapshot();
    CHECK(!s.available);
    CHECK(!s.error.empty());
    CHECK_EQ(channel.exec_calls, 0);  // never even tries exec_lua without a ready channel
}

TEST(player_state_poller_reports_unavailable_when_exec_lua_itself_fails) {
    FakeScriptChannel channel;
    channel.exec_ok = false;
    PlayerStatePoller poller(channel, 0.0);
    poller.poll_if_due(0.0);
    PlayerState s = poller.snapshot();
    CHECK(!s.available);
    CHECK(!s.error.empty());
    CHECK_EQ(channel.read_calls, 0);  // never reads a reply that was never written
}

TEST(player_state_poller_surfaces_a_malformed_reply_as_unavailable_not_a_crash) {
    FakeScriptChannel channel;
    channel.reply = "garbage";
    PlayerStatePoller poller(channel, 0.0);
    poller.poll_if_due(0.0);
    CHECK(!poller.snapshot().available);
}

TEST(player_state_poller_sends_the_real_query_chunk) {
    FakeScriptChannel channel;
    PlayerStatePoller poller(channel, 0.0);
    poller.poll_if_due(0.0);
    CHECK_EQ(channel.last_code, build_player_state_query());
}

// KcdMp_client.dll can load after the tick hook was installed (DECISIONS.md D7).
TEST(player_state_poller_runs_no_lua_once_the_session_is_multiplayer) {
    FakeScriptChannel channel;
    bool sp = true;
    PlayerStatePoller poller(channel, 0.0, [&sp] { return sp; });
    poller.poll_if_due(0.0);
    CHECK(poller.snapshot().available);
    CHECK_EQ(channel.exec_calls, 1);
    sp = false;
    poller.poll_if_due(1.0);
    CHECK_EQ(channel.exec_calls, 1);
    CHECK_EQ(channel.ensure_calls, 1);
    CHECK(!poller.snapshot().available);  // no stale single-player values either
    CHECK(poller.snapshot().error.find("KCD:MP") != std::string::npos);
}
