#include "test.hpp"

#include <map>
#include <string>

#include "items/item_repository.hpp"
#include "zip_builder.hpp"

using namespace kt::items;
using namespace kt_test;

namespace {

// In-memory "disk": path -> pak bytes (built with zip_builder). Synthetic test content only.
struct FakeDisk {
    std::map<std::wstring, std::vector<std::uint8_t>> files;
    PakOpener opener() {
        return [this](const std::wstring& path, std::string& why) -> std::unique_ptr<kt::pak::IByteSource> {
            auto it = files.find(path);
            if (it == files.end()) {
                why = "file not found";
                return nullptr;
            }
            return std::make_unique<kt::pak::MemoryByteSource>(it->second);
        };
    }
};

std::vector<std::uint8_t> loc_pak(const std::string& file, const std::string& rows) {
    return build_zip({{file, bytes_of("<Table>" + rows + "</Table>"), 0}});
}

FakeDisk disk() {
    FakeDisk d;
    d.files[L"T"] = build_zip(
        {{"Libs/Tables/item/item.xml",
          bytes_of(R"(<ItemClasses version="8"><Food Type="1" Id="p1" Name="potion_a" UIName="ui_p"/><Armor Id="a1" Name="tunic" UIName="ui_t" UiSound="ui_inv_item_clothes"/></ItemClasses>)"), 0},
         {"Libs/Tables/item/item__dlc.xml", bytes_of(R"(<ItemClasses><MeleeWeapon Class="1" Id="w1" Name="sword"/></ItemClasses>)"), 0},
         {"Libs/Tables/item/food_type.xml", bytes_of(R"(<x><food_type food_type_id="1" food_type_name="potion"/></x>)"), 0},
         {"Libs/Tables/item/weapon_class.xml", bytes_of(R"(<x><MeleeWeaponClass id="1" name="sword"/></x>)"), 0},
         {"Libs/Tables/item/InventoryPreset.xml", bytes_of(R"(<x><Preset Id="not-an-item" Name="n"/></x>)"), 0},
         {"Libs/Tables/rpg/other.xml", bytes_of(R"(<Food Id="elsewhere" Name="x"/>)"), 0}});
    d.files[L"EN"] = loc_pak("text_ui_items.xml", "<Row><Cell>ui_p</Cell><Cell>Potion A</Cell></Row><Row><Cell>ui_t</Cell><Cell>Tunic</Cell></Row>");
    d.files[L"PL"] = loc_pak("text_ui_items.xml", "<Row><Cell>ui_p</Cell><Cell>Potion A</Cell><Cell>Mikstura A</Cell></Row>");
    d.files[L"MOD1"] = build_zip(
        {{"Libs/Tables/Item/item__mod_one.xml",
          bytes_of(R"(<ItemClasses><Armor Id="a1" Name="tunic_mod" UIName="ui_tm" UiSound="ui_inv_item_clothes"/><Armor Id="m1" Name="mod_dress" UIName="ui_md"/></ItemClasses>)"), 0},
         {"Libs/Tables/item/armor_type__mod_one.xml", bytes_of(R"(<x><armor_type Id="900" Name="ModDress"/></x>)"), 0}});
    d.files[L"MOD1_EN"] = loc_pak("text_ui_mod_one.xml", "<Row><Cell>ui_md</Cell><Cell>Mod Dress</Cell></Row><Row><Cell>ui_tm</Cell><Cell>Tunic (mod)</Cell></Row>");
    d.files[L"BROKEN"] = bytes_of("this is not a pak");
    return d;
}

ItemLoadPlan plan() {
    ItemLoadPlan p;
    p.tables = {L"T", "Tables.pak"};
    p.loc_en = {L"EN", "English_xml.pak"};
    p.loc_pl = {L"PL", "Polish_xml.pak"};
    ModRef m1;
    m1.modid = "mod_one";
    m1.folder = "01_mod_one";
    m1.data_paks = {{L"MOD1", "mod_one.pak"}, {L"BROKEN", "broken.pak"}};
    m1.loc_en = {L"MOD1_EN", "English_xml.pak"};
    p.mods.push_back(m1);
    ModRef m2;
    m2.modid = "mod_empty";
    m2.folder = "02_mod_empty";
    p.mods.push_back(m2);
    return p;
}

}  // namespace

TEST(item_repo_loads_base_game_and_server_mods) {
    FakeDisk d = disk();
    ItemRepository repo;
    CHECK(repo.status().state == RepoState::Idle);
    repo.load(plan(), d.opener());
    const auto st = repo.status();
    CHECK(st.state == RepoState::Ready);
    const auto snap = repo.snapshot();
    CHECK(snap != nullptr);
    const ItemDatabase& db = snap->db;
    CHECK_EQ(db.records().size(), static_cast<std::size_t>(4));  // p1, a1 (overridden), w1, m1
    CHECK(db.find("not-an-item") == nullptr);  // only item.xml / item__*.xml are item tables
    CHECK(db.find("elsewhere") == nullptr);
    CHECK_EQ(db.find("p1")->name_pl, std::string("Mikstura A"));
    CHECK(db.find("p1")->category == ItemCategory::Potion);
    CHECK_EQ(db.find("w1")->type_label, std::string("sword"));
    const ItemRecord* a1 = db.find("a1");
    CHECK_EQ(a1->internal_name, std::string("tunic_mod"));
    CHECK_EQ(a1->name_en, std::string("Tunic (mod)"));  // mod localization merged
    CHECK_EQ(a1->origin, std::string("server mod mod_one"));
    CHECK_EQ(a1->source_path, std::string("mod_one.pak/Libs/Tables/Item/item__mod_one.xml"));
    CHECK_EQ(snap->mods_with_items, static_cast<std::size_t>(1));
    CHECK_EQ(snap->mods_total, static_cast<std::size_t>(2));
    bool broken_noted = false;
    for (const auto& n : snap->notes) broken_noted = broken_noted || n.find("broken.pak") != std::string::npos;
    CHECK(broken_noted);  // a corrupt mod pak is reported, the rest still loads
    CHECK(snap->index != nullptr);
    ItemQuery q;
    q.source = ItemSourceFilter::ServerMods;
    CHECK_EQ(snap->index->run(q).size(), static_cast<std::size_t>(2));
}

TEST(item_repo_missing_tables_pak_fails_with_reason) {
    FakeDisk d;
    ItemRepository repo;
    ItemLoadPlan p;
    p.tables = {L"nowhere", "Tables.pak"};
    repo.load(p, d.opener());
    CHECK(repo.status().state == RepoState::Failed);
    CHECK(repo.status().message.find("Tables.pak") != std::string::npos);
    CHECK(repo.snapshot() == nullptr);

    ItemRepository repo2;
    ItemLoadPlan none;  // discovery found no game folder at all
    none.discovery_error = "game Data folder not found next to the game executable";
    repo2.load(none, d.opener());
    CHECK(repo2.status().state == RepoState::Failed);
    CHECK(repo2.status().message.find("Data folder") != std::string::npos);
}

TEST(item_repo_missing_localization_still_loads_with_a_note) {
    FakeDisk d = disk();
    ItemLoadPlan p = plan();
    p.loc_en = {L"gone", "English_xml.pak"};
    p.loc_pl = {};
    ItemRepository repo;
    repo.load(p, d.opener());
    CHECK(repo.status().state == RepoState::Ready);
    const auto snap = repo.snapshot();
    CHECK(snap->db.find("p1")->name_en.empty());
    bool noted = false;
    for (const auto& n : snap->notes) noted = noted || n.find("English_xml.pak") != std::string::npos;
    CHECK(noted);
}

TEST(item_repo_export_queue_writes_through_the_injected_writer) {
    FakeDisk d = disk();
    ItemRepository repo;
    repo.load(plan(), d.opener());
    std::string written_name, written_text;
    ExportWriter writer = [&](const std::string& name, const std::string& text, std::string& path_shown, std::string&) {
        written_name = name;
        written_text = text;
        path_shown = "exports\\" + name;
        return true;
    };
    CHECK(!repo.process_exports(writer, 2026, 12, 22, 5, 6, 7, 0));  // nothing queued
    repo.request_export({"p1", "m1", "does-not-exist"}, ExportFormat::Json);
    CHECK(repo.process_exports(writer, 2026, 12, 22, 5, 6, 7, 42));
    CHECK_EQ(written_name, std::string("items_20261222_050607_042.json"));
    CHECK(written_text.find("\"count\": 2") != std::string::npos);
    CHECK(repo.status().export_message.find("2 item") != std::string::npos);
    CHECK(repo.status().export_message.find("1 id") != std::string::npos);  // the unknown id is reported
    ExportWriter failing = [](const std::string&, const std::string&, std::string&, std::string& why) {
        why = "disk full";
        return false;
    };
    repo.request_export({"p1"}, ExportFormat::Xml);
    CHECK(repo.process_exports(failing, 2026, 12, 22, 5, 6, 8, 0));
    CHECK(repo.status().export_message.find("disk full") != std::string::npos);
}

TEST(item_repo_untrusted_mods_are_bounded_and_noted) {
    FakeDisk d = disk();
    // review I1: a mod entry larger than the per-entry cap is skipped with a note, not loaded
    std::string huge = "<ItemClasses>" + std::string(17u << 20, ' ') + "<Food Id=\"big\" Name=\"b\"/></ItemClasses>";
    d.files[L"BIG"] = build_zip({{"Libs/Tables/item/item__big.xml", bytes_of(huge), 0},
                                  {"Libs/Tables/item/item.xml", bytes_of(R"(<ItemClasses><Food Id="modbase" Name="x"/></ItemClasses>)"), 0},
                                  {"Libs/Tables/item/food_type__big.xml", bytes_of("garbage"), 14}});  // unreadable type table
    ItemLoadPlan p = plan();
    ModRef big;
    big.modid = "big_mod";
    big.folder = "03_big";
    big.data_paks = {{L"BIG", "big.PAK"}};
    p.mods.push_back(big);
    ItemRepository repo;
    repo.load(p, d.opener());
    CHECK(repo.status().state == RepoState::Ready);
    const auto snap = repo.snapshot();
    CHECK(snap->db.find("big") == nullptr);
    CHECK(snap->db.find("modbase") == nullptr);  // a mod's own item.xml is not a patch file: skipped
    int notes = 0;
    for (const auto& n : snap->notes)
        if (n.find("big_mod") != std::string::npos) ++notes;
    CHECK(notes >= 3);  // oversized entry, ignored item.xml, unreadable type table
}

TEST(item_repo_load_can_be_cancelled_between_mods) {
    FakeDisk d = disk();
    ItemRepository repo;
    int checks = 0;
    repo.load(plan(), d.opener(), [&] { return ++checks > 1; });
    CHECK(repo.status().state == RepoState::Failed);
    CHECK(repo.status().message.find("cancelled") != std::string::npos);
}

TEST(item_repo_fail_sets_a_reason) {
    ItemRepository repo;
    repo.fail("item loading crashed: std::bad_alloc");
    CHECK(repo.status().state == RepoState::Failed);
    CHECK(repo.status().message.find("bad_alloc") != std::string::npos);
}

TEST(item_repo_export_error_message_does_not_change_the_load_state) {
    FakeDisk d = disk();
    ItemRepository repo;
    repo.load(plan(), d.opener());
    repo.report_export_error("export failed: internal error (std::bad_alloc)");
    CHECK(repo.status().state == RepoState::Ready);  // the browser keeps working
    CHECK(repo.status().export_message.find("bad_alloc") != std::string::npos);
}

TEST(item_repo_mod_localization_counts_toward_the_budget) {
    FakeDisk d = disk();
    // an oversized mod localization entry is skipped with a note (per-entry cap), base names stay
    d.files[L"MOD1_EN"] = loc_pak("text_ui_huge.xml", std::string(17u << 20, ' '));
    ItemRepository repo;
    repo.load(plan(), d.opener());
    CHECK(repo.status().state == RepoState::Ready);
    bool noted = false;
    for (const auto& n : repo.snapshot()->notes) noted = noted || n.find("text_ui_huge.xml") != std::string::npos;
    CHECK(noted);
}
