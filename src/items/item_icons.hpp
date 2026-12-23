// The game's own item icons (IPL_GameData.pak: Libs/UI/Textures/Icons/Items/<IconId>_icon.dds, 64x64
// BC7), packed into one texture so the UI needs a single GPU upload and a single descriptor. The BC7
// blocks are copied as they are - nothing is decoded. Pure data: no GPU and no ImGui here.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "items/item_repository.hpp"

namespace kt::items {

struct IconAtlas {
    static constexpr std::uint32_t kIconSize = 64;    // pixels
    static constexpr std::uint32_t kColumns = 64;     // icons per row -> 4096 pixels wide
    static constexpr std::uint32_t kMaxIcons = 16384; // 16384 pixels high: Direct3D 12's limit
    static constexpr std::uint32_t kWidth = kColumns * kIconSize;
    static constexpr std::uint32_t kRowPitch = kWidth / 4 * 16;  // bytes per row of 4x4 blocks

    struct Uv {
        float u0, v0, u1, v1;
    };

    std::uint32_t height = 0;             // pixels
    std::vector<std::uint8_t> bc7;        // height / 4 block rows of kRowPitch bytes
    std::unordered_map<std::string, std::uint32_t> cells;  // lower-case IconId -> cell index

    std::optional<Uv> find(const std::string& icon_id) const;
};

// Packs the icons that `db`'s records name. A server mod's icon replaces the game's (load order). Null
// (with the reason) when none could be read. `summary` is one line for the log.
std::shared_ptr<const IconAtlas> build_icon_atlas(const ItemLoadPlan& plan, const ItemDatabase& db, const PakOpener& open,
                                                  const std::function<bool()>& cancelled, std::string& summary);

}  // namespace kt::items
