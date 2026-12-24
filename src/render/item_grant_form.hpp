// Item Giver form -> ItemGrantRequest(s). Pure (no ImGui, no I/O): the Item Giver window fills a
// GrantForm, these functions turn the selected / checked records into requests for the
// IItemGrantService. Request ids are never assigned here (the service does it, once per grant).
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "config/settings.hpp"
#include "contracts/item_grant.hpp"
#include "catalog/item_database.hpp"

namespace kt::items {

struct GrantForm {
    int amount = 1;
    std::optional<int> quality;  // 1..4, nullopt = the class's own
    std::optional<int> health;   // 0..100, nullopt = new
};

ItemGrantRequest make_grant_request(const ItemRecord& r, const GrantForm& f, Language lang);
// One request per id, in the given order; ids not in `db` are listed in `missing` and skipped.
std::vector<ItemGrantRequest> make_grant_batch(const ItemDatabase& db, const std::vector<std::string>& ids,
                                               const GrantForm& f, Language lang, std::vector<std::string>& missing);

PresetItem make_preset_item(const ItemRecord& r, const GrantForm& f, Language lang);
// One request per entry. An entry the current catalogue (`db`, may be null) does not know is still
// requested: the game / server decides whether it exists.
std::vector<ItemGrantRequest> make_preset_requests(const ItemDatabase* db, const ItemPreset& preset, Language lang);

// The four "copy" meanings the Item Giver distinguishes, and what each really does.
enum class CopyMode { Definition, GrantParameters, NewInstance, FullInstance };
std::string describe_copy_kind(CopyMode m);

}  // namespace kt::items
