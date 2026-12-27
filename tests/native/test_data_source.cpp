#include "engine/sp_data_source.hpp"
#include "data/mp_data_source.hpp"
#include "engine/player_state_poll.hpp"
#include "test.hpp"

using namespace kt;

namespace {
// Minimal script channel for a PlayerStatePoller: returns whatever reply is set.
struct FakeChannel final : IScriptChannel {
    std::string reply, out;
    bool ensure_out_cvar() override { return true; }
    bool exec_lua(const std::string&, const char*) override { return out = reply, true; }
    std::string read_out() override { return out; }
    void write_out(const char* t) override { out = t; }
};
}  // namespace

TEST(single_player_data_source_honestly_reports_not_implemented) {
    ScriptDataSource sp;
    const IDataSource& source = sp;
    CHECK(source.status() == DataSourceStatus::NotImplemented);
    CHECK(!source.unavailable_reason().empty());
}

// STATE-1: with a poller wired up, status() tracks the real state - not a constant NotImplemented.
TEST(single_player_data_source_status_follows_the_poller) {
    FakeChannel ch;
    PlayerStatePoller poller(ch);
    ScriptDataSource sp(&poller);
    const IDataSource& source = sp;
    // Wired but not polled yet: Unavailable, with a reason, never Available.
    CHECK(source.status() == DataSourceStatus::Unavailable);
    CHECK(!source.unavailable_reason().empty());
    // A reply the game would give once a character is loaded: now Available, reason empty.
    ch.reply = "80,50";
    poller.poll_if_due(0.0);
    CHECK(source.status() == DataSourceStatus::Available);
    CHECK(source.unavailable_reason().empty());
    // The character unloads (no_player): back to Unavailable with the game's reason.
    ch.reply = "no_player";
    poller.poll_if_due(100.0);
    CHECK(source.status() == DataSourceStatus::Unavailable);
    CHECK(!source.unavailable_reason().empty());
}

TEST(multiplayer_data_source_honestly_reports_not_implemented) {
    MultiplayerDataSource mp;
    const IDataSource& source = mp;
    CHECK(source.status() == DataSourceStatus::NotImplemented);
    CHECK(!source.unavailable_reason().empty());
}

TEST(the_two_backends_are_independent_implementations_of_one_contract) {
    ScriptDataSource sp;
    MultiplayerDataSource mp;
    const IDataSource* a = &sp;
    const IDataSource* b = &mp;
    CHECK(a->unavailable_reason() != b->unavailable_reason());
}
