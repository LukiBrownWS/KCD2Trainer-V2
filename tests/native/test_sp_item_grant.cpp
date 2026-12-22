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
    int creates = 0, give = 5;
    int show_after_counts = 0;  // counts that still see the old amount (deferred add)
    std::string flag = "ok";
    bool ready = true, player = true, dies = false;
    std::string last_create;
    std::function<void()> on_create;
    bool ensure_out_cvar() override { return ready; }
    bool exec_lua(const std::string& c, const char*) override {
        if (c == "System.SetCVar('kt_out', 'ready')") return out = "ready", true;
        if (!player) return out = "no_player", true;
        if (c.find("CreateItem") != std::string::npos) {
            ++creates;
            last_create = c;
            if (on_create) on_create();
            if (dies) return out = "started," + std::to_string(have), false;
            out = "created," + std::to_string(have) + "," + flag;
            return true;
        }
        if (show_after_counts-- > 0) return out = "count," + std::to_string(have), true;
        out = "count," + std::to_string(have + (creates ? give : 0));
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
    SinglePlayerItemGrantService svc{game, [this] { return sp; }, [this] { return now; },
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
    CHECK(t.find("Added 5x Jaspis") != std::string::npos);
    CHECK(t.find("server") == std::string::npos);
    CHECK(rig.logs.size() == 2 && rig.logs[0].find("creating") != std::string::npos &&
          rig.logs[1].find("granted") != std::string::npos);
}

TEST(sp_grant_waits_for_a_late_item_but_never_creates_twice) {
    Rig rig;
    rig.game.show_after_counts = 5;
    CHECK(rig.svc.submit(jasper()).empty());
    CHECK(!rig.svc.submit(jasper()).empty());  // double click
    rig.run(5);
    CHECK(rig.svc.view().current.state == GrantState::Granted);
    CHECK_EQ(rig.game.creates, 1);
}

TEST(sp_grant_no_false_success) {
    for (const int give : {0, 3, 9}) {
        Rig rig;
        rig.game.give = give;
        CHECK(rig.svc.submit(jasper()).empty());
        rig.run(6);
        CHECK(rig.svc.view().current.state == GrantState::GrantedUnconfirmed);
        CHECK(describe_grant_result(rig.svc.view().current).find("Added") == std::string::npos);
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

TEST(sp_grant_refuses_without_channel_player_or_in_multiplayer) {
    Rig a;
    a.game.ready = false;
    CHECK(a.svc.submit(jasper()).empty());
    a.run(1);
    CHECK_EQ(a.svc.view().current.code, std::string("no_channel"));
    Rig b;
    b.game.player = false;
    CHECK(b.svc.submit(jasper()).empty());
    b.run(1);
    // the ready probe is answered, the create chunk reports no player
    CHECK_EQ(b.svc.view().current.code, std::string("no_player"));
    Rig c;
    c.sp = false;
    CHECK(c.svc.submit(jasper()).empty());
    c.run(1);
    CHECK_EQ(c.svc.view().current.code, std::string("not_single_player"));
    CHECK_EQ(a.game.creates + b.game.creates + c.game.creates, 0);
    Rig d;
    d.svc.set_unavailable("hook failed");
    CHECK_EQ(d.svc.submit(jasper()), std::string("hook failed"));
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

TEST(sp_grant_stops_running_lua_when_the_session_turns_multiplayer) {
    Rig rig;
    rig.game.on_create = [&rig] { rig.sp = false; };
    CHECK(rig.svc.submit(jasper()).empty());
    rig.run(1);
    CHECK(rig.svc.view().current.state == GrantState::Unknown);
}

TEST(sp_grant_validation_batch_cancel_and_expiry) {
    Rig rig;
    ItemGrantRequest q = jasper();
    q.quest = true;
    CHECK(rig.svc.submit(q).find("quest") != std::string::npos);
    q = jasper();
    q.quality = 3;  // max_quality defaults to 1
    CHECK(rig.svc.submit(q).find("quality") != std::string::npos);
    CHECK(!rig.svc.submit(jasper(0)).empty());
    ItemGrantRequest bad = jasper();
    bad.item_id = "x') os.exit() --";
    CHECK(!rig.svc.submit(bad).empty());
    CHECK(rig.svc.submit_batch({jasper(), bad, jasper()}).empty());
    rig.run(10);
    CHECK_EQ(rig.svc.view().batch.granted, 2);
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
    if (!dir || !*dir) return;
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
