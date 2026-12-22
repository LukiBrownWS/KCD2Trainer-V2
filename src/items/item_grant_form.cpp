#include "items/item_grant_form.hpp"

namespace kt::items {

ItemGrantRequest make_grant_request(const ItemRecord& r, const GrantForm& f, Language lang) {
    ItemGrantRequest q;
    q.item_id = r.id;
    q.item_name = r.display_name(lang);
    q.amount = f.amount;
    q.quality = f.quality;
    q.health = f.health;
    q.unit_weight = r.weight;
    q.max_quality = r.max_quality.value_or(1);
    q.quest = r.quest;
    return q;
}

std::vector<ItemGrantRequest> make_grant_batch(const ItemDatabase& db, const std::vector<std::string>& ids,
                                               const GrantForm& f, Language lang, std::vector<std::string>& missing) {
    std::vector<ItemGrantRequest> out;
    missing.clear();
    for (const auto& id : ids) {
        if (const ItemRecord* r = db.find(id)) out.push_back(make_grant_request(*r, f, lang));
        else missing.push_back(id);
    }
    return out;
}

std::string describe_copy_kind(CopyMode m) {
    switch (m) {
        case CopyMode::Definition:
            return "Copies the item's definition (its table record as XML/JSON) to the clipboard - text, not an item in "
                   "your inventory.";
        case CopyMode::GrantParameters:
            return "Copies the grant parameters (class, amount, quality and condition) to the clipboard - all that "
                   "can be recreated.";
        case CopyMode::NewInstance:
            return "Adds a new item of the same class (Add to Inventory / Repeat Last Grant).";
        case CopyMode::FullInstance:
            return "Duplicating an inventory item with its individual metadata (tags, exact wear history, custom "
                   "names) is not supported: only class, amount, condition and quality can be recreated.";
    }
    return {};
}

}  // namespace kt::items
