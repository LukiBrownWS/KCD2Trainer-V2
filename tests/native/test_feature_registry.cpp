#include "features/registry.hpp"
#include "test.hpp"

using namespace kt;

TEST(default_registry_has_88_ported_entries_plus_17_new_ones_plus_the_stage_2b_slice) {
    FeatureRegistry reg = build_default_registry();
    CHECK_EQ(reg.all().size(), std::size_t(88 + 17 + 1 + 1 + 1 + 1 + 8));  // + items.browser (Stage 3), mp.item_grant (Stage 5), 8 switches V1 lacks
}

TEST(adding_a_duplicate_id_is_rejected) {
    FeatureRegistry reg;
    CHECK(reg.add({"player.god_mode", Category::Player, Profile::SinglePlayer, FeatureStatus::NotImplemented, "x"}));
    CHECK(!reg.add({"player.god_mode", Category::Player, Profile::SinglePlayer, FeatureStatus::NotImplemented, "y"}));
    CHECK_EQ(reg.all().size(), std::size_t(1));
}

TEST(only_the_stage_2b_slices_are_tested_and_nothing_is_real_game_verified_yet) {
    FeatureRegistry reg = build_default_registry();
    CHECK_EQ(reg.count(FeatureStatus::Implemented), std::size_t(0));
    // player.state_panel (SP) + mp.session_info + mp.own_character_info (Stage 2B MP)
    // + items.browser + mp.item_catalog (Stage 3)
    // + mp.item_grant (Stage 5) + mp.own_inventory_browser + mp.function_availability_diagnostics
    // + the Single Player switches, actions, ESP and crosshair
    // + SP-1: sword.combat_stamina, sword.exhaust_enemies (toggles), sword.max_weapon_skills (action)
    CHECK_EQ(reg.count(FeatureStatus::Tested), std::size_t(52));
    CHECK_EQ(reg.count(FeatureStatus::RealGameVerified), std::size_t(0));
}

TEST(player_state_panel_is_tested_single_player_and_never_claims_real_game_verification) {
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* f = reg.find("player.state_panel");
    CHECK(f != nullptr);
    CHECK(f->status == FeatureStatus::Tested);
    CHECK(f->profile == Profile::SinglePlayer);
    CHECK(!f->reason.empty());
}

TEST(player_esp_is_listed_as_unavailable_with_the_policy_reason) {
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* f = reg.find("visuals.player_esp");
    CHECK(f != nullptr);
    CHECK(f->status == FeatureStatus::Unavailable);
    CHECK(!f->reason.empty());
}

TEST(stage_2b_mp_slices_are_tested_multiplayer_entries_naming_their_sources) {
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* session = reg.find("mp.session_info");
    CHECK(session != nullptr);
    CHECK(session->status == FeatureStatus::Tested);
    CHECK(session->profile == Profile::Multiplayer);
    CHECK(session->reason.find("http_status") != std::string::npos);
    const FeatureDescriptor* own = reg.find("mp.own_character_info");
    CHECK(own != nullptr);
    CHECK(own->status == FeatureStatus::Tested);
    CHECK(own->profile == Profile::Multiplayer);
    CHECK(own->reason.find("kt_vitals") != std::string::npos);
    CHECK(reg.find("mp.own_inventory_browser")->status == FeatureStatus::Tested);
    CHECK(reg.find("mp.function_availability_diagnostics")->status == FeatureStatus::Tested);
    // no documented server call changes the field of view of the player's own camera
    CHECK(reg.find("mp.camera_fov")->status == FeatureStatus::Unavailable);
}

TEST(stage_3_item_browser_is_tested_for_both_profiles) {
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* f = reg.find("items.browser");
    CHECK(f != nullptr);
    CHECK(f->status == FeatureStatus::Tested);
    CHECK(f->profile == Profile::Both);
    CHECK(f->category == Category::Items);
    // D7: no ESP in a KCD:MP session - the registry must not offer it there
    CHECK(reg.find("overlay.esp")->profile == Profile::SinglePlayer);
    CHECK(reg.find("overlay.crosshair")->profile == Profile::Both);
    CHECK(reg.find("mp.item_catalog")->status == FeatureStatus::Tested);
}

TEST(sp1_sword_features_are_tested_or_unavailable_with_a_concrete_reason) {
    FeatureRegistry reg = build_default_registry();
    for (const char* id : {"sword.combat_stamina", "sword.exhaust_enemies", "sword.max_weapon_skills"}) {
        const FeatureDescriptor* f = reg.find(id);
        CHECK(f != nullptr);
        CHECK(f->status == FeatureStatus::Tested);
        CHECK(f->profile == Profile::SinglePlayer);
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

TEST(stage_5_item_grant_is_a_tested_multiplayer_entry) {
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* f = reg.find("mp.item_grant");
    CHECK(f != nullptr);
    CHECK(f->status == FeatureStatus::Tested);
    CHECK(f->profile == Profile::Multiplayer);
    CHECK(f->reason.find("GivePlayerItem") != std::string::npos);
}
