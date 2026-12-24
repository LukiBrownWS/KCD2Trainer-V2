// The item catalogue as the UI sees it (layer A): what is loaded, its status, the icons, and a queue
// for exports. Pure data and an interface - no file access. The provider that reads the game files
// (items/item_repository, layer C) implements IItemCatalog; the UI (layer B) knows only this header.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "catalog/item_database.hpp"
#include "catalog/item_search.hpp"
#include "catalog/item_templates.hpp"

namespace kt::items {

struct LoadedItems {
    LoadedItems() = default;
    // `index` refers to `db` inside this same object: never copy or move it (review M10).
    LoadedItems(const LoadedItems&) = delete;
    LoadedItems& operator=(const LoadedItems&) = delete;
    ItemDatabase db;
    std::unique_ptr<ItemSearchIndex> index;  // over `db` (same object, never moved after construction)
    std::size_t mods_total = 0;
    std::size_t mods_with_items = 0;
    std::vector<std::string> notes;  // non-fatal problems: missing localization, unreadable mod paks, ...
    std::string game_data_label;     // for exports
};

enum class RepoState { Idle, Loading, Ready, Failed };

struct RepoStatus {
    RepoState state = RepoState::Idle;
    std::string message;         // what is happening / why it failed
    std::string export_message;  // result of the last export
};

// The game's own item icons packed into one BC7 texture (built by items/item_icons, layer C), so the
// UI needs a single GPU upload and a single descriptor. Pure data: no GPU and no ImGui here.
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

class IItemCatalog {
public:
    virtual ~IItemCatalog() = default;
    virtual RepoStatus status() const = 0;
    virtual std::shared_ptr<const LoadedItems> snapshot() const = 0;  // null until loaded
    virtual std::shared_ptr<const IconAtlas> icons() const = 0;       // null until loaded, or when there are none
    virtual void request_export(std::vector<std::string> ids, ExportFormat fmt) = 0;  // any thread (the UI)
};

}  // namespace kt::items
