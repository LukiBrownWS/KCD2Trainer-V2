#include "features/registry.hpp"

#include <array>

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

// id, category, is_overlay (SP Kind::Overlay -> Profile::Both; everything else -> SinglePlayer).
// Exactly the 88 entries src/trainer/features/registry.cpp (KCD2Trainer-SP) builds, re-counted at
// Task 5's start (still 88) rather than trusting the plan's figure.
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

constexpr const char* kPlayerEspReason =
    "excluded by project policy, not by missing capability: player-vs-player ESP/wallhack showing "
    "other human players through walls in multiplayer is a general-purpose multiplayer cheat "
    "regardless of which server runs it, and will not be implemented in any stage (see "
    "KCD2Trainer-SP/CLAUDE.md, \"the trainer does not work around script guards of other mods\", and "
    "this project's explicit refusal of the capability during Stage 1 planning)";

struct New {
    const char* id;
    Category category;
    Profile profile;
    const char* reason;
};

constexpr std::array<New, 17> kNew = {{
    {"mp.own_character_info", Category::Player, Profile::Multiplayer,
     "Stage 2B MP: the player's own server-authoritative health/stamina (GetPlayerHealth/"
     "GetPlayerStamina of their own pid) from the server operator's kt_vitals companion, linked by a "
     "one-time /kt_link code; unit- and mock-integration-tested, not yet confirmed on a real server"},
    {"mp.own_inventory_browser", Category::Items, Profile::Multiplayer,
     "planned native MP feature: browse the local player's own inventory via the native multiplayer "
     "data source; not yet implemented"},
    {"mp.item_catalog", Category::Items, Profile::Multiplayer,
     "Stage 3: served by items.browser - the item tables read straight from Tables.pak and the "
     "KCD:MP server mods on disk (no Lua, no game memory); unit-tested and checked against the real "
     "local game data, not yet confirmed in a game session"},
    {"mp.session_info", Category::System, Profile::Multiplayer,
     "Stage 2B MP: server name/level/game mode/version/players/uptime from KCD:MP's documented "
     "http_status JSON endpoint (TCP, same port as the game); unit-tested and checked against a real "
     "local KcdMp.Server 0.52.0, not yet confirmed in a real KCD:MP client session"},
    {"mp.camera_fov", Category::Visuals, Profile::Multiplayer,
     "planned native MP feature: camera FOV control through the native data source; not yet "
     "implemented"},
    {"mp.function_availability_diagnostics", Category::System, Profile::Multiplayer,
     "planned native MP feature: report which native data-source operations are available on the "
     "current server; not yet implemented"},
    {"visuals.npc_esp", Category::Visuals, Profile::Both, kEspPlannedReason},
    {"visuals.animal_esp", Category::Visuals, Profile::Both, kEspPlannedReason},
    {"visuals.horse_esp", Category::Visuals, Profile::Both, kEspPlannedReason},
    {"visuals.loot_esp", Category::Visuals, Profile::Both, kEspPlannedReason},
    {"visuals.quest_esp_v2", Category::Visuals, Profile::Both, kEspPlannedReason},
    {"visuals.box_esp", Category::Visuals, Profile::Both, kEspPlannedReason},
    {"visuals.name_esp", Category::Visuals, Profile::Both, kEspPlannedReason},
    {"visuals.distance_esp", Category::Visuals, Profile::Both, kEspPlannedReason},
    {"visuals.snaplines", Category::Visuals, Profile::Both, kEspPlannedReason},
    {"visuals.world_markers", Category::Visuals, Profile::Both, kEspPlannedReason},
    {"visuals.player_esp", Category::Visuals, Profile::Multiplayer, kPlayerEspReason},
}};

}  // namespace

FeatureRegistry build_default_registry() {
    FeatureRegistry registry;
    for (const Ported& p : kPorted) {
        registry.add({p.id, p.category, p.overlay ? Profile::Both : Profile::SinglePlayer,
                      FeatureStatus::NotImplemented, kPortedReason});
    }
    for (const New& n : kNew) {
        registry.add({n.id, n.category, n.profile,
                      n.id == std::string_view("visuals.player_esp") ? FeatureStatus::Unavailable
                      : (n.id == std::string_view("mp.session_info") ||
                         n.id == std::string_view("mp.own_character_info") ||
                         n.id == std::string_view("mp.item_catalog"))
                          ? FeatureStatus::Tested
                          : FeatureStatus::NotImplemented,
                      n.reason});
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
    registry.add({"player.state_panel", Category::Player, Profile::SinglePlayer, FeatureStatus::Tested,
                  "real-time read-only health/stamina panel via player.soul:GetState() through the main-"
                  "thread CharacterManager::Update tick hook and the kt_out Lua reply channel; unit-"
                  "tested, not yet confirmed by a real-game session"});
    // Stage 3 (2026-12-22): the Item Browser. Local files only (Tables.pak, localization paks, KCD:MP
    // server mods), so it works the same in Single Player and in a KCD:MP session and needs no
    // GameEngine attach. Tested (unit + live read of this machine's game data), not RealGameVerified.
    registry.add({"items.sp_grant", Category::Items, Profile::SinglePlayer, FeatureStatus::Tested,
                  "Single Player Add to inventory: the game's own inventory:CreateItem on the main thread, confirmed "
                  "by counting the class before and after; unit-tested, not yet confirmed in the game"});
    // Stage 5 (2026-12-22): "Add to inventory" in KCD:MP - the server operator's kt_grant companion
    // calls the server's own documented GivePlayerItem for the linked player. Tested with unit tests,
    // mock-API integration tests and a real local KcdMp.Server process (refusal paths only - a real
    // player grant needs a joined client); NOT RealGameVerified.
    registry.add({"mp.item_grant", Category::Items, Profile::Multiplayer, FeatureStatus::Tested,
                  "Add to inventory through the server operator's kt_grant companion module, which calls the "
                  "server's documented GivePlayerItem for the linked player under the operator's policy; "
                  "idempotent request ids, server-side inventory confirmation"});
    registry.add({"items.browser", Category::Items, Profile::Both, FeatureStatus::Tested,
                  "read-only item browser over the game's own item tables (Tables.pak + localization) and "
                  "the KCD:MP server mods: categories, search, details, copy and export of definitions"});
    return registry;
}

}  // namespace kt
