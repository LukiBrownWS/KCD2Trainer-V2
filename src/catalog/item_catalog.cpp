#include "catalog/item_catalog.hpp"

namespace kt::items {

std::optional<IconAtlas::Uv> IconAtlas::find(const std::string& icon_id) const {
    std::string key = icon_id;
    for (char& c : key)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    const auto it = cells.find(key);
    if (it == cells.end() || height == 0) return std::nullopt;
    const float x = static_cast<float>(it->second % kColumns * kIconSize), y = static_cast<float>(it->second / kColumns * kIconSize);
    const float w = static_cast<float>(kWidth), h = static_cast<float>(height), size = static_cast<float>(kIconSize);
    // half a texel inside, so filtering never reaches the neighbouring icon
    return Uv{(x + 0.5f) / w, (y + 0.5f) / h, (x + size - 0.5f) / w, (y + size - 0.5f) / h};
}

}  // namespace kt::items
