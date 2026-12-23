#include "items/item_icons.hpp"

#include <cstring>

namespace kt::items {
namespace {

constexpr const char* kIconDir = "libs/ui/textures/icons/items/";
constexpr const char* kIconSuffix = "_icon.dds";
constexpr std::size_t kHeaderBytes = 148;  // "DDS " + DDS_HEADER + DDS_HEADER_DXT10
constexpr std::size_t kIconBytes = 64 * 64;  // BC7: one byte per pixel
constexpr std::size_t kMaxFileBytes = kHeaderBytes + 2 * kIconBytes;  // some server mods' icons carry mipmaps (4/3 of it)

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

std::uint32_t u32(const std::string& b, std::size_t at) {
    std::uint32_t v = 0;
    std::memcpy(&v, b.data() + at, sizeof(v));
    return v;
}

// The one format the game uses for these icons, with or without mipmaps after the full-size level;
// anything else has no icon in the UI.
bool is_bc7_icon(const std::string& b) {
    if (b.size() < kHeaderBytes + kIconBytes || b.compare(0, 4, "DDS ") != 0 || b.compare(84, 4, "DX10") != 0) return false;
    const std::uint32_t dxgi = u32(b, 128);
    return u32(b, 12) == IconAtlas::kIconSize && u32(b, 16) == IconAtlas::kIconSize && (dxgi == 98 || dxgi == 99);
}

}  // namespace

std::optional<IconAtlas::Uv> IconAtlas::find(const std::string& icon_id) const {
    const auto it = cells.find(lower(icon_id));
    if (it == cells.end() || height == 0) return std::nullopt;
    const float x = static_cast<float>(it->second % kColumns * kIconSize), y = static_cast<float>(it->second / kColumns * kIconSize);
    const float w = static_cast<float>(kWidth), h = static_cast<float>(height), size = static_cast<float>(kIconSize);
    // half a texel inside, so filtering never reaches the neighbouring icon
    return Uv{(x + 0.5f) / w, (y + 0.5f) / h, (x + size - 0.5f) / w, (y + size - 0.5f) / h};
}

std::shared_ptr<const IconAtlas> build_icon_atlas(const ItemLoadPlan& plan, const ItemDatabase& db, const PakOpener& open,
                                                  const std::function<bool()>& cancelled, std::string& summary) {
    std::unordered_map<std::string, bool> wanted;  // -> already has a cell
    for (const ItemRecord& r : db.records())
        if (const std::string* id = r.attr("IconId"); id && !id->empty()) wanted.emplace(lower(*id), false);

    auto atlas = std::make_shared<IconAtlas>();
    std::size_t unreadable = 0;
    std::string first_problem;
    const auto problem = [&](const std::string& why) {
        ++unreadable;
        if (first_problem.empty()) first_problem = why;
    };
    const auto read_pak = [&](const PakRef& ref) {
        std::string why;
        auto source = open(ref.path, why);
        pak::ZipArchive zip;
        if (!source || !zip.open(std::move(source), why)) return problem(ref.display + ": " + why);
        const std::size_t dir = std::strlen(kIconDir), suffix = std::strlen(kIconSuffix);
        for (const auto& e : zip.entries()) {
            const std::string& n = e.lower_name;
            if (n.size() <= dir + suffix || n.compare(0, dir, kIconDir) != 0 ||
                n.compare(n.size() - suffix, suffix, kIconSuffix) != 0)
                continue;
            const std::string id = n.substr(dir, n.size() - dir - suffix);
            if (!wanted.count(id)) continue;
            if (cancelled && cancelled()) return;
            std::string dds;
            if (!zip.read_text(e, dds, why, kMaxFileBytes)) {
                problem(ref.display + ": " + why);
                continue;
            }
            if (!is_bc7_icon(dds)) {
                problem(ref.display + ": " + e.name + " is not a 64x64 BC7 icon");
                continue;
            }
            const auto next = static_cast<std::uint32_t>(atlas->cells.size());
            if (next >= IconAtlas::kMaxIcons && !atlas->cells.count(id)) continue;
            const std::uint32_t cell = atlas->cells.emplace(id, next).first->second;
            const std::uint32_t row = cell / IconAtlas::kColumns, col = cell % IconAtlas::kColumns;
            constexpr std::uint32_t kBlocks = IconAtlas::kIconSize / 4, kBlockRowBytes = kBlocks * 16;
            const std::size_t need = static_cast<std::size_t>(row + 1) * kBlocks * IconAtlas::kRowPitch;
            if (atlas->bc7.size() < need) {
                atlas->bc7.resize(need);
                atlas->height = (row + 1) * IconAtlas::kIconSize;
            }
            for (std::uint32_t b = 0; b < kBlocks; ++b)
                std::memcpy(atlas->bc7.data() + static_cast<std::size_t>(row * kBlocks + b) * IconAtlas::kRowPitch + col * kBlockRowBytes,
                            dds.data() + kHeaderBytes + static_cast<std::size_t>(b) * kBlockRowBytes, kBlockRowBytes);
        }
    };
    if (!plan.icons.path.empty()) read_pak(plan.icons);
    else problem("IPL_GameData.pak not found");
    for (const ModRef& mod : plan.mods)
        for (const PakRef& p : mod.data_paks)
            if (!p.path.empty()) read_pak(p);

    summary = std::to_string(atlas->cells.size()) + " of " + std::to_string(wanted.size()) + " item icons";
    if (unreadable) summary += ", " + std::to_string(unreadable) + " unreadable (first: " + first_problem + ")";
    if (cancelled && cancelled()) return nullptr;
    return atlas->cells.empty() ? nullptr : atlas;
}

}  // namespace kt::items
