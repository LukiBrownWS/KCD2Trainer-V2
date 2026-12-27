// INDEP-1: one feature's failure disables only it, and nothing a server or companion does touches a game
// feature. Each game feature (player toggles, game actions, the ESP scanner, the Single Player item grant)
// works out its own availability, at use, from two things it can observe - the game's script channel and
// the KCD:MP client's script guard - never from a bulk switch, and never from a server/companion. The
// trainer's own interface (crosshair, overlay, hotkeys) and the local item catalogue need none of it.
#include "test.hpp"

#include "contracts/availability.hpp"
#include "engine/esp_scan.hpp"
#include "engine/player_features.hpp"
#include "engine/script_channel.hpp"
#include "engine/sp_game_actions.hpp"
#include "engine/sp_item_grant.hpp"

using namespace kt;

namespace {
// A script channel that simply is not there (what a "dead script channel" looks like to a feature).
struct DeadChannel final : IScriptChannel {
    bool ensure_out_cvar() override { return false; }
    bool exec_lua(const std::string&, const char*) override { return false; }
    std::string read_out() override { return {}; }
    void write_out(const char*) override {}
};
bool has(const std::string& s, const char* x) { return s.find(x) != std::string::npos; }
}  // namespace

TEST(a_game_feature_waits_for_its_own_channel_then_becomes_available_by_itself) {
    DeadChannel ch;
    PlayerFeatures f(ch, [] { return true; });  // scripts allowed (not a KCD:MP session)
    f.set_runtime_ready([] { return false; });  // the engine is not attached yet
    PlayerFeaturesView v = f.view();
    CHECK(!v.available);
    CHECK(!v.reason.empty());               // it says why, next to itself
    CHECK(!f.view().on[0]);                 // and a toggle flipped now is refused
    f.set_toggle(PlayerToggle::GodMode, true);
    CHECK(!f.view().on[0]);
    f.set_runtime_ready([] { return true; });  // the engine is ready: no central switch had to tell it
    CHECK(f.view().available);
}

TEST(a_game_feature_reports_the_kcdmp_guard_by_itself_not_from_a_push) {
    DeadChannel ch;
    PlayerFeatures mp(ch, [] { return false; });  // the client's guard blocks client scripts
    mp.set_runtime_ready([] { return true; });
    const PlayerFeaturesView v = mp.view();
    CHECK(!v.available);
    CHECK(has(v.reason, "KCD:MP"));  // the guard is named; no bulk switch pushed this reason in
}

TEST(one_features_own_failure_disables_only_it) {
    DeadChannel ch;
    const auto ready = [] { return true; };
    const auto sp = [] { return true; };
    PlayerFeatures player(ch, sp);
    player.set_runtime_ready(ready);
    EspScanner esp(ch, sp);
    esp.set_runtime_ready(ready);
    ScriptItemGrantService grant(ch, sp, [] { return 0.0; });
    grant.set_runtime_ready(ready);
    CHECK(player.view().available);
    CHECK(esp.unavailable_reason().empty());
    CHECK(grant.view().available);

    esp.set_unavailable("skan ciągle się nie udaje");  // only the ESP scanner failed
    CHECK_EQ(esp.unavailable_reason(), std::string("skan ciągle się nie udaje"));
    CHECK(player.view().available);  // the player toggles are untouched
    CHECK(grant.view().available);   // so is item granting

    grant.set_unavailable("hook failed");  // and only the grant service
    CHECK(!grant.view().available);
    CHECK_EQ(grant.view().unavailable_reason, std::string("hook failed"));
    CHECK(player.view().available);
    CHECK(esp.unavailable_reason() == std::string("skan ciągle się nie udaje"));
}

TEST(game_features_depend_on_the_game_alone_never_on_a_server_or_companion) {
    DeadChannel ch;
    const auto ready = [] { return true; };
    PlayerFeatures f(ch, [] { return true; });
    f.set_runtime_ready(ready);
    ScriptGameActions actions(ch, f, [] { return true; }, [] { return 0.0; });
    actions.set_runtime_ready(ready);
    // No companion, no HTTP, no server was ever involved: with the game's channel ready the features are
    // available, full stop. (A silent companion lives in a separate object the features never consult.)
    CHECK(f.view().available);
    CHECK(actions.view().available);
}

TEST(the_trainer_interface_and_the_item_catalogue_need_no_script_channel) {
    RuntimeInputs blocked;              // nothing the game offers is there...
    blocked.client_blocks_scripts = true;
    blocked.local_data_ready = true;    // ...but the local files were read
    // A dead script channel leaves the crosshair, overlay and hotkeys (ClientLocal) and the item catalogue
    // (LocalData) fully usable: the acceptance for INDEP-1.
    CHECK(feature_availability(FeatureProvider::ClientLocal, blocked).available);
    CHECK(feature_availability(FeatureProvider::LocalData, blocked).available);
    CHECK(!feature_availability(FeatureProvider::GameRuntime, blocked).available);
}
