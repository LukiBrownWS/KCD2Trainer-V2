#include "features/registry.hpp"
#include "test.hpp"

using namespace kt;

TEST(default_registry_has_88_ported_entries_plus_17_new_ones_plus_the_stage_2b_slice) {
    FeatureRegistry reg = build_default_registry();
    CHECK_EQ(reg.all().size(), std::size_t(88 + 17 + 1));
}

TEST(adding_a_duplicate_id_is_rejected) {
    FeatureRegistry reg;
    CHECK(reg.add({"player.god_mode", Category::Player, Profile::SinglePlayer, FeatureStatus::NotImplemented, "x"}));
    CHECK(!reg.add({"player.god_mode", Category::Player, Profile::SinglePlayer, FeatureStatus::NotImplemented, "y"}));
    CHECK_EQ(reg.all().size(), std::size_t(1));
}

TEST(only_the_stage_2b_slice_is_tested_and_nothing_is_real_game_verified_yet) {
    FeatureRegistry reg = build_default_registry();
    CHECK_EQ(reg.count(FeatureStatus::Implemented), std::size_t(0));
    CHECK_EQ(reg.count(FeatureStatus::Tested), std::size_t(1));  // player.state_panel only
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
