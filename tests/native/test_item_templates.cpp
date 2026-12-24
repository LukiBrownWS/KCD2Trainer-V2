#include "test.hpp"

#include <string>

#include "catalog/item_database.hpp"
#include "catalog/item_details.hpp"
#include "catalog/item_templates.hpp"
#include "core/json.hpp"

using namespace kt::items;

namespace {
ItemDatabase db() {
    LocalizationTable en{{"ui_ss", "Saviour \"Schnapps\" & co"}};
    ItemTypeTables t;
    t.add_table_xml("food_type.xml", R"(<x><food_type food_type_id="1" food_type_name="potion"/></x>)");
    return build_item_database(
        {{"item.xml", R"(<ItemClasses><Food HealthBenefit="40" Type="1" Price="50" Weight="0.2" Id="ss-1" Name="savior_schnapps" UIName="ui_ss" Note="a &lt;b&gt; &amp; &quot;c&quot;"/>
                         <MeleeWeapon Attack="40" Class="1" Id="w-1" Name="sword"/>
                         <Armor DefenseStab="30" Id="a-1" Name="plate" UiSound="ui_inv_item_armor_plate" Price="x"/></ItemClasses>)"}},
        t, &en, nullptr);
}
const ItemRecord& rec(const ItemDatabase& d, const char* id) { return *d.find(id); }
bool has_row(const std::vector<DetailRow>& rows, const std::string& label, const std::string& value) {
    for (const auto& r : rows)
        if (r.label == label && r.value == value) return true;
    return false;
}
}  // namespace

TEST(item_definition_xml_reproduces_the_element_in_attribute_order) {
    const ItemDatabase d = db();
    const std::string xml = item_definition_xml(rec(d, "ss-1"));
    CHECK_EQ(xml, std::string("<Food HealthBenefit=\"40\" Type=\"1\" Price=\"50\" Weight=\"0.2\" Id=\"ss-1\" "
                              "Name=\"savior_schnapps\" UIName=\"ui_ss\" Note=\"a &lt;b&gt; &amp; &quot;c&quot;\" />"));
}

TEST(item_definition_json_is_valid_and_complete) {
    const ItemDatabase d = db();
    const std::string js = item_definition_json(rec(d, "ss-1"));
    kt::net::JsonValue v;
    std::string err;
    CHECK(kt::net::parse_json(js, v, err));
    CHECK_EQ(v.get("id")->as_string(), std::string("ss-1"));
    CHECK_EQ(v.get("kind")->as_string(), std::string("Food"));
    CHECK_EQ(v.get("category")->as_string(), std::string("Potion / alchemy"));
    CHECK_EQ(v.get("name_en")->as_string(), std::string("Saviour \"Schnapps\" & co"));
    CHECK(v.get("name_pl")->is_null());  // unknown stays null, not ""
    CHECK_EQ(v.get("source")->as_string(), std::string("Tables.pak/Libs/Tables/item/item.xml"));
    CHECK_EQ(v.get("attributes")->get("Note")->as_string(), std::string("a <b> & \"c\""));
}

TEST(item_export_documents_parse_and_count) {
    const ItemDatabase d = db();
    std::vector<const ItemRecord*> sel{&rec(d, "ss-1"), &rec(d, "w-1")};
    const std::string js = export_items(sel, ExportFormat::Json, "KCD2 1.5.6 test");
    kt::net::JsonValue v;
    std::string err;
    CHECK(kt::net::parse_json(js, v, err));
    CHECK_EQ(v.get("count")->as_number(), 2.0);
    CHECK_EQ(v.get("items")->items.size(), static_cast<std::size_t>(2));
    CHECK_EQ(v.get("game_data")->as_string(), std::string("KCD2 1.5.6 test"));
    const std::string xml = export_items(sel, ExportFormat::Xml, "KCD2 1.5.6 test");
    CHECK(xml.find("<KCD2TrainerItemExport count=\"2\"") != std::string::npos);
    CHECK(xml.find("<MeleeWeapon Attack=\"40\"") != std::string::npos);
    CHECK(xml.find("</KCD2TrainerItemExport>") != std::string::npos);
}

TEST(item_export_file_name_is_safe_and_timestamped) {
    CHECK_EQ(export_file_name(ExportFormat::Json, 2026, 12, 22, 4, 5, 6, 7), std::string("items_20261222_040506_007.json"));
    CHECK_EQ(export_file_name(ExportFormat::Xml, 2026, 1, 2, 3, 4, 5, 999), std::string("items_20260102_030405_999.xml"));
}

TEST(item_details_show_known_values_and_mark_missing_ones) {
    const ItemDatabase d = db();
    const auto potion = build_item_details(rec(d, "ss-1"), Language::English);
    CHECK(has_row(potion, "Name", "Saviour \"Schnapps\" & co"));
    CHECK(has_row(potion, "Category", "Potion / alchemy"));
    CHECK(has_row(potion, "Type", "potion"));
    CHECK(has_row(potion, "Price", "5 groschen"));
    CHECK(has_row(potion, "Weight", "0.2"));
    CHECK(has_row(potion, "Health benefit", "40"));
    CHECK(has_row(potion, "Description", "(not in the localization data)"));
    CHECK(has_row(potion, "Max quality", "(not in the item data)"));
    const auto armour = build_item_details(rec(d, "a-1"), Language::English);
    CHECK(has_row(armour, "Defence (stab)", "30"));
    CHECK(has_row(armour, "Price", "\"x\" (not a number)"));
    CHECK(has_row(armour, "Name", "plate (no localized name)"));
    const auto potion_pl = build_item_details(rec(d, "ss-1"), Language::Polish);  // review M5: fallback is marked
    CHECK(has_row(potion_pl, "Nazwa", "Saviour \"Schnapps\" & co (EN – brak polskiej nazwy)"));
    CHECK(has_row(potion_pl, "Kategoria", "Mikstura / alchemia"));
    CHECK(has_row(potion_pl, "Najwyższa jakość", "(brak w danych gry)"));
    bool issue = false;
    for (const auto& r : armour) issue = issue || r.label == "Data issue";
    CHECK(issue);
    const auto weapon = build_item_details(rec(d, "w-1"), Language::English);
    CHECK(has_row(weapon, "Attack", "40"));
    CHECK(has_row(weapon, "Type", "class 1 (not in weapon_class.xml)"));
}
