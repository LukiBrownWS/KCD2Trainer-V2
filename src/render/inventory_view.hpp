// The player's own KCD:MP inventory joined with the item catalogue: the rows "Mój ekwipunek" shows. Pure.
#pragma once
#include <string>
#include <vector>

#include "contracts/multiplayer_state.hpp"
#include "catalog/item_database.hpp"

namespace kt::items {

struct InventoryRow {
    std::string name;                    // the server's own name, else the catalogue's, else the class id
    const ItemRecord* record = nullptr;  // into `db`; null = not in the catalogue
    InventoryEntry entry;
};

// Worn first, then by name. `filter`: part of the name or of the id, any case; empty = everything.
std::vector<InventoryRow> build_inventory_view(const OwnInventory& inventory, const ItemDatabase* db, Language lang,
                                               const std::string& filter);

}  // namespace kt::items
