// Single Player item grant against a FAKE script channel (not the game).
#include "test.hpp"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <stdexcept>
#include <string>

#include "engine/sp_item_grant.hpp"

using namespace kt;

namespace {
const char* kJasper = "e0db7ff2-cde0-455f-9af8-ce4f39055196";

struct FakeGame final : IScriptChannel {
    std::string out;
    long long have = 2;
    int creates = 0, give = 5, lua_calls = 0;
    bool unreadable = false;  // the inventory cannot be counted
    int show_after_counts = 0;  // counts that still see the old amount (deferred add)
    std::string flag = "ok";
    bool ready = true, player = true, dies = false, each_create_adds = false;
    std::string last_create;
    std::function<void()> on_create;
    bool ensure_out_cvar() override { return ready; }
    bool exec_lua(const std::string& c, const char*) override {
        ++lua_calls;
        if (c == "System.SetCVar('kt_out', 'ready')") return out = "ready", true;
        if (!player) return out = "no_player", true;
        if (unreadable) return out = "count_failed", true;
        if (c.find("CreateItem") != std::string::npos) {
            ++creates;
            last_create = c;
            if (on_create) on_create();
            if (dies) return out = "started," + std::to_string(have), false;
            out = "created," + std::to_string(have) + "," + flag;
            if (each_create_adds) have += give;
            return true;
        }
        if (show_after_counts-- > 0) return out = "count," + std::to_string(have), true;
        out = "count," + std::to_string(have + (each_create_adds ? 0 : creates ? give : 0));
        return true;
    }
    std::string read_out() override { return out; }
    void write_out(const char* t) override { out = t; }
};

struct Rig {
    FakeGame game;
    bool sp = true;
    double now = 10;
    std::vector<std::string> logs;
    ScriptItemGrantService svc{game, [this] { return sp; }, [this] { return now; },
                                     [this](const std::string& l) { logs.push_back(l); }};
    Rig() { svc.set_unavailable(""); }
    void run(double s) {
        for (double t = 0; t < s; t += 0.1) svc.on_main_tick(now += 0.1);
    }
};

ItemGrantRequest jasper(int amount = 5) {
    ItemGrantRequest r;
    r.item_id = kJasper;
    r.item_name = "Jaspis";
    r.amount = amount;
    return r;
}
}  // namespace

// KCD:MP: only the server adds items (DECISIONS.md D7, D9).
TEST(sp_grant_runs_no_lua_in_a_multiplayer_session) {
    Rig mp;
    mp.sp = false;
    CHECK(mp.svc.submit(jasper()).empty());
    mp.run(1);
    CHECK_EQ(mp.svc.view().current.code, std::string("not_single_player"));
    CHECK_EQ(mp.game.lua_calls, 0);
    Rig unreadable;  // no item can be added without counting: one refusal, not one per item
    unreadable.game.unreadable = true;
    CHECK(unreadable.svc.submit_batch({jasper(), jasper(), jasper()}).empty());
    unreadable.run(2);
    CHECK_EQ(unreadable.svc.view().batch.refused, 1);
    CHECK_EQ(unreadable.svc.view().batch.not_sent, 2);
    Rig late;  // the session turns out to be KCD:MP after the create
    late.game.on_create = [&late] { late.sp = false; };
    CHECK(late.svc.submit(jasper()).empty());
    late.run(1);
    CHECK(late.svc.view().current.state == GrantState::Unknown);
}

TEST(sp_grant_adds_and_confirms_by_the_inventory_count) {
    Rig rig;
    CHECK(rig.svc.submit(jasper()).empty());
    CHECK_EQ(rig.game.creates, 0);  // the UI thread never runs Lua
    rig.run(1);
    const auto v = rig.svc.view();
    CHECK(v.local && !v.busy);
    CHECK(v.current.state == GrantState::Granted);
    CHECK_EQ(v.current.before, 2LL);
    CHECK_EQ(v.current.after, 7LL);
    CHECK_EQ(rig.game.creates, 1);
    CHECK(rig.game.last_create.find("CreateItem(id, 1.000000, 5)") != std::string::npos);
    const std::string t = describe_grant_result(v.current);
    CHECK(t.find("Dodano 5") != std::string::npos);
    CHECK(t.find("server") == std::string::npos);
    CHECK(rig.logs.size() == 2 && rig.logs[0].find("creating") != std::string::npos &&
          rig.logs[1].find("granted") != std::string::npos);
}

TEST(sp_grant_waits_for_a_late_item_but_never_creates_twice) {
    Rig rig;
    rig.game.show_after_counts = 5;
    CHECK(rig.svc.submit(jasper()).empty());
    rig.run(5);
    CHECK(rig.svc.view().current.state == GrantState::Granted);
    CHECK_EQ(rig.game.creates, 1);
}

TEST(sp_grant_clicks_while_busy_are_queued_not_refused) {
    Rig rig;
    CHECK(rig.svc.submit(jasper()).empty());
    CHECK(rig.svc.submit(jasper()).empty());
    CHECK(rig.svc.submit_batch({jasper(), jasper()}).empty());
    CHECK_EQ(rig.svc.view().batch.total, 4);
    rig.game.each_create_adds = true;
    rig.run(5);
    CHECK_EQ(rig.game.creates, 4);
    CHECK_EQ(rig.svc.view().batch.granted, 4);
    CHECK_EQ(rig.svc.view().history.size(), std::size_t(4));
    CHECK(rig.svc.submit(jasper()).empty());  // idle again: a new count starts
    CHECK_EQ(rig.svc.view().batch.total, 1);
}

TEST(sp_grant_large_batches_and_amounts_are_accepted) {
    Rig rig;
    rig.game.each_create_adds = true;
    CHECK(rig.svc.submit_batch(std::vector<ItemGrantRequest>(300, jasper())).empty());
    rig.run(60);
    CHECK_EQ(rig.svc.view().batch.granted, 300);
    rig.game.give = 20000;
    CHECK(rig.svc.submit(jasper(20000)).empty());  // the server's 5000 per call is not a Single Player limit
    rig.run(2);
    CHECK(rig.svc.view().current.state == GrantState::Granted);
}

TEST(sp_grant_no_false_success) {
    for (const int give : {0, 3, 9}) {
        Rig rig;
        rig.game.give = give;
        CHECK(rig.svc.submit(jasper()).empty());
        rig.run(6);
        CHECK(rig.svc.view().current.state == GrantState::GrantedUnconfirmed);
        // the program writes Polish; an unconfirmed grant must never claim "Dodano"
        CHECK(describe_grant_result(rig.svc.view().current).find("Dodano") == std::string::npos);
        CHECK_EQ(rig.game.creates, 1);
    }
    Rig refused;
    refused.game.give = 0;
    refused.game.flag = "false";
    CHECK(refused.svc.submit(jasper()).empty());
    refused.run(6);
    CHECK(refused.svc.view().current.state == GrantState::Refused);
    Rig dies;
    dies.game.dies = true;
    CHECK(dies.svc.submit(jasper()).empty());
    dies.run(6);
    CHECK(dies.svc.view().current.state == GrantState::Unknown);
    CHECK_EQ(dies.game.creates, 1);
}

// SPFIX-1: a class that lives only in a KCD:MP server mod cannot be created by the base game. With no
// increment it is refused on the first count, naming the mod - not waited out for the confirm window and
// ended in a bare "NIE potwierdzono" as it was in the real game of 2026-12-27.
TEST(sp_grant_refuses_a_mod_only_class_at_once_naming_the_mod) {
    Rig rig;
    rig.game.give = 0;  // the base game creates nothing for a class it does not know
    ItemGrantRequest r = jasper(1);
    r.base_game_known = false;
    r.origin = "server mod ashes";
    CHECK(rig.svc.submit(r).empty());
    rig.run(1);  // one second, far below kSpGrantConfirmSeconds
    const auto v = rig.svc.view();
    CHECK(v.current.state == GrantState::Refused);
    CHECK_EQ(v.current.code, std::string("unknown_mod_item"));
    const std::string t = describe_grant_result(v.current);
    CHECK(t.find("moda serwera") != std::string::npos);
    CHECK(t.find("ashes") != std::string::npos);
    CHECK(t.find("Dodano") == std::string::npos);
    CHECK(!v.busy);
}

// A player who actually has the mod installed in the base game still gets the real increment -> Granted.
TEST(sp_grant_a_mod_class_present_in_the_game_still_confirms) {
    Rig rig;
    rig.game.give = 1;  // the class is in fact installed here: the count grows
    ItemGrantRequest r = jasper(1);
    r.base_game_known = false;
    r.origin = "server mod ashes";
    CHECK(rig.svc.submit(r).empty());
    rig.run(1);
    CHECK(rig.svc.view().current.state == GrantState::Granted);
}

// A whole series of mod-only items is refused quickly, not one 3-second wait per item (300 s for 100).
TEST(sp_grant_series_of_mod_items_does_not_wait_out_each_confirm_window) {
    Rig rig;
    rig.game.give = 0;
    std::vector<ItemGrantRequest> batch;
    for (int i = 0; i < 100; ++i) {
        ItemGrantRequest r = jasper(1);
        r.base_game_known = false;
        r.origin = "server mod ashes";
        batch.push_back(r);
    }
    CHECK(rig.svc.submit_batch(batch).empty());
    rig.run(40);  // 100 * kSpGrantConfirmSeconds would be 300 s
    CHECK_EQ(rig.svc.view().batch.refused, 100);
    CHECK(!rig.svc.view().busy);
}

TEST(sp_grant_refuses_without_channel_or_player) {
    Rig a;
    a.game.ready = false;
    CHECK(a.svc.submit(jasper()).empty());
    a.run(1);
    CHECK_EQ(a.svc.view().current.code, std::string("no_channel"));
    Rig b;
    b.game.player = false;
    CHECK(b.svc.submit(jasper()).empty());
    b.run(1);
    CHECK_EQ(b.svc.view().current.code, std::string("no_player"));
    CHECK_EQ(a.game.creates + b.game.creates, 0);
    Rig d;
    d.svc.set_unavailable("hook failed");
    CHECK_EQ(d.svc.submit(jasper()), std::string("hook failed"));
}

// Real log of 2026-12-22: 5478 queued items were each refused with the same no_channel.
TEST(sp_grant_series_stops_when_the_refusal_concerns_every_item) {
    const auto stops = [](Rig& rig, const char* code) {
        CHECK(rig.svc.submit_batch(std::vector<ItemGrantRequest>(300, jasper())).empty());
        rig.run(2);
        const auto v = rig.svc.view();
        CHECK_EQ(v.current.code, std::string(code));
        CHECK_EQ(v.batch.refused, 1);
        CHECK_EQ(v.batch.not_sent, 299);
        CHECK_EQ(v.history.size(), std::size_t(1));
        CHECK(!v.busy);
        CHECK_EQ(rig.game.creates, 0);
    };
    Rig channel, player, mp;
    channel.game.ready = false;
    stops(channel, "no_channel");
    player.game.player = false;
    stops(player, "no_player");
    mp.sp = false;
    stops(mp, "not_single_player");
}

TEST(sp_grant_never_creates_twice_on_an_exception_or_reentry) {
    Rig thrown;
    thrown.game.on_create = [] { throw std::runtime_error("after the create"); };
    CHECK(thrown.svc.submit(jasper()).empty());
    for (int i = 0; i < 20; ++i) {
        try {
            thrown.run(0.1);
        } catch (const std::exception&) {  // tick_hook.cpp swallows it the same way
        }
    }
    CHECK_EQ(thrown.game.creates, 1);
    CHECK(!thrown.svc.view().busy);
    CHECK(thrown.svc.view().current.state == GrantState::Unknown);

    Rig nested;
    nested.game.on_create = [&nested] { nested.svc.on_main_tick(nested.now); };
    CHECK(nested.svc.submit(jasper()).empty());
    nested.run(1);
    CHECK_EQ(nested.game.creates, 1);
    CHECK(nested.svc.view().current.state == GrantState::Granted);
}

TEST(sp_grant_validation_batch_cancel_and_expiry) {
    Rig rig;
    ItemGrantRequest q = jasper();
    q.quality = 3;  // max_quality defaults to 1 → SP clamps to 1, submit succeeds
    CHECK(rig.svc.submit(q).empty());
    CHECK(!rig.svc.submit(jasper(0)).empty());
    ItemGrantRequest bad = jasper();
    bad.item_id = "x') os.exit() --";
    CHECK(!rig.svc.submit(bad).empty());
    CHECK(rig.svc.submit_batch({jasper(), bad, jasper()}).empty());
    rig.run(10);
    CHECK_EQ(rig.svc.view().batch.granted, 3);
    CHECK_EQ(rig.svc.view().batch.refused, 1);

    Rig paused;  // clicked, then the game did not run for a minute
    CHECK(paused.svc.submit(jasper()).empty());
    paused.now += 60;
    paused.run(1);
    CHECK(paused.svc.view().current.state == GrantState::NotDelivered);
    CHECK(paused.svc.submit(jasper()).empty());
    paused.svc.cancel_remaining();
    paused.run(1);
    CHECK(!paused.svc.view().busy);
    CHECK_EQ(paused.game.creates, 0);
}

TEST(sp_grant_health_bands_match_v1) {
    CHECK(sp_item_health(1, std::nullopt, std::nullopt) == 1.0);
    CHECK(sp_item_health(4, 4, 100) == 1.0);
    CHECK(sp_item_health(4, 1, 100) == 0.1);
    CHECK(std::abs(sp_item_health(4, 3, 50) - 0.45) < 1e-9);
    CHECK(std::abs(sp_item_health(2, 1, 100) - 1.0 / 3) < 1e-9);
}

// scripts/test.sh sets KT_DUMP_SP_GRANT and runs the real chunks in a Lua interpreter afterwards.
TEST(sp_grant_dump_chunks_when_requested) {
    const char* dir = std::getenv("KT_DUMP_SP_GRANT");
    if (!dir || !*dir) SKIP("needs KT_DUMP_SP_GRANT=<folder> (scripts/test.sh sets it)");
    const std::pair<const char*, std::string> files[] = {{"/sp_grant.lua", build_sp_grant_chunk(kJasper, 1.0, 5)},
                                                         {"/sp_count.lua", build_sp_count_chunk(kJasper)}};
    for (const auto& [name, text] : files) {
        std::FILE* f = std::fopen((std::string(dir) + name).c_str(), "wb");
        CHECK(f != nullptr);
        if (!f) return;
        std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
    }
}
