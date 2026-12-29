#include "features/registry.hpp"
#include "test.hpp"

using namespace kt;

TEST(default_registry_has_88_ported_entries_plus_17_new_ones_plus_the_stage_2b_slice) {
    FeatureRegistry reg = build_default_registry();
    CHECK_EQ(reg.all().size(), std::size_t(88 + 17 + 1 + 1 + 1 + 1 + 8));  // + items.browser (Stage 3), mp.item_grant (Stage 5), 8 switches V1 lacks
}

TEST(adding_a_duplicate_id_is_rejected) {
    FeatureRegistry reg;
    CHECK(reg.add({"player.god_mode", Category::Player, FeatureProvider::GameRuntime, FeatureStatus::NotImplemented, "x"}));
    CHECK(!reg.add({"player.god_mode", Category::Player, FeatureProvider::GameRuntime, FeatureStatus::NotImplemented, "y"}));
    CHECK_EQ(reg.all().size(), std::size_t(1));
}

TEST(only_the_stage_2b_slices_are_tested_and_nothing_is_real_game_verified_yet) {
    FeatureRegistry reg = build_default_registry();
    CHECK_EQ(reg.count(FeatureStatus::Implemented), std::size_t(0));
    // player.state_panel + mp.session_info + mp.own_character_info (Stage 2B MP)
    // + items.browser + mp.item_catalog (Stage 3)
    // + mp.item_grant (Stage 5) + mp.own_inventory_browser + mp.function_availability_diagnostics
    // + the switches, actions, ESP and crosshair that run through the game's script channel
    // + SP-1: sword.combat_stamina, sword.exhaust_enemies (toggles), sword.max_weapon_skills (action)
    // + SP-2: ranged.steady_aim, ranged.infinite_ammo (toggles), ranged.max_marksmanship,
    //   damage.kill_target, damage.heal_target (actions)
    // + SP-3: visuals.fov, visuals.hide_hud, visuals.hide_compass, visuals.hide_stats,
    //   visuals.hide_cursor_dot, visuals.always_clean (toggles)
    // + SP-4: player.no_bleeding, player.regen, player.speed, player.noclip, stealth.invisible,
    //   stealth.boost (toggles) + player.clear_wanted, player.super_jump (actions); +8 over SP-3.
    //   + player.unlock_all_perks (action): reads the game's own perk table through the Database global
    //   (Database.LoadTable/GetTableInfo/GetTableLine) and AddPerk's each perk_id - V1's exact mechanism,
    //   the trainer supplies no perk GUIDs; +1 over the first SP-4 batch.
    // + SP-5: activities.max_thievery, max_alchemy, max_craftsmanship, max_survival - one MaxActivitySkills
    //   action raises all four to the game's skill cap (ported from V1 activities.max_skill); +4.
    // + SP-6: world.quick_save - the game's own Game.QuickSave(), distinct from world.save_game's
    //   Game.SaveGameViaResting() (ported from V1 world.quick_save); +1.
    // + SP-7: horse.heal, horse.summon, horse.mount, horse.dismount, horse.inventory, horse.max_stats -
    //   six actions on the player's own mount (ported from V1 13_horse_dog.lua); +6.
    // + SP-8: dog.feed, dog.cancel - two actions through the player's own dog API (player:FeedDog /
    //   player:CancelDogObjective), no world scan, no target ambiguity (ported from V1 13_horse_dog.lua); +2.
    // + SP-9: items.own_stolen, items.remove_stolen - two actions that walk only the player's own inventory
    //   and touch an item only when its owner is proven not to be the player (ported from V1 11_items.lua); +2.
    CHECK_EQ(reg.count(FeatureStatus::Tested), std::size_t(87));
    CHECK_EQ(reg.count(FeatureStatus::RealGameVerified), std::size_t(0));
}

TEST(player_state_panel_is_tested_and_never_claims_real_game_verification) {
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* f = reg.find("player.state_panel");
    CHECK(f != nullptr);
    CHECK(f->status == FeatureStatus::Tested);
    CHECK(f->provider == FeatureProvider::GameRuntime);
    CHECK(!f->reason.empty());
}

TEST(player_esp_is_not_implemented_with_a_concrete_technical_reason) {
    // OWNER-DIRECTIVE-ENFORCEMENT: no arbitrary "Unavailable". KCD:MP documents a server-side way to read
    // other players' positions (GetPlayerPos), reachable through the authorized companion, so the feature
    // is NotImplemented (feasible, to be built), with a concrete reason that names the API - never a
    // "not part of this program" dismissal.
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* f = reg.find("visuals.player_esp");
    CHECK(f != nullptr);
    CHECK(f->status == FeatureStatus::NotImplemented);
    CHECK(f->provider == FeatureProvider::ServerService);
    CHECK(f->reason.find("GetPlayerPos") != std::string::npos);
    CHECK(f->reason.find("not part of this program") == std::string::npos);
}

TEST(server_provided_slices_are_tested_entries_naming_their_sources) {
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* session = reg.find("mp.session_info");
    CHECK(session != nullptr);
    CHECK(session->status == FeatureStatus::Tested);
    CHECK(session->provider == FeatureProvider::ServerService);
    CHECK(session->reason.find("http_status") != std::string::npos);
    const FeatureDescriptor* own = reg.find("mp.own_character_info");
    CHECK(own != nullptr);
    CHECK(own->status == FeatureStatus::Tested);
    CHECK(own->provider == FeatureProvider::ServerService);
    CHECK(own->reason.find("kt_vitals") != std::string::npos);
    CHECK(reg.find("mp.own_inventory_browser")->status == FeatureStatus::Tested);
    CHECK(reg.find("mp.function_availability_diagnostics")->status == FeatureStatus::Tested);
    // no documented server call changes the field of view of the player's own camera
    CHECK(reg.find("mp.camera_fov")->status == FeatureStatus::Unavailable);
}

TEST(stage_3_item_browser_is_tested_and_served_from_local_data) {
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* f = reg.find("items.browser");
    CHECK(f != nullptr);
    CHECK(f->status == FeatureStatus::Tested);
    CHECK(f->provider == FeatureProvider::LocalData);
    CHECK(f->category == Category::Items);
    // ESP reads the game runtime; the crosshair is drawn entirely by the local overlay.
    CHECK(reg.find("overlay.esp")->provider == FeatureProvider::GameRuntime);
    CHECK(reg.find("overlay.crosshair")->provider == FeatureProvider::ClientLocal);
    CHECK(reg.find("mp.item_catalog")->status == FeatureStatus::Tested);
}

TEST(sp1_sword_features_are_tested_or_unavailable_with_a_concrete_reason) {
    FeatureRegistry reg = build_default_registry();
    for (const char* id : {"sword.combat_stamina", "sword.exhaust_enemies", "sword.max_weapon_skills"}) {
        const FeatureDescriptor* f = reg.find(id);
        CHECK(f != nullptr);
        CHECK(f->status == FeatureStatus::Tested);
        CHECK(f->provider == FeatureProvider::GameRuntime);
        CHECK(f->category == Category::Sword);
    }
    // Never built in V1 either (its registry lists them Unavailable): no documented game call, so kept
    // NotImplemented with a concrete, per-id reason - not the generic ported placeholder.
    for (const char* id : {"sword.auto_block", "sword.auto_combo", "sword.combat_advisor"}) {
        const FeatureDescriptor* f = reg.find(id);
        CHECK(f != nullptr);
        CHECK(f->status == FeatureStatus::NotImplemented);
        CHECK(f->reason.find("Unavailable") != std::string::npos);
        CHECK(f->reason.find("KNOWN_ISSUES.md SP-1") != std::string::npos);
    }
}

TEST(sp2_ranged_and_target_features_are_tested_or_notimplemented_with_a_concrete_reason) {
    FeatureRegistry reg = build_default_registry();
    for (const char* id : {"ranged.steady_aim", "ranged.infinite_ammo", "ranged.max_marksmanship",
                           "damage.kill_target", "damage.heal_target"}) {
        const FeatureDescriptor* f = reg.find(id);
        CHECK(f != nullptr);
        CHECK(f->status == FeatureStatus::Tested);
        CHECK(f->provider == FeatureProvider::GameRuntime);
    }
    // Aim assist has no V1 counterpart and no documented game call: NotImplemented with a concrete reason.
    const FeatureDescriptor* aim = reg.find("ranged.aim_assist");
    CHECK(aim != nullptr);
    CHECK(aim->status == FeatureStatus::NotImplemented);
    CHECK(aim->reason.find("no counterpart in V1") != std::string::npos);
    CHECK(aim->reason.find("KNOWN_ISSUES.md SP-2") != std::string::npos);
}

TEST(sp3_visuals_features_are_tested_through_the_game_script_channel) {
    FeatureRegistry reg = build_default_registry();
    for (const char* id : {"visuals.fov", "visuals.hide_hud", "visuals.hide_compass", "visuals.hide_stats",
                           "visuals.hide_cursor_dot", "visuals.always_clean"}) {
        const FeatureDescriptor* f = reg.find(id);
        CHECK(f != nullptr);
        CHECK(f->status == FeatureStatus::Tested);
        CHECK(f->provider == FeatureProvider::GameRuntime);
        CHECK(f->category == Category::Visuals);
    }
    // KCD:MP has no documented way to change the player's own field of view: kept Unavailable.
    const FeatureDescriptor* cam = reg.find("mp.camera_fov");
    CHECK(cam != nullptr);
    CHECK(cam->status == FeatureStatus::Unavailable);
    CHECK(cam->reason.find("field of view") != std::string::npos);
}

TEST(sp4_unlock_all_perks_is_a_tested_game_runtime_action) {
    // V1 iterates the game's own perk table (KT.db_rows('perk')) and AddPerk's every perk_id; V2 ports the
    // same thing through the Database global, supplying no perk GUIDs. No longer NotImplemented.
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* f = reg.find("player.unlock_all_perks");
    CHECK(f != nullptr);
    CHECK(f->status == FeatureStatus::Tested);
    CHECK(f->provider == FeatureProvider::GameRuntime);
    CHECK(f->category == Category::Player);
}

TEST(stage_5_item_grant_is_a_tested_server_provided_entry) {
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* f = reg.find("mp.item_grant");
    CHECK(f != nullptr);
    CHECK(f->status == FeatureStatus::Tested);
    CHECK(f->provider == FeatureProvider::ServerService);
    CHECK(f->reason.find("GivePlayerItem") != std::string::npos);
}
