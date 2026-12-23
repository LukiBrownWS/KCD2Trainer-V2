#include "test.hpp"

#include <cmath>

#include "config/settings.hpp"

using namespace kt;

TEST(options_table_is_consistent) {
    std::set<std::string> ids;
    for (const auto& d : option_defs()) {
        CHECK(ids.insert(d.id).second);
        CHECK(*d.label);
        if (d.kind == OptionKind::Number) CHECK(d.lo < d.hi && d.preset >= d.lo && d.preset <= d.hi && *d.extra);
    }
}

TEST(options_have_presets_stay_in_range_and_know_when_they_changed) {
    LiveOptions o;
    CHECK_EQ(o.get("loot.range"), 60.0);
    CHECK(!o.changed());
    o.set("loot.range", 9999);
    CHECK_EQ(o.get("loot.range"), 140.0);
    o.set("loot.range", std::nan(""));
    CHECK_EQ(o.get("loot.range"), 140.0);
    CHECK(o.changed());
    o.set("loot.range", 60);
    CHECK(!o.changed());  // back to the preset = nothing to save
    o.set("cross.style", 7);
    CHECK_EQ(o.get("cross.style"), 2.0);
    o.reset({"cross.style"});
    CHECK_EQ(o.get("cross.style"), 0.0);
    o.set("damage.multiplier#", 3.5);  // ids it does not know are kept as they are
    CHECK_EQ(o.get("damage.multiplier#"), 3.5);
}

TEST(options_one_key_does_one_thing) {
    LiveOptions o;
    CHECK_EQ(o.key("loot.enabled"), 0x76);
    o.set_key("player.god_mode", 0x76);
    CHECK_EQ(o.key("loot.enabled"), 0);
    CHECK(o.bound_to(0x76) == std::vector<std::string>{"player.god_mode"});
    o.set_key("player.god_mode", 0x77);
    CHECK(o.bound_to(0x76).empty());
    o.set_key("player.god_mode", 0);
    CHECK(o.bound_to(0x77).empty() && o.bound_to(0).empty());
}

TEST(options_menu_key_must_be_one_the_menu_can_receive) {
    LiveOptions o;
    for (const int vk : {0x02, 0x05, 0x10, 0x12, 0xA0, 0xA3, 0xA5, 0x79, 0x1B, 0x2C, 0}) {
        o.set("ui.menu_key", vk);
        CHECK_EQ(o.get("ui.menu_key"), 45.0);
    }
    o.set("ui.menu_key", 0x24);
    CHECK_EQ(o.get("ui.menu_key"), 36.0);
    Settings s;
    std::string why;
    CHECK(settings_from_json("{\"profiles\": [{\"values\": {\"ui.menu_key\": 2}}]}", s, why));
    CHECK(s.profiles[0].values.empty());  // a hand-edited file cannot lock the menu either
}

TEST(options_profiles_round_trip_through_settings) {
    Settings s;
    s.profile = 2;
    s.profiles[2].values = {{"esp.enabled", 1}, {"damage.multiplier#", 3.5}};
    s.profiles[2].keys = {{"player.god_mode", 0x70}};
    s.profiles[2].favourites = {"player.god_mode"};
    Settings back;
    std::string why;
    CHECK(settings_from_json(settings_to_json(s), back, why));
    CHECK(back == s);
    CHECK(settings_from_json("{\"profile\": 9, \"profiles\": [{\"values\": {\"loot.range\": 1e9, \"x\": \"y\"}, \"keys\": {\"a\": 0, \"b\": 999}}, 5]}", back, why));
    CHECK_EQ(back.profile, 0);
    CHECK_EQ(back.profiles[0].values.at("loot.range"), 140.0);
    CHECK(back.profiles[0].keys.empty() && back.profiles[0].values.size() == 1);
    CHECK(settings_from_json("{}", back, why) && back.profiles[1] == default_profile());  // an older file
}
