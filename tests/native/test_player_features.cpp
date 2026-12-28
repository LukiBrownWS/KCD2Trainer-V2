// Player features against a FAKE script channel (not the game).
#include "test.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "engine/player_features.hpp"
#include "engine/sp_game_actions.hpp"

using namespace kt;
namespace {
struct Fake final : IScriptChannel {
    std::string out, reply = "ok;|", last;
    std::vector<std::string> all;  // every chunk run, in order
    int runs = 0;
    bool ensure_out_cvar() override { return true; }
    bool exec_lua(const std::string& c, const char*) override { return ++runs, last = c, all.push_back(c), out = reply, true; }
    std::string read_out() override { return out; }
    void write_out(const char* t) override { out = t; }
};
struct Rig {
    Fake game;
    bool sp = true;
    double now = 10;
    std::vector<std::string> logs;
    PlayerFeatures f{game, [this] { return sp; }, [this](const std::string& l) { logs.push_back(l); }};
    Rig() { f.set_unavailable(""); }
    void tick(double dt = 0.1) { f.on_main_tick(now += dt); }
};
bool has(const std::string& s, const char* x) { return s.find(x) != std::string::npos; }
}  // namespace

TEST(player_cvars_are_put_back_without_a_character) {
    Rig r;
    r.f.set_toggle(PlayerToggle::EasySmithing, true);
    r.f.set_toggle(PlayerToggle::NoFallDamage, true);
    r.tick();
    r.f.all_off();
    r.game.reply = "no_player;|crafting.easy_smithing.off|";
    r.tick(1);
    CHECK(!r.f.at_rest());
    r.game.reply = "no_player;|";
    r.tick(1);
    CHECK(!r.f.at_rest());  // the buff sits on the character: that one waits for a load
    r.tick(1);
    CHECK(!has(r.game.last, "cvar_back('wh_pl") && has(r.game.last, "player.no_fall_damage.off"));
    r.game.reply = "ok;|";
    r.tick(1);
    CHECK(r.f.at_rest());
}

TEST(player_features_run_nothing_until_asked) {
    Rig r;
    for (int i = 0; i < 20; ++i) r.tick();
    CHECK_EQ(r.game.runs, 0);
    PlayerFeatures not_ready(r.game, [] { return true; });
    not_ready.set_runtime_ready([] { return false; });  // the engine's script channel is not ready yet
    not_ready.set_toggle(PlayerToggle::GodMode, true);
    CHECK(!not_ready.view().on[0]);
}

TEST(player_god_mode_buff_is_added_once_again_after_a_load_and_removed) {
    Rig r;
    r.f.set_toggle(PlayerToggle::GodMode, true);
    CHECK_EQ(r.game.runs, 0);  // the UI thread never runs Lua
    r.tick();
    CHECK(has(r.game.last, "AddBuff("));
    r.tick();
    CHECK(!has(r.game.last, "AddBuff(") && has(r.game.last, "SetState('health'"));
    r.tick(3);  // refreshed regularly, so any loaded save gets it back
    CHECK(has(r.game.last, "AddBuff("));
    r.f.set_toggle(PlayerToggle::GodMode, false);
    r.tick();
    CHECK(has(r.game.last, "s:RemoveAllBuffsByGuid(") && !has(r.game.last, "AddBuff("));
    const int runs = r.game.runs;
    r.tick(1);
    CHECK_EQ(r.game.runs, runs);
}

TEST(ammo_table_chunk_lists_the_classes_lowercased) {
    const std::string c = build_ammo_table_chunk({"ABCD1234-0000-4000-8000-000000000009", "feed-0000"});
    CHECK(has(c, "KT2AMMO = {}"));
    CHECK(has(c, "abcd1234-0000-4000-8000-000000000009"));
    CHECK(!has(c, "ABCD1234"));  // the uppercased form is never emitted
    CHECK(has(c, "feed-0000"));
    CHECK(has(c, "'loaded'"));
}

TEST(player_infinite_ammo_pushes_the_ammo_table_once_then_keeps_topping_up) {
    Rig r;
    r.f.set_ammo_classes([] { return std::vector<std::string>{"AAAA1111-0000-4000-8000-000000000001"}; });
    r.game.reply = "loaded";  // the push reports loaded
    r.f.set_toggle(PlayerToggle::InfiniteAmmo, true);
    r.tick();
    int pushes = 0;
    bool lower = false;
    for (const auto& c : r.game.all) {
        if (has(c, "KT2AMMO = {}")) ++pushes;
        lower = lower || has(c, "aaaa1111-0000-4000-8000-000000000001");
    }
    CHECK_EQ(pushes, 1);
    CHECK(lower);
    r.tick();  // already loaded: no second push
    pushes = 0;
    for (const auto& c : r.game.all) pushes += has(c, "KT2AMMO = {}") ? 1 : 0;
    CHECK_EQ(pushes, 1);
}

TEST(player_infinite_ammo_waits_for_the_catalogue_without_pushing_an_empty_table) {
    Rig r;
    r.f.set_ammo_classes([] { return std::vector<std::string>{}; });  // catalogue not ready
    r.f.set_toggle(PlayerToggle::InfiniteAmmo, true);
    for (int i = 0; i < 5; ++i) r.tick();
    for (const auto& c : r.game.all) CHECK(!has(c, "KT2AMMO = {}"));
}

TEST(player_toggle_turns_off_after_repeated_errors_but_survives_loading) {
    Rig r;
    r.f.set_toggle(PlayerToggle::InfiniteStamina, true);
    r.game.reply = "no_player";
    for (int i = 0; i < 100; ++i) r.tick(0.2);
    CHECK(r.f.view().on[1]);
    r.game.reply = "ok;|player.inf_stamina|";
    for (int i = 0; i < 100; ++i) r.tick(0.2);
    CHECK(!r.f.view().on[1]);
    CHECK(has(r.f.view().toggle_note[1], "wyłączono"));
}

// B: god mode reads a capped max as working - a soft note (Sent) with a caveat - and stays on across many
// passes. A real refusal would auto-off after 20 passes (2 s); this must not.
TEST(player_god_mode_capped_max_is_sent_and_stays_on) {
    Rig r;
    r.f.set_toggle(PlayerToggle::GodMode, true);
    r.game.reply = "ok;|player.god_mode:gra ogranicza maksimum zdrowia do 80.0000 – tryb boga działa w tym limicie|";
    const int i = static_cast<int>(PlayerToggle::GodMode);
    for (int k = 0; k < 100; ++k) r.tick(0.1);  // 10 s: far past the 2 s auto-off window
    CHECK(r.f.view().on[i]);
    CHECK(r.f.view().state[i] == FeatureState::Sent);
    CHECK(has(r.f.view().toggle_note[i], "ogranicza maksimum"));
}

TEST(player_infinite_stamina_capped_max_is_sent_and_stays_on) {
    Rig r;
    r.f.set_toggle(PlayerToggle::InfiniteStamina, true);
    r.game.reply = "ok;|player.inf_stamina:gra ogranicza maksimum wytrzymałości do 60.0000 – funkcja działa w tym limicie|";
    const int i = static_cast<int>(PlayerToggle::InfiniteStamina);
    for (int k = 0; k < 100; ++k) r.tick(0.1);
    CHECK(r.f.view().on[i] && r.f.view().state[i] == FeatureState::Sent);
    CHECK(has(r.f.view().toggle_note[i], "ogranicza maksimum"));
}

// B: a write that does nothing while the value keeps falling is a real Error (and will eventually auto-off).
TEST(player_god_mode_falling_despite_the_write_is_an_error) {
    Rig r;
    r.f.set_toggle(PlayerToggle::GodMode, true);
    r.game.reply = "ok;|player.god_mode=zdrowie dalej spada mimo ustawiania – tryb boga nie działa|";
    r.tick();
    const int i = static_cast<int>(PlayerToggle::GodMode);
    CHECK(r.f.view().state[i] == FeatureState::Error);
    CHECK(has(r.f.view().toggle_note[i], "zdrowie dalej spada"));
}

// C: ranged.infinite_ammo without the catalogue is Pending ("czekam na katalog przedmiotów"), never a quiet
// Sent; once the catalogue has failed to load it is Error.
TEST(player_infinite_ammo_is_pending_until_the_catalogue_then_error_on_failure) {
    Rig r;
    bool failed = false;
    r.f.set_ammo_classes([] { return std::vector<std::string>{}; });  // catalogue not ready
    r.f.set_ammo_failed([&failed] { return failed; });
    r.f.set_toggle(PlayerToggle::InfiniteAmmo, true);
    r.game.reply = "ok;|";
    r.tick();
    const int i = static_cast<int>(PlayerToggle::InfiniteAmmo);
    CHECK(r.f.view().state[i] == FeatureState::Pending);
    CHECK(has(r.f.view().toggle_note[i], "czekam na katalog"));
    failed = true;
    r.tick(0.6);  // past the toggle's own period, so it is re-evaluated
    CHECK(r.f.view().state[i] == FeatureState::Error);
    CHECK(has(r.f.view().toggle_note[i], "nie udało się wczytać"));
}

TEST(player_features_dump_chunk_when_requested) {
    const char* dir = std::getenv("KT_DUMP_SP_GRANT");
    if (!dir || !*dir) SKIP("needs KT_DUMP_SP_GRANT=<folder> (scripts/test.sh sets it)");
    PlayerPass all;
    for (int i = 0; i <= static_cast<int>(PlayerToggle::FastTravel); ++i) all.toggles[i] = true;
    all.add_god_buff = true;
    std::FILE* f = std::fopen((std::string(dir) + "/player_pass.lua").c_str(), "wb");
    CHECK(f != nullptr);
    if (!f) return;
    const std::string c = build_player_pass_chunk(all);
    std::fwrite(c.data(), 1, c.size(), f);
    std::fclose(f);
    const auto dump = [dir](const std::string& name, const std::string& code) {
        std::FILE* out = std::fopen((std::string(dir) + "/sp_" + name + ".lua").c_str(), "wb");
        CHECK(out != nullptr);
        if (!out) return;
        std::fwrite(code.data(), 1, code.size(), out);
        std::fclose(out);
    };
    // every toggle on its own, at 77 s (the Lua test moves that clock), and what switching it off runs
    for (int i = 0; i < kPlayerToggles; ++i) {
        PlayerPass one, off;
        one.toggles[i] = off.restore[i] = true;
        one.value[i] = toggle_info(static_cast<PlayerToggle>(i)).preset;
        one.now = off.now = 77;
        dump(player_toggle_id(static_cast<PlayerToggle>(i)), build_player_pass_chunk(one));
        dump(std::string(player_toggle_id(static_cast<PlayerToggle>(i))) + ".off", build_player_pass_chunk(off));
    }
    for (int k = static_cast<int>(ActionKind::Wash); k < kActionKinds; ++k) {
        GameAction act;
        act.kind = static_cast<ActionKind>(k);
        dump(action_id(act.kind), build_sp_action_chunk(act));
    }
    // SPFIX-1/SPFIX-2: set_stat/set_skill/raise_all need a name and a target level, so dump them with concrete
    // values; the Lua test runs them against a mock whose effective level is held below the base.
    GameAction set_stat;
    set_stat.kind = ActionKind::SetStat;
    set_stat.text = "strength";
    set_stat.a = 30;
    dump("set_stat", build_sp_action_chunk(set_stat));
    GameAction set_skill;
    set_skill.kind = ActionKind::SetSkill;
    set_skill.text = "fencing";
    set_skill.a = 30;
    dump("set_skill", build_sp_action_chunk(set_skill));
    GameAction raise_all;
    raise_all.kind = ActionKind::RaiseAll;
    raise_all.a = 30;
    dump("raise_all", build_sp_action_chunk(raise_all));
    const std::vector<RepairableItem> items = {{"AAAAAAAA-0000-4000-8000-000000000001", 4}, {"bbbbbbbb-0000-4000-8000-000000000002", 1}};
    dump("repair_table", build_sp_repair_table_chunk(items.data(), items.size(), true));
}

TEST(unlock_all_perks_reads_the_games_own_perk_table_and_adds_each) {
    // SP-4: the trainer supplies no perk GUIDs - it reads the game's own perk table through the Database
    // global (exactly V1's KT.db_rows('perk')) and AddPerk's each perk_id the player lacks.
    GameAction a;
    a.kind = ActionKind::UnlockAllPerks;
    const std::string c = build_sp_action_chunk(a);
    CHECK(has(c, "Database.LoadTable"));
    CHECK(has(c, "Database.GetTableInfo"));
    CHECK(has(c, "Database.GetTableLine"));
    CHECK(has(c, "row.perk_id"));
    CHECK(has(c, "s.HasPerk"));
    CHECK(has(c, "s.AddPerk"));
    // no literal perk GUID is baked into the chunk (36-char UUID with dashes)
    CHECK(!has(c, "AddPerk('"));
}

TEST(visuals_toggles_build_the_expected_chunks) {
    // SP-3 fov: the base is captured once and the value applied as a factor.
    PlayerPass fov;
    fov.toggles[static_cast<int>(PlayerToggle::Fov)] = true;
    fov.value[static_cast<int>(PlayerToggle::Fov)] = 1.25;
    const std::string c = build_player_pass_chunk(fov);
    CHECK(has(c, "GetViewCameraFov"));
    CHECK(has(c, "SetViewCameraFov(F.fov_base * 1.2500)"));
    // the four HUD elements are the game's own console variables, set and put back.
    for (const auto t : {PlayerToggle::HideHud, PlayerToggle::HideCompass, PlayerToggle::HideStats, PlayerToggle::HideCursorDot}) {
        PlayerPass on, off;
        on.toggles[static_cast<int>(t)] = true;
        off.restore[static_cast<int>(t)] = true;
        CHECK(has(build_player_pass_chunk(on), "cvar('wh_"));
        CHECK(has(build_player_pass_chunk(off), "cvar_back('wh_"));
    }
    // always clean washes the character.
    PlayerPass clean;
    clean.toggles[static_cast<int>(PlayerToggle::AlwaysClean)] = true;
    CHECK(has(build_player_pass_chunk(clean), "WashDirtAndBlood(1)"));
}

TEST(visuals_cvar_toggle_is_put_back_but_always_clean_leaves_nothing) {
    Rig r;
    r.f.set_toggle(PlayerToggle::HideHud, true);
    r.f.set_toggle(PlayerToggle::AlwaysClean, true);
    r.tick();
    CHECK(has(r.game.last, "cvar('wh_ui_ShowHud'") && has(r.game.last, "WashDirtAndBlood(1)"));
    r.f.all_off();
    r.game.reply = "ok;|";  // the put-back runs cleanly
    r.tick(1);
    CHECK(has(r.game.last, "cvar_back('wh_ui_ShowHud')"));  // the HUD cvar comes back
    CHECK(r.f.at_rest());  // always-clean had nothing to restore; the hud cvar is back
}

TEST(visuals_fov_value_stays_in_range) {
    CHECK_EQ(clamp_toggle_value(PlayerToggle::Fov, 10), 2.0);
    CHECK_EQ(clamp_toggle_value(PlayerToggle::Fov, 0), 0.4);
    CHECK_EQ(clamp_toggle_value(PlayerToggle::Fov, std::nan("")), 1.25);
    CHECK(toggle_info(PlayerToggle::Fov).has_value());
}

TEST(player_god_mode_failed_removal_is_retried_and_reported) {
    Rig r;
    r.f.set_toggle(PlayerToggle::GodMode, true);
    r.tick();
    r.f.set_toggle(PlayerToggle::GodMode, false);
    r.game.reply = "ok;|god_buff|";
    r.tick();
    const int runs = r.game.runs;
    r.tick(0.1);
    CHECK_EQ(r.game.runs, runs);  // throttled, not every frame
    r.game.reply = "ok;|";
    r.tick(0.6);
    CHECK_EQ(r.game.runs, runs + 1);
    r.tick(5);
    CHECK_EQ(r.game.runs, runs + 1);
    r.f.set_toggle(PlayerToggle::GodMode, true);
    r.f.set_toggle(PlayerToggle::GodMode, false);
    r.game.reply = "ok;|god_buff|";
    for (int i = 0; i < 100; ++i) r.tick(0.6);
    CHECK(has(r.f.view().toggle_note[0], "NIE udało się zdjąć"));
    bool logged = false;
    for (const auto& l : r.logs) logged = logged || has(l, "NIE udało się zdjąć");
    CHECK(logged);
}

TEST(player_features_run_no_lua_in_a_multiplayer_session) {
    Rig r;
    r.sp = false;
    r.f.set_toggle(PlayerToggle::GodMode, true);
    for (int i = 0; i < 30; ++i) r.tick();
    CHECK_EQ(r.game.runs, 0);
    CHECK(!r.f.view().on[0]);
}

TEST(sp_actions_run_no_lua_in_a_multiplayer_session) {
    Rig r;
    r.sp = false;
    std::vector<ActionNote> notes;
    ScriptGameActions actions(
        r.game, r.f, [&r] { return r.sp; }, [&r] { return r.now; }, [](const std::string&) {},
        [&notes](const GameAction&, const ActionNote& n) { notes.push_back(n); });
    actions.set_unavailable("");
    GameAction a;
    a.kind = ActionKind::Heal;
    CHECK(actions.submit(a).empty());
    actions.view();  // the window is open: the state would be read
    for (int i = 0; i < 30; ++i) actions.on_main_tick(r.now += 0.1);
    CHECK_EQ(r.game.runs, 0);
    CHECK(notes.size() == 1 && notes[0].outcome == ActionOutcome::Failed);
}

TEST(player_features_say_when_no_character_is_loaded) {
    Rig r;
    r.game.reply = "no_player";
    r.f.set_toggle(PlayerToggle::NoHunger, true);
    CHECK(r.logs.empty());  // the UI thread queues, the main thread writes
    r.tick();
    CHECK(r.f.view().waiting && !r.logs.empty());
    r.game.reply = "ok;|";
    r.tick(2);
    CHECK(!r.f.view().waiting);
}

TEST(player_toggle_info_is_complete_and_values_stay_in_range) {
    for (int i = 0; i < kPlayerToggles; ++i) {
        const ToggleInfo& t = toggle_info(static_cast<PlayerToggle>(i));
        CHECK(t.id && *t.id && t.label && *t.label && t.note && *t.note);
        if (t.has_value()) CHECK(t.preset >= t.lo && t.preset <= t.hi && *t.format);
    }
    CHECK_EQ(clamp_toggle_value(PlayerToggle::DamageDealt, 1e9), 20.0);
    CHECK_EQ(clamp_toggle_value(PlayerToggle::DamageTaken, 0), 1.0);  // it is a divisor
    CHECK_EQ(clamp_toggle_value(PlayerToggle::DamageDealt, std::nan("")), 2.0);
    Rig r;
    r.f.set_value(PlayerToggle::DamageDealt, 500);
    CHECK_EQ(r.f.view().value[static_cast<int>(PlayerToggle::DamageDealt)], 20.0);
}

TEST(player_toggle_that_changed_the_game_is_put_back_and_retried) {
    Rig r;
    r.f.set_toggle(PlayerToggle::EasySmithing, true);
    r.tick();
    CHECK(has(r.game.last, "wh_pl_BlacksmithPerfectStroke") && !r.f.at_rest());
    r.f.set_toggle(PlayerToggle::EasySmithing, false);
    r.game.reply = "ok;|crafting.easy_smithing.off|";
    r.tick();
    CHECK(has(r.game.last, "cvar_back('wh_pl_BlacksmithPerfectStroke')") && !r.f.at_rest());
    r.game.reply = "no_player";  // a load in between: not forgotten
    for (int i = 0; i < 60; ++i) r.tick(1);
    CHECK(!r.f.at_rest());
    r.game.reply = "ok;|";
    r.tick(1);
    CHECK(r.f.at_rest());
    const int runs = r.game.runs;
    r.tick(5);
    CHECK_EQ(r.game.runs, runs);
}

TEST(player_toggle_put_back_that_keeps_failing_is_reported) {
    Rig r;
    r.f.set_toggle(PlayerToggle::NoFallDamage, true);
    r.f.set_toggle(PlayerToggle::NoFallDamage, false);
    r.game.reply = "ok;|player.no_fall_damage.off|";
    for (int i = 0; i < 60; ++i) r.tick(1);
    CHECK(r.f.at_rest());
    CHECK(has(r.f.view().toggle_note[static_cast<int>(PlayerToggle::NoFallDamage)], "NIE udało się"));
}

TEST(player_all_off_leaves_nothing_behind) {
    Rig r;
    for (int i = 0; i < kPlayerToggles; ++i) r.f.set_toggle(static_cast<PlayerToggle>(i), true);
    r.tick();
    CHECK(has(r.game.last, "hits('kill'") && !has(r.game.last, "hits('dealt'"));  // one watcher is enough
    r.f.all_off();
    r.tick(1);
    CHECK(r.f.at_rest());
}

// INDEP-2 point 1: the SP->MP transition. Toggles are on while the channel works; then KCD:MP is detected
// (the gate closes) and all_off() must still clear the local state - no switch may be left showing a false
// ON - and no restore script may be sent, because the client guard has blocked client scripts.
TEST(player_all_off_clears_local_state_when_the_gate_is_closed_and_sends_no_script) {
    Rig r;  // sp = true: turn some toggles on with a working channel
    r.f.set_toggle(PlayerToggle::GodMode, true);
    r.f.set_toggle(PlayerToggle::HideHud, true);
    r.f.set_toggle(PlayerToggle::EasySmithing, true);
    r.tick();
    CHECK(r.f.view().on[0] && r.f.view().on[static_cast<int>(PlayerToggle::HideHud)]);
    const int runs_before = r.game.runs;

    r.sp = false;        // KCD:MP appears: scripts_allowed() turns false, the gate closes
    r.f.all_off();

    // Every local toggle is cleared regardless of the closed gate - nothing the quick bar / menu reads is ON.
    for (int i = 0; i < kPlayerToggles; ++i) CHECK(!r.f.view().on[i]);
    // And no client script runs: not one more Lua chunk is sent across many frames.
    for (int i = 0; i < 20; ++i) r.tick(1);
    CHECK_EQ(r.game.runs, runs_before);
    CHECK(r.f.at_rest());
    // The unavailability message is still the KCD:MP guard's, not a false "ready".
    CHECK(!r.f.view().available && has(r.f.view().reason, "KCD:MP"));
}

// INDEP-2 point 4: the four distinct unavailability states a game feature reports.
TEST(player_features_report_the_four_unavailability_states_distinctly) {
    Fake ch;
    // 1) the script channel is simply not ready yet (temporary): a "not yet" wording.
    PlayerFeatures not_ready(ch, [] { return true; });
    not_ready.set_runtime_ready([] { return false; });
    const std::string r1 = not_ready.view().reason;
    CHECK(!not_ready.view().available && has(r1, "jeszcze"));

    // 2) the engine attach gave up for good (permanent): a different reason, not the "not yet" one.
    PlayerFeatures failed(ch, [] { return true; });
    failed.set_runtime_ready([] { return false; });
    failed.set_runtime_failed([] { return true; });
    const std::string r2 = failed.view().reason;
    CHECK(!failed.view().available && !has(r2, "jeszcze") && !r2.empty() && r2 != r1);

    // 3) the KCD:MP client guard blocks client scripts.
    PlayerFeatures blocked(ch, [] { return false; });
    blocked.set_runtime_ready([] { return true; });
    CHECK(!blocked.view().available && has(blocked.view().reason, "KCD:MP"));

    // 4) the feature's own failure.
    PlayerFeatures own(ch, [] { return true; });
    own.set_runtime_ready([] { return true; });
    own.set_unavailable("gra ciągle odrzuca zmiany");
    CHECK(!own.view().available && own.view().reason == "gra ciągle odrzuca zmiany");
}

// STATE-1 acceptance: a click leaves the toggle Pending, never Active - nothing is confirmed until a read.
TEST(state1_a_click_is_pending_never_active) {
    Rig r;
    r.f.set_toggle(PlayerToggle::GodMode, true);
    CHECK(r.f.view().state[0] == FeatureState::Pending);
    for (int i = 0; i < kPlayerToggles; ++i) CHECK(r.f.view().state[i] != FeatureState::Active);
}

// STATE-1: Active only after a clean pass of a toggle that actually reads its effect back; a toggle the game
// gives nothing to confirm with is Sent, never Active.
TEST(state1_active_after_a_confirming_read_sent_without_a_probe) {
    Rig r;
    r.f.set_toggle(PlayerToggle::GodMode, true);     // has a probe (health read back)
    r.f.set_toggle(PlayerToggle::FastTravel, true);  // no probe (EnableFastTravel, no read-back)
    r.game.reply = "ok;|";
    r.tick();
    CHECK(r.f.view().state[static_cast<int>(PlayerToggle::GodMode)] == FeatureState::Active);
    CHECK(r.f.view().state[static_cast<int>(PlayerToggle::FastTravel)] == FeatureState::Sent);
}

// STATE-1 acceptance: the game's probe reports falling HP -> god_mode goes to Error at once (not after 20
// refusals), carrying the game's own reason, while it keeps trying.
TEST(state1_a_failed_probe_is_error_at_once_with_the_games_reason) {
    Rig r;
    r.f.set_toggle(PlayerToggle::GodMode, true);
    r.game.reply = "ok;|player.god_mode=zdrowie spada mimo trybu boga|";
    r.tick();
    const int i = static_cast<int>(PlayerToggle::GodMode);
    CHECK(r.f.view().state[i] == FeatureState::Error);
    CHECK(r.f.view().on[i]);  // still on, still retrying - just no longer pretending to work
    CHECK(has(r.f.view().toggle_note[i], "zdrowie spada mimo trybu boga"));
}

// STATE-1: the unlock_abilities "ON for ~38 s despite only refusals" bug - a refused toggle never reads Active.
TEST(state1_a_refused_toggle_never_shows_active_while_it_retries) {
    Rig r;
    r.f.set_toggle(PlayerToggle::AbilitiesUnlocked, true);
    r.game.reply = "ok;|progress.unlock_abilities=gra nie udostępnia konsoli|";
    const int idx = static_cast<int>(PlayerToggle::AbilitiesUnlocked);
    for (int i = 0; i < 10; ++i) {
        r.tick(0.3);
        CHECK(r.f.view().state[idx] != FeatureState::Active);
    }
    CHECK(r.f.view().state[idx] == FeatureState::Error);
}

// STATE-1: one toggle's state does not change another's.
TEST(state1_one_toggles_state_does_not_change_another) {
    Rig r;
    r.f.set_toggle(PlayerToggle::NoHunger, true);
    r.f.set_toggle(PlayerToggle::NoExhaustion, true);
    r.game.reply = "ok;|player.no_hunger=gra odrzuca|";  // only hunger failed
    r.tick();
    CHECK(r.f.view().state[static_cast<int>(PlayerToggle::NoHunger)] == FeatureState::Error);
    CHECK(r.f.view().state[static_cast<int>(PlayerToggle::NoExhaustion)] == FeatureState::Active);
}

// STATE-1: exactly 12 of the toggles confirm their effect; the rest (including the SP-4 ones) are
// Sent-on-success - they send a buff / an impulse / a HealBleeding the game gives nothing to read back.
TEST(state1_probe_classification) {
    int probes = 0;
    for (int i = 0; i < kPlayerToggles; ++i) probes += toggle_has_probe(static_cast<PlayerToggle>(i)) ? 1 : 0;
    CHECK_EQ(probes, 12);
    CHECK(toggle_has_probe(PlayerToggle::GodMode) && toggle_has_probe(PlayerToggle::InfiniteStamina));
    CHECK(!toggle_has_probe(PlayerToggle::Fov) && !toggle_has_probe(PlayerToggle::AbilitiesUnlocked));
    CHECK(!toggle_has_probe(PlayerToggle::InfiniteAmmo));  // the "quiet no-op" never claims Active
    CHECK(!toggle_has_probe(PlayerToggle::NoBleeding) && !toggle_has_probe(PlayerToggle::StealthInvisible));
}

// STATE-1: ActionOutcome and GrantState read through one model in the UI.
TEST(state1_action_outcome_maps_onto_the_one_model) {
    CHECK(state_of(ActionOutcome::Done) == FeatureState::Active);
    CHECK(state_of(ActionOutcome::Sent) == FeatureState::Sent);
    CHECK(state_of(ActionOutcome::Failed) == FeatureState::Error);
    CHECK(state_of(ActionOutcome::Queued) == FeatureState::Pending);
    CHECK(state_of(ActionOutcome::None) == FeatureState::Inactive);
}

TEST(sp_repair_needs_the_catalogue_and_sends_it_first) {
    Rig r;
    std::vector<ActionNote> notes;
    ScriptGameActions actions(
        r.game, r.f, [] { return true; }, [&r] { return r.now; }, nullptr,
        [&notes](const GameAction&, const ActionNote& n) { notes.push_back(n); });
    actions.set_unavailable("");
    GameAction a;
    a.kind = ActionKind::RepairAll;
    actions.submit(a);
    actions.on_main_tick(r.now += 0.1);
    CHECK_EQ(r.game.runs, 0);
    CHECK(notes.size() == 1 && notes[0].outcome == ActionOutcome::Failed);
    actions.set_repairable_items([] { return std::vector<RepairableItem>(900, {"aaaaaaaa-0000-4000-8000-000000000001", 4}); });
    actions.submit(a);
    r.game.reply = "loaded";
    actions.on_main_tick(r.now += 0.1);
    CHECK_EQ(r.game.runs, 4);  // three parts of the table, then the repair
    CHECK(has(r.game.last, "GetInventoryTable"));
}
