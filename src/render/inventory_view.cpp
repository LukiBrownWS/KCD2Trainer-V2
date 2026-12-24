#include "render/inventory_view.hpp"

#include <algorithm>
#include <utility>

#include "catalog/item_search.hpp"

namespace kt::items {

std::vector<InventoryRow> build_inventory_view(const OwnInventory& inventory, const ItemDatabase* db, Language lang,
                                               const std::string& filter) {
    const std::string wanted = fold_case(filter);
    std::vector<std::pair<std::string, InventoryRow>> rows;  // folded name -> row
    for (const InventoryEntry& e : inventory.entries) {
        InventoryRow row;
        row.entry = e;
        const std::string id = fold_case(e.item);
        if (db) {
            row.record = db->find(e.item);
            if (!row.record) row.record = db->find(id);
        }
        row.name = !e.name.empty() ? e.name : row.record ? row.record->display_name(lang) : e.item;
        std::string folded = fold_case(row.name);
        if (!wanted.empty() && folded.find(wanted) == std::string::npos && id.find(wanted) == std::string::npos) continue;
        rows.emplace_back(std::move(folded), std::move(row));
    }
    std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
        if (a.second.entry.worn != b.second.entry.worn) return a.second.entry.worn;
        return a.first < b.first;
    });
    std::vector<InventoryRow> out;
    out.reserve(rows.size());
    for (auto& r : rows) out.push_back(std::move(r.second));
    return out;
}

}  // namespace kt::items
