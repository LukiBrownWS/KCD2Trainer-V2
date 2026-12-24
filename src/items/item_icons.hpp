// The game's own item icons (IPL_GameData.pak: Libs/UI/Textures/Icons/Items/<IconId>_icon.dds, 64x64
// BC7), packed into one IconAtlas (catalog/item_catalog.hpp). The BC7 blocks are copied as they are -
// nothing is decoded. Reads game files: layer C.
#pragma once
#include <functional>
#include <memory>
#include <string>

#include "catalog/item_catalog.hpp"
#include "items/item_repository.hpp"

namespace kt::items {

// Packs the icons that `db`'s records name. A server mod's icon replaces the game's (load order). Null
// (with the reason) when none could be read. `summary` is one line for the log.
std::shared_ptr<const IconAtlas> build_icon_atlas(const ItemLoadPlan& plan, const ItemDatabase& db, const PakOpener& open,
                                                  const std::function<bool()>& cancelled, std::string& summary);

}  // namespace kt::items
