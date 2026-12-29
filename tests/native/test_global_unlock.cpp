// GLOBAL-UNLOCK audit (queue task 112): one test that walks the whole option inventory of the program
// and fails if any visible option is not actually connected to a real implementation. It locks in the
// invariants the task asks for so a future change cannot silently re-introduce a dead button, an
// unregistered action, an action with no implementation, a wrong status, or a feature that is wired in
// the UI but still marked unavailable in the registry.
//
// Scope note: this audit covers the Single Player / client-local side of the program, which is the part
// that runs through the game's own documented script channel and the local overlay. The server-service
// features (companion kt_vitals / kt_grant, item grant) keep working against the user's own companion /
// local server exactly as before; this test does not touch and does not weaken any client or server
// protection - see docs/DECISIONS.md D29.
#include "test.hpp"

#include <array>
#include <string>

#include "config/options.hpp"
#include "contracts/game_actions.hpp"
#include "engine/player_features.hpp"
#include "engine/script_channel.hpp"
#include "engine/sp_game_actions.hpp"
#include "features/registry.hpp"
#include "render/hotkeys.hpp"
#include "render/menu_model.hpp"

using namespace kt;
using namespace kt::render;

namespace {

// The generic "this feature is unavailable" body build_sp_action_chunk falls back to only for an action
// with no real implementation (ActionKind::Fly / Count). Its presence in a supported action's script would
// mean a button that does nothing.
constexpr const char* kStubMarker = "ta funkcja jest niedostępna";

// A valid, in-range action for each kind, so build/validate exercise the real body - not a rejection.
GameAction valid_action(ActionKind k) {
    GameAction a;
    a.kind = k;
    switch (k) {
        case ActionKind::SetHealth:
        case ActionKind::SetStamina:
        case ActionKind::SetEnergy:
        case ActionKind::SetNourishment: a.a = 100; break;
        case ActionKind::SetStat: a.a = 10; a.text = kStats[0].id; break;
        case ActionKind::SetSkill: a.a = 10; a.text = kSkills[0].id; break;
        case ActionKind::RaiseAll: a.a = 10; break;
        case ActionKind::TeleportTo: a.a = 0; a.b = 0; a.c = 0; a.has_z = true; break;
        case ActionKind::TeleportForward: a.a = 5; break;
        case ActionKind::SetHour: a.a = 12; break;
        case ActionKind::SkipHours: a.a = 1; break;
        case ActionKind::SetTimeRatio: a.a = 15; break;
        case ActionKind::SetWeather: a.a = 1; a.text = kWeather[0].id; break;
        case ActionKind::SetRain: a.a = 0; break;
        case ActionKind::SuperJump: a.a = 0; break;
        case ActionKind::Fly: a.a = 0; break;
        default: a.a = 0; break;  // the no-value actions (heal, cure, teleport_marker, max_*, ...)
    }
    return a;
}

// A script channel that records that a chunk was really handed to it; it never answers (read_out empty),
// so no action is ever falsely shown as confirmed.
struct RecordingChannel final : IScriptChannel {
    int calls = 0;
    std::string last;
    bool ensure_out_cvar() override { return true; }
    bool exec_lua(const std::string& chunk, const char*) override {
        ++calls;
        last = chunk;
        return true;
    }
    std::string read_out() override { return {}; }
    void write_out(const char*) override {}
};

bool is_supported_action(ActionKind k) {
    // Mirrors ScriptGameActions' supported set: every kind is dispatched except Fly (the legacy flight
    // action; noclip/PlayerToggle::Noclip is the real one) and the Count sentinel.
    return k != ActionKind::Fly && k != ActionKind::Count;
}

}  // namespace

// Every action the service supports builds a real script body - never the generic "unavailable" stub.
// Catches "action with no implementation": a new ActionKind added to the enum and the UI but left out of
// the dispatch switch would fall through to the stub and fail here.
TEST(every_supported_action_builds_a_real_implementation_not_a_stub) {
    for (int i = 0; i < kActionKinds; ++i) {
        const auto k = static_cast<ActionKind>(i);
        if (!is_supported_action(k)) continue;
        const GameAction a = valid_action(k);
        CHECK_EQ(validate_action(a), std::string());  // the audit itself built a valid action
        const std::string chunk = build_sp_action_chunk(a);
        if (chunk.find(kStubMarker) != std::string::npos)
            kt_test::fail(__FILE__, __LINE__, std::string("action '") + action_id(k) + "' has no implementation body");
    }
}

// Submitting every supported action really reaches the script channel (the full submit -> main-tick ->
// exec path), proving the button is wired end to end, not just that a body string exists.
TEST(every_supported_action_reaches_the_script_channel_when_submitted) {
    RecordingChannel ch;
    double clock = 1.0;  // submit and the tick share one clock, so an action is never dropped as "expired"
    PlayerFeatures toggles(ch, [] { return true; });
    ScriptGameActions actions(ch, toggles, [] { return true; }, [&clock] { return clock; });
    actions.set_runtime_ready([] { return true; });
    actions.set_repairable_items([] { return std::vector<RepairableItem>{{"deadbeef-0000-0000-0000-000000000000", 4}}; });
    for (int i = 0; i < kActionKinds; ++i) {
        const auto k = static_cast<ActionKind>(i);
        if (!is_supported_action(k)) continue;
        const int before = ch.calls;
        const std::string why = actions.submit(valid_action(k));
        if (!why.empty()) {
            kt_test::fail(__FILE__, __LINE__, std::string("action '") + action_id(k) + "' refused: " + why);
            continue;
        }
        actions.on_main_tick(clock);
        clock += 1.0;
        if (ch.calls <= before)
            kt_test::fail(__FILE__, __LINE__, std::string("action '") + action_id(k) + "' never reached the script channel");
    }
    // Fly is deliberately not supported: submitting it is refused, never a silent no-op.
    CHECK(!actions.submit({ActionKind::Fly, 0, 0, 0, false, {}}).empty());
}

// Every player toggle adds its own real script piece when switched on. Catches a toggle that is listed but
// contributes nothing to the game pass (a dead switch).
TEST(every_player_toggle_adds_a_real_script_piece) {
    const std::string baseline = build_player_pass_chunk(PlayerPass{});
    for (int i = 0; i < kPlayerToggles; ++i) {
        const auto t = static_cast<PlayerToggle>(i);
        PlayerPass p;
        p.toggles[static_cast<std::size_t>(i)] = true;
        p.value[static_cast<std::size_t>(i)] = toggle_info(t).preset;
        const std::string chunk = build_player_pass_chunk(p);
        const std::string marker = std::string("try('") + player_toggle_id(t) + "'";
        if (chunk.find(marker) == std::string::npos)
            kt_test::fail(__FILE__, __LINE__, std::string("toggle '") + player_toggle_id(t) + "' adds no script piece");
        CHECK(chunk != baseline);
    }
}

// Every player toggle is registered, and registered as Tested - never left NotImplemented / Unavailable
// while the switch is live in the UI. Toggle ids are the registry ids, so this is a direct check.
TEST(every_player_toggle_is_registered_tested) {
    const FeatureRegistry reg = build_default_registry();
    for (int i = 0; i < kPlayerToggles; ++i) {
        const char* id = player_toggle_id(static_cast<PlayerToggle>(i));
        const FeatureDescriptor* f = reg.find(id);
        if (!f) {
            kt_test::fail(__FILE__, __LINE__, std::string("toggle '") + id + "' is not in the registry");
            continue;
        }
        if (f->status != FeatureStatus::Tested)
            kt_test::fail(__FILE__, __LINE__, std::string("toggle '") + id + "' is wired in the UI but not Tested in the registry");
    }
}

// Every action that has its own registry id is registered Tested - no action that is live in the UI is
// still marked unavailable/not-implemented in the registry (a "wrong status" / "falsely locked" bug).
TEST(every_ui_action_with_a_registry_id_is_tested) {
    const FeatureRegistry reg = build_default_registry();
    const auto tested = [&reg](const char* id) {
        const FeatureDescriptor* f = reg.find(id);
        if (!f) {
            kt_test::fail(__FILE__, __LINE__, std::string("registry id '") + id + "' missing");
            return;
        }
        if (f->status != FeatureStatus::Tested)
            kt_test::fail(__FILE__, __LINE__, std::string("registry id '") + id + "' is live in the UI but not Tested");
    };
    for (const char* id : {"sword.max_weapon_skills", "ranged.max_marksmanship", "damage.kill_target", "damage.heal_target",
                           "player.heal", "player.restore_needs", "player.wash", "items.repair_all", "player.clear_wanted",
                           "player.super_jump", "player.unlock_all_perks", "world.teleport_marker", "world.teleport_forward",
                           "world.reveal_map", "world.save_game", "world.time_ratio", "world.freeze_time", "world.fast_travel_anywhere",
                           "activities.max_thievery", "activities.max_alchemy", "activities.max_craftsmanship", "activities.max_survival",
                           "horse.heal", "horse.summon", "horse.mount", "horse.dismount", "horse.inventory", "horse.max_stats",
                           "dog.feed", "dog.cancel", "items.own_stolen", "items.remove_stolen",
                           "overlay.esp", "overlay.crosshair", "items.browser"})
        tested(id);
}

// The UI surfaces exactly the set of actions the service supports: nothing supported is left without a UI
// control (a working feature nobody can reach), and nothing drawn is unsupported (a dead button). The
// expected set is the explicit inventory of every action control in the program.
TEST(the_ui_surfaces_exactly_the_supported_actions) {
    std::array<bool, kActionKinds> in_ui{};
    const auto mark = [&in_ui](ActionKind k) { in_ui[static_cast<std::size_t>(k)] = true; };
    using A = ActionKind;
    // render/player_features_panel.cpp (Stan postaci / Atrybuty / Umiejętności cards)
    for (A k : {A::SetHealth, A::SetStamina, A::SetEnergy, A::SetNourishment, A::SetStat, A::SetSkill, A::RaiseAll, A::UnlockAllPerks})
        mark(k);
    // render/world_panel.cpp (Teleportacja / Czas / Pogoda / Mapa i zapis)
    for (A k : {A::TeleportTo, A::TeleportForward, A::TeleportMarker, A::SetHour, A::SkipHours, A::SetTimeRatio, A::SetWeather,
                A::SetRain, A::RevealMap, A::SaveGame, A::QuickSave})
        mark(k);
    // render/player_features_panel + menu_model survival/sword/ranged/damage/stealth/ruch/progress pages
    for (A k : {A::Heal, A::RestoreNeeds, A::Wash, A::RepairAll, A::StopBleeding, A::HealInjuries, A::CurePoison, A::SoberUp,
                A::CureAlcoholism, A::RemoveOvereating, A::CurePlague, A::CureAll, A::MaxWeaponSkills, A::MaxMarksmanship,
                A::KillTarget, A::HealTarget, A::ClearWanted, A::SuperJump, A::MaxActivitySkills})
        mark(k);
    // render/main_window.cpp "horse" page (SP-7): the player's own mount
    for (A k : {A::HorseHeal, A::HorseSummon, A::HorseMount, A::HorseDismount, A::HorseInventory, A::HorseMaxStats})
        mark(k);
    // render/main_window.cpp "dog" page (SP-8): the player's own dog
    for (A k : {A::DogFeed, A::DogCancel})
        mark(k);
    // render/main_window.cpp survival page "Kradzione rzeczy" card (SP-9): the player's own inventory
    for (A k : {A::ItemsOwnStolen, A::ItemsRemoveStolen})
        mark(k);

    RecordingChannel ch;
    PlayerFeatures toggles(ch, [] { return true; });
    ScriptGameActions actions(ch, toggles, [] { return true; }, [] { return 0.0; });
    const GameActionsView v = actions.peek();
    for (int i = 0; i < kActionKinds; ++i) {
        const auto k = static_cast<ActionKind>(i);
        if (k == ActionKind::Count) continue;
        if (v.supports(k) != in_ui[static_cast<std::size_t>(i)])
            kt_test::fail(__FILE__, __LINE__,
                          std::string("action '") + action_id(k) + "': supported=" + (v.supports(k) ? "1" : "0") +
                              " but in_ui=" + (in_ui[static_cast<std::size_t>(i)] ? "1" : "0"));
    }
}

// Cross-check with the menu metadata: every id a page or card declares resolves to a toggle, action or
// option (a handler). This complements test_menu_model's own copy of the check from the global-unlock side.
TEST(every_menu_page_and_card_id_has_a_handler) {
    const auto resolves = [](const std::string& id) {
        PlayerToggle t;
        ActionKind k;
        return find_toggle(id, t) || find_action(id, k) || find_option(id) != nullptr;
    };
    for (const Page& p : pages())
        for (const std::string& id : p.ids)
            if (!resolves(id)) kt_test::fail(__FILE__, __LINE__, std::string("page ") + p.id + ": id '" + id + "' has no handler");
    for (const MenuCard& card : menu_cards())
        for (const std::string& id : card.ids)
            if (!resolves(id))
                kt_test::fail(__FILE__, __LINE__, std::string("card ") + card.page + "/" + card.title + ": id '" + id + "' has no handler");
}
