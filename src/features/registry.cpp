#include "features/registry.hpp"

#include <algorithm>
#include <array>
#include <iterator>

#include "contracts/game_actions.hpp"

namespace kt {

bool FeatureRegistry::add(FeatureDescriptor descriptor) {
    if (find(descriptor.id)) return false;
    entries_.push_back(std::move(descriptor));
    return true;
}

const FeatureDescriptor* FeatureRegistry::find(std::string_view id) const {
    for (const auto& f : entries_)
        if (f.id == id) return &f;
    return nullptr;
}

std::size_t FeatureRegistry::count(FeatureStatus status) const {
    std::size_t n = 0;
    for (const auto& f : entries_) n += f.status == status ? 1 : 0;
    return n;
}

namespace {

constexpr const char* kPortedReason =
    "ported from KCD2Trainer-SP v1 (Lua-bridge based); native V2 implementation not yet built";

// SP-1: the three sword features KCD2Trainer-SP (V1) itself never implemented - its own registry lists
// them as K::Unavailable (src/trainer/features/registry.cpp:27-29), with only i18n labels and no Lua. The
// game exposes no documented script call to force a block, chain combo attacks, or read the opponent's
// next move for an advice overlay; doing so would mean hooking the combat/input state machine, not a
// documented interface. Kept NotImplemented with the concrete reason (see docs/KNOWN_ISSUES.md, SP-1).
const char* ported_reason(std::string_view id) {
    if (id == "sword.auto_block")
        return "no documented game script call forces a guard/parry; V1 lists it as Unavailable (never "
               "built); would need a combat-state-machine hook, not a documented interface (KNOWN_ISSUES.md SP-1)";
    if (id == "sword.auto_combo")
        return "no documented game script call chains combo attacks; V1 lists it as Unavailable (never "
               "built); would need an input/animation hook, not a documented interface (KNOWN_ISSUES.md SP-1)";
    if (id == "sword.combat_advisor")
        return "no documented game script call exposes the opponent's next attack for an advice overlay; V1 "
               "lists it as Unavailable (never built); would need a combat-state hook (KNOWN_ISSUES.md SP-1)";
    // SP-2: aim assist has no counterpart in V1 at all (its lua/runtime/14_combat.lua defines no such
    // feature) and the game exposes no documented script call to bend a projectile's flight or lock the
    // aim onto a target; it would need a hook into the aiming/trajectory code, not a documented interface.
    if (id == "ranged.aim_assist")
        return "no counterpart in V1 and no documented game script call steers the aim or a projectile's "
               "flight; would need an aiming/trajectory hook, not a documented interface (KNOWN_ISSUES.md SP-2)";
    return kPortedReason;
}

// id, category, whether the feature uses the local overlay renderer.
// This does not determine feature availability or game mode.
struct Ported {
    const char* id;
    Category category;
    bool overlay;
};

constexpr std::array<Ported, 88> kPorted = {{
    {"sword.combat_stamina", Category::Sword, false},
    {"sword.exhaust_enemies", Category::Sword, false},
    {"sword.max_weapon_skills", Category::Sword, false},
    {"sword.auto_block", Category::Sword, false},
    {"sword.auto_combo", Category::Sword, false},
    {"sword.combat_advisor", Category::Sword, false},
    {"ranged.steady_aim", Category::Ranged, false},
    {"ranged.infinite_ammo", Category::Ranged, false},
    {"overlay.crosshair", Category::Ranged, true},
    {"ranged.max_marksmanship", Category::Ranged, false},
    {"ranged.aim_assist", Category::Ranged, false},
    {"damage.multiplier", Category::Damage, false},
    {"damage.one_hit_kill", Category::Damage, false},
    {"damage.taken", Category::Damage, false},
    {"damage.kill_target", Category::Damage, false},
    {"damage.heal_target", Category::Damage, false},
    {"overlay.esp", Category::Visuals, true},
    {"visuals.fov", Category::Visuals, false},
    {"visuals.hide_hud", Category::Visuals, false},
    {"visuals.hide_compass", Category::Visuals, false},
    {"visuals.hide_stats", Category::Visuals, false},
    {"visuals.hide_cursor_dot", Category::Visuals, false},
    {"visuals.always_clean", Category::Visuals, false},
    {"visuals.quest_esp", Category::Visuals, false},
    {"player.god_mode", Category::Player, false},
    {"player.inf_stamina", Category::Player, false},
    {"player.no_hunger", Category::Player, false},
    {"player.no_exhaustion", Category::Player, false},
    {"player.no_alcoholism", Category::Player, false},
    {"player.no_bleeding", Category::Player, false},
    {"player.no_fall_damage", Category::Player, false},
    {"player.regen", Category::Player, false},
    {"player.speed", Category::Player, false},
    {"player.noclip", Category::Player, false},
    {"player.super_jump", Category::Player, false},
    {"stealth.invisible", Category::Player, false},
    {"stealth.boost", Category::Player, false},
    {"player.heal", Category::Player, false},
    {"player.restore_needs", Category::Player, false},
    {"player.cure", Category::Player, false},
    {"player.wash", Category::Player, false},
    {"player.clear_wanted", Category::Player, false},
    {"player.max_all", Category::Player, false},
    {"player.unlock_all_perks", Category::Player, false},
    {"items.money_floor", Category::Items, false},
    {"items.repair_all", Category::Items, false},
    {"items.own_stolen", Category::Items, false},
    {"items.remove_stolen", Category::Items, false},
    {"world.time_ratio", Category::World, false},
    {"world.freeze_time", Category::World, false},
    {"world.fake_hour", Category::World, false},
    {"world.fast_travel_anywhere", Category::World, false},
    {"world.reveal_map", Category::World, false},
    {"world.teleport_marker", Category::World, false},
    {"world.teleport_forward", Category::World, false},
    {"world.save_game", Category::World, false},
    {"world.quick_save", Category::World, false},
    {"horse.god_mode", Category::Horse, false},
    {"horse.inf_stamina", Category::Horse, false},
    {"horse.speed", Category::Horse, false},
    {"horse.heal", Category::Horse, false},
    {"horse.summon", Category::Horse, false},
    {"horse.mount", Category::Horse, false},
    {"horse.dismount", Category::Horse, false},
    {"horse.inventory", Category::Horse, false},
    {"horse.max_stats", Category::Horse, false},
    {"horse.autopilot", Category::Horse, false},
    {"dog.god_mode", Category::Dog, false},
    {"dog.heal", Category::Dog, false},
    {"dog.feed", Category::Dog, false},
    {"dog.summon", Category::Dog, false},
    {"dog.attack_target", Category::Dog, false},
    {"dog.cancel", Category::Dog, false},
    {"dice.easy_ai", Category::Activities, false},
    {"dice.advantage", Category::Activities, false},
    {"dice.next_throw", Category::Activities, false},
    {"activities.infinite_lockpicks", Category::Activities, false},
    {"activities.lockpick_target", Category::Activities, false},
    {"activities.max_thievery", Category::Activities, false},
    {"activities.max_alchemy", Category::Activities, false},
    {"activities.max_craftsmanship", Category::Activities, false},
    {"activities.max_survival", Category::Activities, false},
    {"activities.auto_minigames", Category::Activities, false},
    {"trade.max_speech", Category::Trade, false},
    {"trade.restock_target", Category::Trade, false},
    {"trade.reputation_target", Category::Trade, false},
    {"trade.reputation_nearby", Category::Trade, false},
    {"trade.dialogue_helper", Category::Trade, false},
}};

constexpr const char* kEspPlannedReason =
    "planned Visuals ESP module (Stage 6); needs the native D3D12 renderer (Stage 2) and entity/data "
    "layer (Stage 4), neither built yet; not yet implemented";

constexpr const char* kEspReason =
    "engine/esp_scan reads the entities and the camera through the game's own Lua API on the main "
    "thread, render/overlay draws them; unavailable in a KCD:MP session, where it would reveal other "
    "players (the client script channel is blocked there anyway); unit-tested, not yet confirmed in the game";

// Concrete technical reason, with a doc pointer, instead of an arbitrary dismissal (OWNER-DIRECTIVE-
// ENFORCEMENT): other players' positions exist only server-side in KCD:MP, but through a documented,
// authorized API, so the feature is NotImplemented (feasible, to be built), not Unavailable.
constexpr const char* kPlayerEspReason =
    "other players' positions exist only server-side in KCD:MP: IPlayer.Position / GetPlayerPos, YawDeg, "
    "Velocity, IsPlayerInWorld (kcdmp-054-docs/c-plugins.txt, server functions), reachable through the "
    "operator's own companion on the user's authoritative server - the client script channel the Single "
    "Player ESP uses is blocked by the KCD:MP guard and never worked around. Not built yet: the kt_vitals "
    "companion serves only the linked player's own vitals/inventory (no all-players position endpoint), and "
    "the own client camera matrix needed to project world positions to screen is client-side and blocked, so "
    "the feasible authorized form is a server-fed bearing/distance radar from the own player's "
    "GetPlayerPos+YawDeg; planned, not implemented";

struct New {
    const char* id;
    Category category;
    FeatureProvider provider;
    const char* reason;
};

constexpr std::array<New, 17> kNew = {{
    {"mp.own_character_info", Category::Player, FeatureProvider::ServerService,
     "Stage 2B MP: the player's own server-authoritative health/stamina (GetPlayerHealth/"
     "GetPlayerStamina of their own pid) from the server operator's kt_vitals companion, linked by the "
     "request's address matched to GetPlayerIP (no chat command; refused when ambiguous); unit- and mock-integration-tested, not yet confirmed on a real server"},
    {"mp.own_inventory_browser", Category::Items, FeatureProvider::ServerService,
     "the player's own inventory as the server records it (GetPlayerInventory of the linked pid) from the "
     "server operator's kt_vitals companion (endpoint since 2.2.0; linked by address without a chat "
     "command since 2.4.0 - 2.3.0 never matched on a real server); unit- and mock-integration-tested, not yet confirmed "
     "with a joined player"},
    {"mp.item_catalog", Category::Items, FeatureProvider::LocalData,
     "served by items.browser - the item tables read straight from Tables.pak and the "
     "KCD:MP server mods on disk (no Lua, no game memory); unit-tested and checked against the real "
     "local game data, not yet confirmed in a game session"},
    {"mp.session_info", Category::System, FeatureProvider::ServerService,
     "Stage 2B MP: server name/level/game mode/version/players/uptime from KCD:MP's documented "
     "http_status JSON endpoint (TCP, same port as the game), plus the client build (version resource of "
     "KcdMp_client.dll) and both protocol numbers; unit-tested and checked against a real local "
     "KcdMp.Server 0.54.0 (protocol 138; 0.52.0 before); the status was read in real game sessions with client "
     "0.53.0 (2026-12-23) and 0.54.0 (2026-12-25, log only); the panel's values not yet confirmed by the user"},
    {"mp.camera_fov", Category::Visuals, FeatureProvider::ServerService,
     "KCD:MP 0.54.0 documents no way to change the field of view of the player's own free-look camera: the "
     "only fov parameter is on SetCamera (KcdMp-client.d.lua) / SetPlayerCamera (c-plugins.txt), which take "
     "over the view with a fixed camera placed at a point looking at another (fov nil = the player's own); "
     "there is no documented call to set the player's own camera fov, and client scripts are limited by the "
     "KCD:MP guard (checked against kcdmp-054-docs, 2026-12-27)"},
    {"mp.function_availability_diagnostics", Category::System, FeatureProvider::ClientLocal,
     "the Status page lists why each unavailable function is unavailable, every reason once "
     "(render/diagnostics_model, UI-1); unit-tested, not yet confirmed in a game session"},
    {"visuals.npc_esp", Category::Visuals, FeatureProvider::GameRuntime, kEspReason},
    {"visuals.animal_esp", Category::Visuals, FeatureProvider::GameRuntime, kEspReason},
    {"visuals.horse_esp", Category::Visuals, FeatureProvider::GameRuntime, kEspReason},
    {"visuals.loot_esp", Category::Visuals, FeatureProvider::GameRuntime, kEspReason},
    {"visuals.quest_esp_v2", Category::Visuals, FeatureProvider::GameRuntime, kEspPlannedReason},
    {"visuals.box_esp", Category::Visuals, FeatureProvider::GameRuntime, kEspReason},
    {"visuals.name_esp", Category::Visuals, FeatureProvider::GameRuntime, kEspReason},
    {"visuals.distance_esp", Category::Visuals, FeatureProvider::GameRuntime, kEspReason},
    {"visuals.snaplines", Category::Visuals, FeatureProvider::GameRuntime, kEspReason},
    {"visuals.world_markers", Category::Visuals, FeatureProvider::GameRuntime, kEspPlannedReason},
    {"visuals.player_esp", Category::Visuals, FeatureProvider::ServerService, kPlayerEspReason},
}};

}  // namespace

FeatureRegistry build_default_registry() {
    FeatureRegistry registry;
    for (const Ported& p : kPorted) {
        const std::string_view id = p.id;
        constexpr std::string_view kDone[] = {"player.heal", "player.restore_needs", "player.cure", "player.wash", "player.max_all",
                                              "items.repair_all", "world.time_ratio", "world.freeze_time", "world.reveal_map",
                                              "world.teleport_marker", "world.teleport_forward", "world.save_game",
                                              "world.fast_travel_anywhere", "overlay.esp", "overlay.crosshair",
                                              "sword.max_weapon_skills",  // SP-1: ActionKind::MaxWeaponSkills
                                              "ranged.max_marksmanship", "damage.kill_target",
                                              "damage.heal_target",  // SP-2: Max/Kill/Heal actions
                                              "player.clear_wanted", "player.super_jump",  // SP-4: ClearWanted/SuperJump actions
                                              "player.unlock_all_perks",  // SP-4: UnlockAllPerks action (reads the game's own perk table)
                                              // SP-5: one MaxActivitySkills action raises all four to the game's skill cap
                                              "activities.max_thievery", "activities.max_alchemy",
                                              "activities.max_craftsmanship", "activities.max_survival",
                                              "world.quick_save",  // SP-6: ActionKind::QuickSave (Game.QuickSave)
                                              // SP-7: Horse actions (ported from V1 13_horse_dog.lua), each acts
                                              // on the player's own mount via player:GetHorseId / System.GetEntity
                                              "horse.heal", "horse.summon", "horse.mount", "horse.dismount",
                                              "horse.inventory", "horse.max_stats",
                                              // SP-8: Dog actions (ported from V1 13_horse_dog.lua), both act
                                              // through the player's own dog API (no world scan, no ambiguity)
                                              "dog.feed", "dog.cancel",
                                              // SP-9: stolen goods (ported from V1 11_items.lua), both walk
                                              // only the player's own inventory, touching an item only when
                                              // its owner is proven not to be the player (no ambiguity)
                                              "items.own_stolen", "items.remove_stolen"};
        bool player_features = std::find(std::begin(kDone), std::end(kDone), id) != std::end(kDone);
        for (int i = 0; i < kPlayerToggles; ++i) player_features = player_features || id == player_toggle_id(static_cast<PlayerToggle>(i));
        // Provider describes the actual dependency, not a game mode. The crosshair is drawn entirely
        // by the local overlay; everything else needs the game runtime (its script channel or entity
        // data), which is available when the game's own client scripts can run.
        const FeatureProvider provider =
            (p.overlay && id == "overlay.crosshair") ? FeatureProvider::ClientLocal : FeatureProvider::GameRuntime;
        registry.add({p.id, p.category, provider,
                      player_features ? FeatureStatus::Tested : FeatureStatus::NotImplemented,
                      player_features ? "native implementation through the game's own Lua API on the main thread; "
                                        "unit-tested, not yet confirmed in the game"
                                      : ported_reason(id)});
    }
    for (const New& n : kNew) {
        registry.add({n.id, n.category, n.provider,
                      // Only mp.camera_fov is Unavailable (KCD:MP documents no own-camera fov call).
                      // visuals.player_esp is NotImplemented: a documented authorized server path exists.
                      n.id == std::string_view("mp.camera_fov")
                          ? FeatureStatus::Unavailable
                      : (n.reason == kEspReason || n.id == std::string_view("mp.session_info") ||
                         n.id == std::string_view("mp.own_character_info") ||
                         n.id == std::string_view("mp.own_inventory_browser") ||
                         n.id == std::string_view("mp.function_availability_diagnostics") ||
                         n.id == std::string_view("mp.item_catalog"))
                          ? FeatureStatus::Tested
                          : FeatureStatus::NotImplemented,
                      n.reason});
    }
    // switches V1 did not have
    for (int i = 0; i < kPlayerToggles; ++i) {
        const auto t = static_cast<PlayerToggle>(i);
        registry.add({player_toggle_id(t), Category::Player, FeatureProvider::GameRuntime, FeatureStatus::Tested,
                      "through the game's own Lua API on the main thread; unit-tested, not yet confirmed in the game"});
    }
    // Stage 2B (2026-12-22): the first real vertical slice, not part of either list above (not a
    // V1 port - V1 has no live health/stamina display - and not one of the original 17 planned MP
    // entries). Implemented and unit-tested; NOT FeatureStatus::RealGameVerified - no real-game
    // session has confirmed the displayed numbers are correct yet (see docs/PROJECT_STATE.md).
    // soul:GetState is unverified even as an API: KCD2Trainer-SP (V1) uses it in its own shipped,
    // never-verified Lua runtime, and an independent public KCD2 cheat-codes source confirms its
    // sibling soul:SetState for KCD2 specifically, but no independent source confirms GetState -
    // see docs/DECISIONS.md. Every failure mode (no player, pcall failure, malformed/stale reply,
    // channel not ready) is reported as Unavailable with a reason, never a guessed number.
    registry.add({"player.state_panel", Category::Player, FeatureProvider::GameRuntime, FeatureStatus::Tested,
                  "real-time read-only health/stamina panel via player.soul:GetState() through the main-"
                  "thread CharacterManager::Update tick hook and the kt_out Lua reply channel; unit-"
                  "tested, not yet confirmed by a real-game session"});
    // Stage 3 (2026-12-22): the Item Browser. Local files only (Tables.pak, localization paks, KCD:MP
    // server mods), read the same way whatever session this is, and needs no GameEngine attach.
    // Tested (unit + live read of this machine's game data), not RealGameVerified.
    registry.add({"items.sp_grant", Category::Items, FeatureProvider::GameRuntime, FeatureStatus::Tested,
                  "Add to inventory through the game's own inventory:CreateItem on the main thread, confirmed "
                  "by counting the class before and after; unit-tested, not yet confirmed in the game"});
    // Stage 5 (2026-12-22): "Add to inventory" through the server operator's kt_grant companion, which
    // calls the server's own documented GivePlayerItem for the linked player. Tested with unit tests,
    // mock-API integration tests and a real local KcdMp.Server process (refusal paths only - a real
    // player grant needs a joined client); NOT RealGameVerified.
    registry.add({"mp.item_grant", Category::Items, FeatureProvider::ServerService, FeatureStatus::Tested,
                  "Add to inventory through the server operator's kt_grant companion module, which calls the "
                  "server's documented GivePlayerItem for the linked player under the operator's policy; "
                  "idempotent request ids, server-side inventory confirmation; over a link made from the "
                  "player's IP alone only when the operator sets grant.allow_address_link (D14; the shipped "
                  "kt_settings.lua does, for every player) and exactly one player connects from that address, "
                  "else refused (address_link_read_only / ambiguous_address)"});
    registry.add({"items.browser", Category::Items, FeatureProvider::LocalData, FeatureStatus::Tested,
                  "read-only item browser over the game's own item tables (Tables.pak + localization) and "
                  "the KCD:MP server mods: categories, search, details, copy and export of definitions"});
    return registry;
}

}  // namespace kt
