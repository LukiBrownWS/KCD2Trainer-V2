#include "test.hpp"

#include <chrono>
#include <string>

#include "catalog/item_database.hpp"
#include "catalog/item_search.hpp"

using namespace kt::items;

namespace {
ItemDatabase db() {
    LocalizationTable en{{"ui_sword", "Hunting Sword"}, {"ui_ss", "Saviour Schnapps"}, {"ui_apple", "Apple"},
                         {"ui_tunic", "Linen Tunic"}};
    LocalizationTable pl{{"ui_sword", "Miecz my\xC5\x9Bliwski"}, {"ui_ss", "Sznaps Zbawiciela"}, {"ui_apple", "Jab\xC5\x82ko"},
                         {"ui_tunic", "Lniana tunika"}};
    ItemTypeTables t;
    t.add_table_xml("food_type.xml", R"(<x><food_type food_type_id="1" food_type_name="potion"/></x>)");
    return build_item_database(
        {{"item.xml", R"(<ItemClasses>
            <MeleeWeapon Id="11111111-aaaa" Name="sword_hunting" UIName="ui_sword" Price="900"/>
            <Food Type="1" Id="22222222-bbbb" Name="savior_schnapps" UIName="ui_ss" Price="50"/>
            <Food Id="33333333-cccc" Name="apple" UIName="ui_apple" Price="2" IsQuestItem="true"/>
            <Armor UiSound="ui_inv_item_clothes" Id="44444444-dddd" Name="tunic_linen" UIName="ui_tunic"/>
            <NPCTool Id="55555555-eeee" Name="npc_broom"/>
          </ItemClasses>)"},
         {"item__test.xml", R"(<ItemClasses><MeleeWeapon Id="66666666-ffff" Name="test_sword"/></ItemClasses>)"}},
        t, &en, &pl);
}

std::vector<std::string> ids(const ItemDatabase& d, const std::vector<std::uint32_t>& hits) {
    std::vector<std::string> out;
    for (auto i : hits) out.push_back(d.records()[i].id);
    return out;
}
}  // namespace

TEST(item_search_matches_names_in_both_languages_ids_and_internal_names) {
    const ItemDatabase d = db();
    ItemSearchIndex idx(d);
    ItemQuery q;
    q.text = "sword";
    CHECK_EQ(ids(d, idx.run(q)).size(), static_cast<std::size_t>(1));  // test_sword hidden (dev)
    q.text = "MIECZ";
    CHECK_EQ(ids(d, idx.run(q))[0], std::string("11111111-aaaa"));
    q.text = "my\xC5\x9Bliw";  // Polish letters
    CHECK_EQ(idx.run(q).size(), static_cast<std::size_t>(1));
    q.text = "MY\xC5\x9A" "LIW";  // upper-case Polish S-acute folds to lower-case
    CHECK_EQ(idx.run(q).size(), static_cast<std::size_t>(1));
    q.text = "22222222";
    CHECK_EQ(ids(d, idx.run(q))[0], std::string("22222222-bbbb"));
    q.text = "savior_schnapps";
    CHECK_EQ(idx.run(q).size(), static_cast<std::size_t>(1));
    q.text = "linen tunic";  // all words must match, any order
    CHECK_EQ(idx.run(q).size(), static_cast<std::size_t>(1));
    q.text = "tunic sword";
    CHECK(idx.run(q).empty());
}

TEST(item_search_exact_id_ranks_first) {
    const ItemDatabase d = db();
    ItemSearchIndex idx(d);
    ItemQuery q;
    q.text = "33333333-cccc";
    const auto hits = idx.run(q);
    CHECK_EQ(hits.size(), static_cast<std::size_t>(1));
    CHECK_EQ(d.records()[hits[0]].id, std::string("33333333-cccc"));
}

TEST(item_search_filters_family_dev_npc_quest) {
    const ItemDatabase d = db();
    ItemSearchIndex idx(d);
    ItemQuery q;
    CHECK_EQ(idx.run(q).size(), static_cast<std::size_t>(4));  // default: no dev items, no NPC tools
    q.include_dev = true;
    q.include_npc_tools = true;
    CHECK_EQ(idx.run(q).size(), static_cast<std::size_t>(6));
    q.families = family_bit(ItemFamily::Potions);
    CHECK_EQ(ids(d, idx.run(q))[0], std::string("22222222-bbbb"));
    q.families = family_bit(ItemFamily::Food) | family_bit(ItemFamily::Clothing);
    CHECK_EQ(idx.run(q).size(), static_cast<std::size_t>(2));
    q.families = kAllFamilies;
    q.quest_only = true;
    CHECK_EQ(ids(d, idx.run(q))[0], std::string("33333333-cccc"));
    q.hide_quest = true;  // asked for only them: they are shown
    CHECK_EQ(idx.run(q).size(), static_cast<std::size_t>(1));
    q.quest_only = false;
    CHECK_EQ(idx.run(q).size(), static_cast<std::size_t>(5));  // everything but the quest apple
}

TEST(item_search_sorting) {
    const ItemDatabase d = db();
    ItemSearchIndex idx(d);
    ItemQuery q;
    q.sort = ItemSort::PriceDescending;
    auto hits = idx.run(q);
    CHECK_EQ(d.records()[hits[0]].id, std::string("11111111-aaaa"));       // 900
    CHECK_EQ(d.records()[hits.back()].id, std::string("44444444-dddd"));   // no price: last, not "0"
    q.sort = ItemSort::Name;
    q.language = Language::English;
    hits = idx.run(q);
    CHECK_EQ(d.records()[hits[0]].internal_name, std::string("apple"));
    q.language = Language::Polish;
    hits = idx.run(q);
    CHECK_EQ(d.records()[hits[0]].internal_name, std::string("apple"));  // "Jab\u0142ko" < "Lniana" < "Miecz" < "Sznaps"
    CHECK_EQ(d.records()[hits[1]].internal_name, std::string("tunic_linen"));
}

TEST(item_search_handles_empty_and_weird_queries) {
    const ItemDatabase d = db();
    ItemSearchIndex idx(d);
    ItemQuery q;
    q.text = "   ";
    CHECK_EQ(idx.run(q).size(), static_cast<std::size_t>(4));
    q.text = std::string("\xff\xfe\x00zz", 5);
    CHECK(idx.run(q).empty());
    q.text = std::string(5000, 'a');
    CHECK(idx.run(q).empty());
    ItemDatabase empty;
    ItemSearchIndex none(empty);
    CHECK(none.run(ItemQuery{}).empty());
}

TEST(item_search_large_dataset_is_fast) {
    std::string xml = "<ItemClasses>";
    for (int i = 0; i < 100000; ++i)
        xml += "<Food Id=\"id-" + std::to_string(i) + "\" Name=\"food_" + std::to_string(i) + "\" Price=\"" +
               std::to_string(i % 977) + "\"/>";
    xml += "</ItemClasses>";
    LocalizationTable en;
    const ItemDatabase d = build_item_database({{"item.xml", xml}}, ItemTypeTables{}, &en, nullptr);
    ItemSearchIndex idx(d);
    ItemQuery q;
    q.text = "food_9999";
    q.sort = ItemSort::PriceDescending;
    const auto t0 = std::chrono::steady_clock::now();
    const auto hits = idx.run(q);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CHECK_EQ(hits.size(), static_cast<std::size_t>(11));  // food_9999 and food_99990..99999
    CHECK(ms < 500.0);
}

// SPFIX-1: outside a KCD:MP session the browser hides classes that exist only in a server mod (the base
// game cannot create them), but the "server mods" source filter still reveals them.
TEST(item_search_known_classes_only_hides_mod_only_items_but_the_mod_filter_reveals_them) {
    LocalizationTable en, pl;
    const ItemDatabase d = build_item_database(
        {{"item.xml", R"(<ItemClasses><Food Id="aaaaaaaa-0000-4000-8000-000000000001" Name="base_food"/></ItemClasses>)",
          "Tables.pak", "", false},
         {"item__srv.xml", R"(<ItemClasses><Food Id="bbbbbbbb-0000-4000-8000-000000000002" Name="mod_only_food"/></ItemClasses>)",
          "server mod ashes", "", true}},
        ItemTypeTables{}, &en, &pl);
    ItemSearchIndex idx(d);
    ItemQuery q;
    CHECK_EQ(idx.run(q).size(), static_cast<std::size_t>(2));  // default: both are shown
    q.known_classes_only = true;
    const auto known = idx.run(q);
    CHECK_EQ(known.size(), static_cast<std::size_t>(1));
    CHECK_EQ(d.records()[known[0]].id, std::string("aaaaaaaa-0000-4000-8000-000000000001"));
    q.source = ItemSourceFilter::ServerMods;  // the mod filter still reveals the mod-only class
    const auto mods = idx.run(q);
    CHECK_EQ(mods.size(), static_cast<std::size_t>(1));
    CHECK_EQ(d.records()[mods[0]].id, std::string("bbbbbbbb-0000-4000-8000-000000000002"));
}
