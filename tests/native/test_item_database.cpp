#include "test.hpp"

#include <chrono>
#include <string>
#include <vector>

#include "catalog/item_database.hpp"

using namespace kt::items;

namespace {

// Synthetic fixtures shaped like the real Tables.pak files (tag and attribute names observed in
// KCD2 1.5.6's Libs/Tables/item/*.xml) - test inputs only, never shown as game content.
ItemTypeTables tables() {
    ItemTypeTables t;
    t.add_table_xml("weapon_class.xml", R"(<WeaponClasss version="1">
        <MeleeWeaponClass id="1" name="sword" /><MeleeWeaponClass id="8" name="shield" />
        <MissileWeaponClass id="13" name="bow" /></WeaponClasss>)");
    t.add_table_xml("food_type.xml", R"(<food_types><food_type food_type_id="1" food_type_name="potion" />
        <food_type food_type_id="3" food_type_name="drink" /></food_types>)");
    t.add_table_xml("ointment_item_type.xml",
                    R"(<x><ointment_item_type ointment_item_type_id="0" ointment_item_type_name="bandage" /></x>)");
    t.add_table_xml("crafting_material_type.xml",
                    R"(<x><crafting_material_type crafting_material_type_id="3" crafting_material_type_name="blacksmithing" /></x>)");
    return t;
}

const char* kItemXml = R"(<?xml version="1.0"?><database><ItemClasses version="8">
  <MeleeWeapon Attack="40" Class="1" StrReq="5" Price="1200" Weight="1.5" MaxQuality="4" UIName="ui_nm_sword" UIInfo="ui_in_sword" Id="w1" Name="sword_a" />
  <MeleeWeapon Class="8" Price="300" Weight="5" UIName="ui_nm_shield" Id="w2" Name="shield_a" />
  <MissileWeapon Class="13" Power="80" Id="w3" Name="bow_a" UIName="ui_nm_bow" />
  <Ammo Id="w4" Name="arrow_a" UIName="ui_nm_arrow" />
  <Armor UiSound="ui_inv_item_armor_plate" DefenseStab="30" Id="a1" Name="plate_a" UIName="ui_nm_plate" />
  <Armor UiSound="ui_inv_item_clothes" Id="a2" Name="tunic_a" UIName="ui_nm_tunic" />
  <Armor UiSound="ui_inv_item_cap" Id="a3" Name="cap_a" />
  <Armor UiSound="ui_inv_item_jewel" Id="a4" Name="ring_a" />
  <Armor Id="a5" Name="mystery_a" />
  <Helmet UiSound="ui_inv_item_armor_helmet" Id="a6" Name="helm_a" />
  <Hood Id="a7" Name="hood_a" />
  <Food Type="1" HealthBenefit="40" Id="f1" Name="potion_a" UIName="ui_nm_potion" />
  <Food Type="3" Id="f2" Name="beer_a" />
  <Food Type="2" Id="f3" Name="meat_a" IsQuestItem="true" />
  <Ointment Type="0" Id="f4" Name="ointment_a" />
  <Herb Id="m1" Name="herb_a" />
  <CraftingMaterial Type="3" Id="m2" Name="iron_a" />
  <Document Id="d1" Name="book_a" />
  <MiscItem Id="x1" Name="misc_a" />
  <NPCTool Id="n1" Name="broom_a" />
  <ItemAlias SourceItemId="w1" Id="al1" Name="alias_a" />
  <Food Id="" Name="no_id" />
  <Food Name="missing_id" />
  <Food Id="f9" />
  <Spaceship Id="s1" Name="not_an_item_kind" />
  <MeleeWeapon Id="w1" Name="duplicate_of_w1" />
  <Food Id="bad" Name="bad_numbers" Price="cheap" Weight="1,5" />
</ItemClasses></database>)";

ItemDatabase build(const char* xml = kItemXml) {
    LocalizationTable en{{"ui_nm_sword", "Hunting Sword"}, {"ui_in_sword", "A sword."}, {"ui_nm_potion", "Saviour Schnapps"}};
    LocalizationTable pl{{"ui_nm_sword", "Miecz my\xC5\x9B" "liwski"}};
    return build_item_database({{"item.xml", xml}}, tables(), &en, &pl);
}

const ItemRecord& rec(const ItemDatabase& db, const char* id) {
    const ItemRecord* r = db.find(id);
    if (!r) kt_test::fail(__FILE__, __LINE__, std::string("missing record ") + id);
    static ItemRecord empty;
    return r ? *r : empty;
}

}  // namespace

TEST(item_db_reads_records_and_counts_problems) {
    const ItemDatabase db = build();
    const ItemLoadStats& s = db.stats();
    CHECK_EQ(db.records().size(), static_cast<std::size_t>(23));  // 22 complete records + "f9" (no Name, kept with an issue)
    CHECK_EQ(s.skipped_without_id, static_cast<std::size_t>(2));
    CHECK_EQ(s.skipped_unknown_kind, static_cast<std::size_t>(1));
    CHECK_EQ(s.duplicate_ids, static_cast<std::size_t>(1));
    CHECK_EQ(rec(db, "w1").internal_name, std::string("sword_a"));  // first occurrence wins
    CHECK(s.records_with_issues >= 2);
}

TEST(item_db_classifies_by_real_table_values) {
    const ItemDatabase db = build();
    CHECK(rec(db, "w1").category == ItemCategory::MeleeWeapon);
    CHECK_EQ(rec(db, "w1").type_label, std::string("sword"));
    CHECK(rec(db, "w2").category == ItemCategory::Shield);
    CHECK(rec(db, "w3").category == ItemCategory::RangedWeapon);
    CHECK_EQ(rec(db, "w3").type_label, std::string("bow"));
    CHECK(rec(db, "w4").category == ItemCategory::Ammo);
    CHECK(rec(db, "a1").category == ItemCategory::Armor);
    CHECK(rec(db, "a2").category == ItemCategory::Clothing);
    CHECK(rec(db, "a3").category == ItemCategory::Clothing);
    CHECK(rec(db, "a4").category == ItemCategory::Jewelry);
    CHECK(rec(db, "a5").category == ItemCategory::UnclassifiedWearable);  // no UiSound: said so, not guessed
    CHECK(rec(db, "a6").category == ItemCategory::Armor);
    CHECK(rec(db, "a7").category == ItemCategory::Clothing);
    CHECK(rec(db, "f1").category == ItemCategory::Potion);
    CHECK(rec(db, "f2").category == ItemCategory::Food);
    CHECK_EQ(rec(db, "f2").type_label, std::string("drink"));
    CHECK(rec(db, "f4").category == ItemCategory::Consumable);  // ointment_item_type: bandage / repair kit / perfume
    CHECK(rec(db, "m1").category == ItemCategory::Herb);
    CHECK(rec(db, "m2").category == ItemCategory::CraftingMaterial);
    CHECK_EQ(rec(db, "m2").type_label, std::string("blacksmithing"));
    CHECK(rec(db, "d1").category == ItemCategory::Document);
    CHECK(rec(db, "n1").category == ItemCategory::NpcTool);
    CHECK(rec(db, "al1").category == ItemCategory::Alias);
    CHECK(family_of(ItemCategory::Shield) == ItemFamily::Weapons);
    CHECK(family_of(ItemCategory::Jewelry) == ItemFamily::Clothing);
    CHECK(family_of(ItemCategory::Herb) == ItemFamily::Materials);
}

TEST(item_db_unknown_type_ids_are_labelled_not_guessed) {
    const ItemDatabase db = build(R"(<ItemClasses><MeleeWeapon Class="99" Id="w" Name="n"/><Food Type="42" Id="f" Name="m"/></ItemClasses>)");
    CHECK_EQ(rec(db, "w").type_label, std::string("class 99 (not in weapon_class.xml)"));
    CHECK(rec(db, "f").category == ItemCategory::Food);
    CHECK_EQ(rec(db, "f").type_label, std::string("type 42 (not in food_type.xml)"));
}

TEST(item_db_localization_and_fields) {
    const ItemDatabase db = build();
    const ItemRecord& w = rec(db, "w1");
    CHECK_EQ(w.name_en, std::string("Hunting Sword"));
    CHECK_EQ(w.name_pl, std::string("Miecz my\xC5\x9Bliwski"));
    CHECK_EQ(w.desc_en, std::string("A sword."));
    CHECK(w.desc_pl.empty());
    CHECK_EQ(w.display_name(Language::Polish), std::string("Miecz my\xC5\x9Bliwski"));
    CHECK_EQ(rec(db, "w2").display_name(Language::English), std::string("shield_a"));  // no translation: internal name
    CHECK(w.price && *w.price == 1200.0);
    CHECK(w.weight && *w.weight == 1.5);
    CHECK(w.max_quality && *w.max_quality == 4);
    CHECK(!rec(db, "x1").price);  // absent stays absent, not 0
    CHECK(rec(db, "f3").quest);
    const ItemRecord& bad = rec(db, "bad");
    CHECK(!bad.price);
    CHECK(!bad.weight);
    CHECK_EQ(bad.issues.size(), static_cast<std::size_t>(2));
    CHECK_EQ(*bad.attr("Price"), std::string("cheap"));  // raw value still available
    CHECK(rec(db, "f9").issues.size() >= 1);
    CHECK_EQ(rec(db, "f9").display_name(Language::English), std::string("f9"));
}

TEST(item_db_marks_dev_files_and_keeps_sources) {
    LocalizationTable en;
    const ItemDatabase db = build_item_database(
        {{"item.xml", R"(<ItemClasses><Food Id="1" Name="a"/></ItemClasses>)"},
         {"item__test.xml", R"(<ItemClasses><Food Id="2" Name="b"/></ItemClasses>)"},
         {"item__autotests.xml", R"(<ItemClasses><Food Id="3" Name="c"/></ItemClasses>)"},
         {"item__dlc.xml", R"(<ItemClasses><Food Id="4" Name="d"/></ItemClasses>)"}},
        ItemTypeTables{}, &en, nullptr);
    CHECK(!rec(db, "1").dev);
    CHECK(rec(db, "2").dev);
    CHECK(rec(db, "3").dev);
    CHECK(!rec(db, "4").dev);
    CHECK_EQ(rec(db, "4").source_file, std::string("item__dlc.xml"));
    CHECK_EQ(db.stats().files_read, static_cast<std::size_t>(4));
}

TEST(item_db_corrupt_file_contents_do_not_break_the_rest) {
    LocalizationTable en;
    const ItemDatabase db = build_item_database(
        {{"item.xml", std::string("\x00\xff\xfe<<<Food Id=\"x\"", 18)}, {"item__dlc.xml", R"(<Food Id="ok" Name="fine"/>)"}},
        ItemTypeTables{}, &en, nullptr);
    CHECK(db.find("ok") != nullptr);
}

TEST(item_db_large_synthetic_dataset_loads_quickly) {
    std::string xml = "<ItemClasses version=\"8\">";
    constexpr int kCount = 100000;
    for (int i = 0; i < kCount; ++i) {
        xml += "<Armor UiSound=\"ui_inv_item_clothes\" Price=\"" + std::to_string(i) + "\" Weight=\"1\" Id=\"id-" +
               std::to_string(i) + "\" Name=\"armor_" + std::to_string(i) + "\" UIName=\"ui_nm_" + std::to_string(i % 500) +
               "\" />";
    }
    xml += "</ItemClasses>";
    LocalizationTable en;
    for (int i = 0; i < 500; ++i) en["ui_nm_" + std::to_string(i)] = "Synthetic test name " + std::to_string(i);
    const auto t0 = std::chrono::steady_clock::now();
    const ItemDatabase db = build_item_database({{"item.xml", xml}}, ItemTypeTables{}, &en, nullptr);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CHECK_EQ(db.records().size(), static_cast<std::size_t>(kCount));
    CHECK(db.find("id-99999") != nullptr);
    CHECK(ms < 5000.0);  // the real game has ~5.7k records; 100k must still be well within seconds
}

TEST(item_db_type_tables_keep_melee_and_missile_classes_apart) {
    ItemTypeTables t;
    t.add_table_xml("weapon_class.xml", R"(<w><MeleeWeaponClass id="9" name="melee_nine"/><MissileWeaponClass id="9" name="crossbow"/></w>)");
    LocalizationTable en;
    const ItemDatabase db = build_item_database(
        {{"item.xml", R"(<ItemClasses><MeleeWeapon Class="9" Id="m" Name="a"/><MissileWeapon Class="9" Id="r" Name="b"/><Ointment Type="0" Id="o" Name="c"/></ItemClasses>)"}},
        t, &en, nullptr);
    CHECK_EQ(rec(db, "m").type_label, std::string("melee_nine"));
    CHECK_EQ(rec(db, "r").type_label, std::string("crossbow"));
    CHECK_EQ(rec(db, "o").type_label, std::string("type 0 (not in ointment_item_type.xml)"));
}

TEST(item_db_horse_table_and_wearable_sounds) {
    LocalizationTable en;
    const ItemDatabase db = build_item_database(
        {{"item__horse.xml", R"(<ItemClasses><Armor UiSound="ui_inv_item_armor_plate" Id="h" Name="barding"/></ItemClasses>)"},
         {"item.xml", R"(<ItemClasses><Armor UiSound="ui_inv_item_horseshoe" Id="s" Name="shoe"/><Armor UiSound="ui_inv_item_spurs" Id="p" Name="spurs"/><Armor UiSound="ui_inv_item_armor_leather" Id="l" Name="jerkin"/></ItemClasses>)"}},
        ItemTypeTables{}, &en, nullptr);
    CHECK(rec(db, "h").category == ItemCategory::HorseGear);
    CHECK(rec(db, "s").category == ItemCategory::HorseGear);
    CHECK(rec(db, "p").category == ItemCategory::Jewelry);
    CHECK(rec(db, "l").category == ItemCategory::Armor);
    CHECK_EQ(rec(db, "l").type_label, std::string("leather"));
}

TEST(item_db_server_mods_add_and_override_base_records) {
    LocalizationTable en{{"ui_base", "Base Tunic"}, {"ui_mod", "Mod Tunic"}};
    std::vector<ItemSourceFile> files;
    files.push_back({"item.xml", R"(<ItemClasses><Armor Id="same" Name="base_tunic" UIName="ui_base"/><Armor Id="base-only" Name="b"/></ItemClasses>)"});
    ItemSourceFile mod1{"item__aotc_a.xml", R"(<ItemClasses><Armor Id="same" Name="mod_tunic" UIName="ui_mod"/><Food Id="mod-only" Name="m"/></ItemClasses>)"};
    mod1.origin = "server mod aotc_a";
    mod1.is_mod = true;
    ItemSourceFile mod2{"item__aotc_b.xml", R"(<ItemClasses><Armor Id="same" Name="mod_tunic_v2"/></ItemClasses>)"};
    mod2.origin = "server mod aotc_b";
    mod2.is_mod = true;
    files.push_back(mod1);
    files.push_back(mod2);
    const ItemDatabase db = build_item_database(files, ItemTypeTables{}, &en, nullptr);
    CHECK_EQ(db.records().size(), static_cast<std::size_t>(3));
    const ItemRecord& s = rec(db, "same");
    CHECK_EQ(s.internal_name, std::string("mod_tunic_v2"));  // later mod wins (load order)
    CHECK_EQ(s.origin, std::string("server mod aotc_b"));
    CHECK_EQ(s.overrides.size(), static_cast<std::size_t>(2));
    CHECK_EQ(s.overrides[0], std::string("Tables.pak"));
    CHECK_EQ(s.overrides[1], std::string("server mod aotc_a"));
    CHECK(s.from_mod);
    CHECK(!rec(db, "base-only").from_mod);
    CHECK(rec(db, "mod-only").from_mod);
    CHECK_EQ(db.stats().mod_records, static_cast<std::size_t>(3));
    CHECK_EQ(db.stats().mod_overrides, static_cast<std::size_t>(2));
    CHECK_EQ(db.stats().duplicate_ids, static_cast<std::size_t>(0));  // overrides are not duplicates
    CHECK(db.find("same") == &db.records()[db.find("same") - db.records().data()]);
}

TEST(item_db_type_tables_accept_mod_patch_files) {
    ItemTypeTables t;
    t.add_table_xml("food_type.xml", R"(<x><food_type food_type_id="1" food_type_name="potion"/></x>)");
    t.add_table_xml("food_type__somemod.xml", R"(<x><food_type food_type_id="77" food_type_name="mod_snack"/></x>)");
    CHECK(t.lookup("food_type", "77") != nullptr);
    CHECK_EQ(*t.lookup("food_type", "1"), std::string("potion"));
    t.add_table_xml("food_type__renamer.xml", R"(<x><food_type food_type_id="1" food_type_name="elixir"/></x>)", true);
    CHECK_EQ(*t.lookup("food_type", "1"), std::string("elixir"));  // review M7: a mod patch may rename
}

TEST(item_db_ui_key_with_stray_whitespace_is_reported_on_one_line) {
    // Seen in KCD2 1.5.6's own Tables.pak: a UIName value ending in a newline character, with no
    // localization entry under either spelling. The issue text must stay readable (one line).
    LocalizationTable en{{"other", "x"}};
    const ItemDatabase db = build_item_database(
        {{"item.xml", "<ItemClasses><Armor Id=\"t\" Name=\"torso\" UIName=\"ui_nm_torsopainter_m02&#10;\"/></ItemClasses>"}},
        ItemTypeTables{}, &en, nullptr);
    const ItemRecord& r = rec(db, "t");
    CHECK(r.name_en.empty());
    CHECK_EQ(r.issues.size(), static_cast<std::size_t>(1));
    CHECK_EQ(r.issues[0], std::string("UIName \"ui_nm_torsopainter_m02\" has no localization entry"));
}
