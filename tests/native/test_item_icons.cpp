#include "test.hpp"

#include <map>
#include <string>

#include "catalog/item_details.hpp"
#include "items/item_icons.hpp"
#include "zip_builder.hpp"

using namespace kt::items;
using namespace kt_test;

namespace {

// A synthetic 64x64 BC7 DDS whose every block byte is `fill`.
std::vector<std::uint8_t> icon(std::uint8_t fill, std::uint32_t size = 64, std::uint32_t dxgi = 98) {
    std::vector<std::uint8_t> b(148, 0);
    const auto put = [&b](std::size_t at, std::uint32_t v) {
        for (int i = 0; i < 4; ++i) b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
    };
    b[0] = 'D', b[1] = 'D', b[2] = 'S', b[3] = ' ';
    put(12, size);
    put(16, size);
    b[84] = 'D', b[85] = 'X', b[86] = '1', b[87] = '0';
    put(128, dxgi);
    b.insert(b.end(), static_cast<std::size_t>(size) * size, fill);
    return b;
}

struct Disk {
    std::map<std::wstring, std::vector<std::uint8_t>> files;
    PakOpener opener() {
        return [this](const std::wstring& path, std::string& why) -> std::unique_ptr<kt::pak::IByteSource> {
            const auto it = files.find(path);
            if (it == files.end()) return why = "file not found", nullptr;
            return std::make_unique<kt::pak::MemoryByteSource>(it->second);
        };
    }
};

ItemDatabase db_with_icons(int count) {
    std::string xml = "<ItemClasses>";
    for (int i = 0; i < count; ++i)
        xml += "<Food Id=\"id" + std::to_string(i) + "\" Name=\"n\" IconId=\"Icon" + std::to_string(i) + "\"/>";
    return build_item_database({{"item.xml", xml + "</ItemClasses>"}}, ItemTypeTables{}, nullptr, nullptr);
}

const std::string kDir = "Libs/UI/Textures/Icons/Items/";

// first byte of the icon's block row `row` in the atlas
int byte_at(const IconAtlas& a, const std::string& id, std::uint32_t row) {
    const std::uint32_t cell = a.cells.at(id);
    return a.bc7[static_cast<std::size_t>(cell / 64 * 16 + row) * IconAtlas::kRowPitch + cell % 64 * 256];
}

}  // namespace

TEST(item_icons_are_packed_and_mods_replace_the_games_icon) {
    Disk d;
    std::vector<ZipBuildEntry> game;
    for (int i = 0; i < 65; ++i) game.push_back({kDir + "icon" + std::to_string(i) + "_icon.dds", icon(static_cast<std::uint8_t>(i + 1)), 0});
    game.push_back({kDir + "not_an_item_icon.dds", icon(200), 0});
    d.files[L"G"] = build_zip(game);
    d.files[L"M"] = build_zip({{kDir + "ICON3_icon.dds", icon(99), 0}});
    ItemLoadPlan plan;
    plan.icons = {L"G", "IPL_GameData.pak"};
    ModRef mod;
    mod.data_paks = {{L"M", "mod.pak"}};
    plan.mods.push_back(mod);
    std::string summary;
    const auto a = build_icon_atlas(plan, db_with_icons(65), d.opener(), nullptr, summary);
    CHECK(a != nullptr);
    if (!a) return;
    CHECK_EQ(a->cells.size(), std::size_t(65));  // the icon no item uses is left out
    CHECK_EQ(a->height, 128u);                   // 65 icons, 64 per row
    CHECK_EQ(a->bc7.size(), std::size_t(IconAtlas::kRowPitch) * 32);
    CHECK_EQ(byte_at(*a, "icon0", 0), 1);
    CHECK_EQ(byte_at(*a, "icon64", 15), 65);
    CHECK_EQ(byte_at(*a, "icon3", 7), 99);
    CHECK_EQ(byte_at(*a, "icon4", 7), 5);
    const auto uv = a->find("Icon64");  // case does not matter; second row, first column
    CHECK(uv && uv->u0 < 0.01f && uv->v0 > 0.5f && uv->v1 < 1.0f);
    CHECK(!a->find("nothing"));
    CHECK_EQ(summary, std::string("65 of 65 item icons"));
}

TEST(item_icons_bad_or_missing_files_only_cost_their_own_icon) {
    Disk d;
    auto truncated = icon(1);
    truncated.resize(900);
    auto huge = icon(1);
    huge.resize(100000);
    d.files[L"G"] = build_zip({{kDir + "icon0_icon.dds", truncated, 0},
                               {kDir + "icon1_icon.dds", icon(7), 0},
                               {kDir + "icon2_icon.dds", icon(7, 32), 0},
                               {kDir + "icon3_icon.dds", icon(7, 64, 28), 0},
                               {kDir + "icon4_icon.dds", huge, 0},
                               {kDir + "_icon.dds", icon(7), 0}});
    ItemLoadPlan plan;
    plan.icons = {L"G", "IPL_GameData.pak"};
    std::string summary;
    const auto a = build_icon_atlas(plan, db_with_icons(6), d.opener(), nullptr, summary);
    CHECK(a && a->cells.size() == 1 && a->find("icon1"));
    CHECK(summary.find("1 of 6 item icons, 4 unreadable") != std::string::npos);

    CHECK(build_icon_atlas(ItemLoadPlan{}, db_with_icons(1), d.opener(), nullptr, summary) == nullptr);
    CHECK(summary.find("not found") != std::string::npos);
    CHECK(build_icon_atlas(plan, db_with_icons(6), d.opener(), [] { return true; }, summary) == nullptr);
}

// Server mods ship 64x64 BC7 icons with mipmaps too (kcdrp_*.pak: 7 levels, 5636 bytes). The first
// level is the same picture as the game's own single-level files.
TEST(item_icons_with_mipmaps_use_their_first_level) {
    Disk d;
    auto with_mips = icon(7);
    with_mips.resize(5636, 250);
    d.files[L"G"] = build_zip({{kDir + "icon0_icon.dds", with_mips, 0}, {kDir + "icon1_icon.dds", icon(9), 0}});
    ItemLoadPlan plan;
    plan.icons = {L"G", "IPL_GameData.pak"};
    std::string summary;
    const auto a = build_icon_atlas(plan, db_with_icons(2), d.opener(), nullptr, summary);
    CHECK(a && a->find("icon0") && a->find("icon1"));
    if (!a || !a->find("icon0")) return;
    CHECK_EQ(byte_at(*a, "icon0", 0), 7);
    CHECK_EQ(byte_at(*a, "icon0", 15), 7);
    CHECK_EQ(byte_at(*a, "icon1", 0), 9);  // the smaller levels never reach a neighbour
    CHECK_EQ(summary, std::string("2 of 2 item icons"));
}

// Price="13" is shown as 1.3 by the game, 420 as 42, 50 as 5 (user's screenshots, 2026-12-22).
TEST(item_price_is_shown_in_groschen_like_the_game) {
    CHECK_EQ(price_text(13), std::string("1.3"));
    CHECK_EQ(price_text(420), std::string("42"));
    CHECK_EQ(price_text(50), std::string("5"));
    CHECK_EQ(price_text(0), std::string("0"));
    CHECK_EQ(price_text(42.7), std::string("4.27"));
}
