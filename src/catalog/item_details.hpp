// ItemDetails: the "details" pane of one record as labelled rows. Pure. A value the data does not
// have is shown as "(not in the item data)" / "(not in the localization data)", a value that is
// present but unreadable is shown raw with "(not a number)" - never a made-up default.
#pragma once
#include <string>
#include <vector>

#include "catalog/item_model.hpp"

namespace kt::items {

struct DetailRow {
    std::string label;
    std::string value;
    bool known = true;  // false: shown as missing/unreadable
};

// The tables hold prices in tenths of a groschen: Price="13" is 1.3 in the game's inventory.
std::string price_text(double table_price);

std::vector<DetailRow> build_item_details(const ItemRecord& r, Language lang);

}  // namespace kt::items
