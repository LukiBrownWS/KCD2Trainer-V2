// Item Giver form -> grant requests (pure). Synthetic records only.
#include "test.hpp"

#include "data/mp_item_grant.hpp"
#include "catalog/item_database.hpp"
#include "render/item_grant_form.hpp"

using namespace kt::items;

namespace {
ItemDatabase db() {
    LocalizationTable en{{"ui_j", "Jasper"}}, pl{{"ui_j", "Jaspis"}};
    return build_item_database(
        {{"item__dlc.xml", R"(<ItemClasses><CraftingMaterial Type="3" Weight="0.55" Id="e0db7ff2-cde0-455f-9af8-ce4f39055196" Name="bsmt_jaspis" UIName="ui_j"/>
            <Food Id="a1b2c3d4-0000-4000-8000-000000000002" Name="apple"/><Food Id="not-a-guid" Name="odd"/></ItemClasses>)"}},
        ItemTypeTables{}, &en, &pl);
}
}  // namespace

TEST(grant_form_builds_a_request_from_the_selected_record) {
    const ItemDatabase d = db();
    GrantForm f;
    f.amount = 5;
    f.health = 100;
    const kt::ItemGrantRequest r = make_grant_request(*d.find("e0db7ff2-cde0-455f-9af8-ce4f39055196"), f, Language::Polish);
    CHECK_EQ(r.item_id, std::string("e0db7ff2-cde0-455f-9af8-ce4f39055196"));
    CHECK_EQ(r.item_name, std::string("Jaspis"));
    CHECK_EQ(r.amount, 5);
    CHECK(r.health && *r.health == 100);
    CHECK(!r.quality);
    CHECK(r.unit_weight && *r.unit_weight == 0.55);
    CHECK(r.request_id.empty());  // assigned by the service, never by the form
    f.quality = 3;
    CHECK(make_grant_request(*d.find("e0db7ff2-cde0-455f-9af8-ce4f39055196"), f, Language::English).quality == 3);
    CHECK_EQ(make_grant_request(*d.find("e0db7ff2-cde0-455f-9af8-ce4f39055196"), f, Language::English).item_name,
             std::string("Jasper"));
}

TEST(grant_form_batch_keeps_order_and_reports_missing_ids) {
    const ItemDatabase d = db();
    GrantForm f;
    f.amount = 2;
    std::vector<std::string> missing;
    const auto batch = make_grant_batch(d,
                                        {"a1b2c3d4-0000-4000-8000-000000000002", "gone",
                                         "e0db7ff2-cde0-455f-9af8-ce4f39055196", "not-a-guid"},
                                        f, Language::English, missing);
    CHECK_EQ(batch.size(), static_cast<std::size_t>(3));  // the non-GUID record is kept: the service refuses it with a reason
    CHECK_EQ(batch[0].item_name, std::string("apple"));
    CHECK_EQ(batch[1].item_name, std::string("Jasper"));
    CHECK_EQ(missing.size(), static_cast<std::size_t>(1));
    CHECK_EQ(missing[0], std::string("gone"));
    for (const auto& r : batch) CHECK_EQ(r.amount, 2);
}

TEST(grant_form_copy_kinds_are_described_honestly) {
    CHECK(describe_copy_kind(CopyMode::Definition).find("a nie przedmiot") != std::string::npos);
    CHECK(describe_copy_kind(CopyMode::GrantParameters).find("klasę, ilość, jakość i stan") != std::string::npos);
    CHECK(describe_copy_kind(CopyMode::NewInstance).find("nowy") != std::string::npos);
    CHECK(describe_copy_kind(CopyMode::FullInstance).find("nie jest obsługiwane") != std::string::npos);
}

TEST(grant_form_presets_keep_each_entry_and_unknown_items) {
    kt::ItemPreset p;
    p.name = "p";
    p.items = {{"e0db7ff2-cde0-455f-9af8-ce4f39055196", "stara nazwa", 3, std::optional<int>(2), std::optional<int>(50)},
                {"gone", "Znikły", 1, std::nullopt, std::nullopt}};
    const auto d = db();
    const auto q = make_preset_requests(&d, p, Language::English);
    CHECK_EQ(q.size(), static_cast<std::size_t>(2));
    CHECK(q[0].amount == 3 && q[0].quality == 2 && q[0].health == 50);
    CHECK(q[0].item_name != "stara nazwa");
    CHECK_EQ(q[1].item_name, std::string("Znikły"));
    CHECK_EQ(make_preset_requests(nullptr, p, Language::English).size(), static_cast<std::size_t>(2));
    GrantForm back_form;
    back_form.amount = 3;
    back_form.quality = 2;
    back_form.health = 50;
    const kt::PresetItem back = make_preset_item(*d.find("e0db7ff2-cde0-455f-9af8-ce4f39055196"), back_form, Language::English);
    CHECK(back.amount == 3 && back.quality == 2 && back.health == 50 && back.id == p.items[0].id);
}
