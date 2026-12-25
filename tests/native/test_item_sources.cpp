#include "test.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

#include "items/item_sources.hpp"

using namespace kt::items;

TEST(mod_manifest_parse) {
    const auto m = parse_mod_manifest(
        "<?xml version='1.0'?>\n<kcd_mod>\n <info>\n  <name>AotC Miecze</name>\n  <modid>aotc_miecze</modid>\n </info>\n</kcd_mod>");
    CHECK_EQ(m.modid, std::string("aotc_miecze"));
    CHECK_EQ(m.name, std::string("AotC Miecze"));
    const auto broken = parse_mod_manifest("<kcd_mod><modid>unterminated");
    CHECK(broken.modid.empty());
    CHECK(parse_mod_manifest("").name.empty());
}

#ifdef _WIN32
TEST(discovery_without_a_game_folder_says_why) {
    const ItemLoadPlan p = discover_item_sources(L"C:\\definitely\\not\\a\\game\\folder", L"C:\\no\\kcdmp");
    CHECK(!p.discovery_error.empty());
}

// Opt-in: the REAL game data on this machine. KT_LIVE_GAME_EXE_DIR=<folder of KingdomCome.exe>,
// optional KT_LIVE_KCDMP_DIR=<%LOCALAPPDATA%\KcdMp>. Prints what was actually read.
TEST(live_game_item_data_loads_when_requested) {
    const char* exe = std::getenv("KT_LIVE_GAME_EXE_DIR");
    if (!exe || !*exe) SKIP("needs KT_LIVE_GAME_EXE_DIR=<folder of KingdomCome.exe>");
    const char* mp = std::getenv("KT_LIVE_KCDMP_DIR");
    auto wide = [](const char* s) {
        std::wstring w;
        for (; s && *s; ++s) w += static_cast<wchar_t>(static_cast<unsigned char>(*s));
        return w;
    };
    const ItemLoadPlan plan = discover_item_sources(wide(exe), mp ? wide(mp) : L"C:\\no\\kcdmp");
    CHECK(plan.discovery_error.empty());
    ItemRepository repo;
    repo.load(plan, file_pak_opener());
    const auto st = repo.status();
    CHECK(st.state == RepoState::Ready);
    std::printf("  live: %s\n", st.message.c_str());
    const auto snap = repo.snapshot();
    if (!snap) return;
    const ItemLoadStats& s = snap->db.stats();
    std::printf("  live: nested(non-record)=%zu\n", s.nested_elements);
    std::printf("  live: elements=%zu skipped_no_id=%zu unknown_kind=%zu dup=%zu issues=%zu en=%zu pl=%zu mods=%zu/%zu\n",
                s.elements_seen, s.skipped_without_id, s.skipped_unknown_kind, s.duplicate_ids, s.records_with_issues,
                s.localized_en, s.localized_pl, snap->mods_with_items, snap->mods_total);
    for (int c = 0; c < static_cast<int>(ItemCategory::Count); ++c)
        std::printf("  live: %-26s %zu\n", to_string(static_cast<ItemCategory>(c)), snap->db.count(static_cast<ItemCategory>(c)));
    for (const auto& n : snap->notes) std::printf("  live note: %s\n", n.c_str());
    int shown = 0;
    std::size_t no_name = 0, no_name_key = 0;
    for (const auto& r : snap->db.records()) {
        if (!r.issues.empty() && shown < 8) {
            std::printf("  live issue: %s [%s] %s\n", r.id.c_str(), r.origin.c_str(), r.issues[0].c_str());
            ++shown;
        }
        if (r.name_en.empty() && r.name_pl.empty()) (r.ui_key.empty() ? no_name_key : no_name)++;
    }
    std::printf("  live: without a localized name: %zu with an unresolved UIName, %zu with no UIName at all\n", no_name,
                no_name_key);
    CHECK(snap->db.records().size() > 1000);
}
#endif
