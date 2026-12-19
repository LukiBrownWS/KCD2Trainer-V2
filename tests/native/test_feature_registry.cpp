#include "features/registry.hpp"
#include "test.hpp"

using namespace kt;

TEST(default_registry_has_88_ported_entries_plus_17_new_ones) {
    FeatureRegistry reg = build_default_registry();
    CHECK_EQ(reg.all().size(), std::size_t(88 + 17));
}

TEST(adding_a_duplicate_id_is_rejected) {
    FeatureRegistry reg;
    CHECK(reg.add({"player.god_mode", Category::Player, Profile::SinglePlayer, FeatureStatus::NotImplemented, "x"}));
    CHECK(!reg.add({"player.god_mode", Category::Player, Profile::SinglePlayer, FeatureStatus::NotImplemented, "y"}));
    CHECK_EQ(reg.all().size(), std::size_t(1));
}

TEST(nothing_in_the_default_registry_is_implemented_or_tested_yet) {
    FeatureRegistry reg = build_default_registry();
    CHECK_EQ(reg.count(FeatureStatus::Implemented), std::size_t(0));
    CHECK_EQ(reg.count(FeatureStatus::Tested), std::size_t(0));
}

TEST(player_esp_is_listed_as_unavailable_with_the_policy_reason) {
    FeatureRegistry reg = build_default_registry();
    const FeatureDescriptor* f = reg.find("visuals.player_esp");
    CHECK(f != nullptr);
    CHECK(f->status == FeatureStatus::Unavailable);
    CHECK(!f->reason.empty());
}
