#include "test.hpp"

#include <map>

#include "render/item_browser_model.hpp"
#include "items/item_repository.hpp"
#include "zip_builder.hpp"

using namespace kt::items;
using namespace kt_test;

namespace {
std::shared_ptr<ItemRepository> loaded_repo() {
    auto repo = std::make_shared<ItemRepository>();
    std::map<std::wstring, std::vector<std::uint8_t>> files;
    files[L"T"] = build_zip({{"Libs/Tables/item/item.xml",
                              bytes_of(R"(<ItemClasses><Food Id="f1" Name="apple" Price="2"/><Food Id="f2" Name="bread" Price="5"/><MeleeWeapon Id="w1" Name="sword" Price="900"/></ItemClasses>)"),
                              0}});
    ItemLoadPlan p;
    p.tables = {L"T", "Tables.pak"};
    repo->load(p, [&](const std::wstring& path, std::string& why) -> std::unique_ptr<kt::pak::IByteSource> {
        auto it = files.find(path);
        if (it == files.end()) return why = "missing", nullptr;
        return std::make_unique<kt::pak::MemoryByteSource>(it->second);
    });
    return repo;
}
}  // namespace

TEST(item_browser_model_waits_for_data_then_searches) {
    ItemRepository empty;
    ItemBrowserModel idle(empty);
    idle.refresh();
    CHECK(idle.data() == nullptr);
    CHECK(idle.results().empty());

    auto repo = loaded_repo();
    ItemBrowserModel m(*repo);
    m.refresh();
    CHECK(m.data() != nullptr);
    CHECK_EQ(m.results().size(), static_cast<std::size_t>(3));
    m.query().text = "apple";
    m.refresh();
    CHECK_EQ(m.results().size(), static_cast<std::size_t>(1));
    CHECK_EQ(m.searches_run(), 2);
    m.refresh();  // nothing changed: no new search
    CHECK_EQ(m.searches_run(), 2);
}

TEST(item_browser_model_selection_and_clipboard_texts) {
    auto repo = loaded_repo();
    ItemBrowserModel m(*repo);
    m.refresh();
    CHECK(m.selected_record() == nullptr);
    CHECK(m.copy_text(CopyKind::Id).empty());
    m.select("w1");
    CHECK_EQ(m.selected_record()->internal_name, std::string("sword"));
    CHECK_EQ(m.copy_text(CopyKind::Id), std::string("w1"));
    CHECK(m.copy_text(CopyKind::Xml).find("<MeleeWeapon Id=\"w1\"") == 0);
    CHECK(m.copy_text(CopyKind::Json).find("\"id\": \"w1\"") != std::string::npos);
    m.select("no-such-id");
    CHECK(m.selected_record() == nullptr);
}

TEST(item_browser_model_export_checklist) {
    auto repo = loaded_repo();
    ItemBrowserModel m(*repo);
    m.refresh();
    m.toggle_checked("f1");
    CHECK(m.is_checked("f1"));
    m.toggle_checked("f1");
    CHECK(!m.is_checked("f1"));
    m.query().text = "a";  // apple, bread, ... ("a" occurs in apple and bread)
    m.refresh();
    m.check_all_results();
    CHECK_EQ(m.checked_ids().size(), m.results().size());
    CHECK_EQ(m.checked_count(), m.results().size());  // review M3: count without copying
    m.clear_checked();
    CHECK(m.checked_ids().empty());
    m.toggle_checked("w1");
    m.export_checked(ExportFormat::Json);
    std::string written;
    repo->process_exports(
        [&](const std::string&, const std::string& text, std::string& shown, std::string&) {
            written = text;
            shown = "x";
            return true;
        },
        2026, 1, 1, 0, 0, 0, 0);
    CHECK(written.find("\"w1\"") != std::string::npos);
    m.clear_checked();
    CHECK(!m.export_checked(ExportFormat::Json));  // nothing checked: refused, not an empty file
}
