// ItemSearch: in-memory search over an ItemDatabase. Pure; the index is built once per database
// (lower-cased search text per record), each query is a linear scan - ~6.8k real records, and the
// tests hold 100k synthetic records under 500 ms.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "catalog/item_database.hpp"

namespace kt::items {

constexpr std::uint32_t family_bit(ItemFamily f) { return 1u << static_cast<unsigned>(f); }
constexpr std::uint32_t kAllFamilies = (1u << static_cast<unsigned>(ItemFamily::Count)) - 1u;

enum class ItemSort { Name, Category, PriceDescending, PriceAscending, WeightDescending };
enum class ItemSourceFilter { All, BaseGame, ServerMods };

struct ItemQuery {
    std::string text;  // every whitespace-separated word must occur (any order) in the record's names/id
    std::uint32_t families = kAllFamilies;
    int category = -1;               // one ItemCategory, -1 = every one
    bool include_dev = false;        // item__test.xml / item__autotests.xml
    bool include_npc_tools = false;  // NPCTool records (not player items)
    bool quest_only = false;
    bool hide_quest = false;         // quest_only wins
    ItemSourceFilter source = ItemSourceFilter::All;
    // Outside a KCD:MP session the game can only create classes from its own Tables.pak, so by default the
    // browser hides classes that exist only in a server mod (SPFIX-1). An explicit source == ServerMods
    // still reveals them (the "server mods" filter stays usable).
    bool known_classes_only = false;
    ItemSort sort = ItemSort::Name;
    Language language = Language::English;  // for sorting by name
};

// Unicode-aware lower-casing for Latin text (ASCII, Latin-1 Supplement, Latin Extended-A - covers
// Polish and Czech letters); other characters pass through unchanged. Locale-independent.
std::string fold_case(const std::string& utf8);

class ItemSearchIndex {
public:
    explicit ItemSearchIndex(const ItemDatabase& db);
    // Indices into db.records(). An exact id match ranks first, then id/name prefix matches, then
    // the rest in the requested sort order. Records without a value for the sort key go last.
    std::vector<std::uint32_t> run(const ItemQuery& q) const;

private:
    const ItemDatabase& db_;
    std::vector<std::string> haystack_;  // folded: names (en, pl), internal name, id, kind, type, origin
    std::vector<std::string> sort_en_, sort_pl_;
    std::vector<std::string> id_folded_, internal_folded_;
};

}  // namespace kt::items
