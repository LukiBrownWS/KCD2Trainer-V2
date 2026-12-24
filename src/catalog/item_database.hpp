// ItemDatabase: every item definition from the game's item tables, classified and localized.
// build_item_database() is pure (inputs are file texts), so it is unit tested on synthetic data;
// ItemRepository (item_repository.hpp) feeds it the real Tables.pak contents.
#pragma once
#include <cstddef>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "catalog/item_model.hpp"

namespace kt::items {

// id -> name lookups from the game's own type tables (weapon_class.xml, food_type.xml, ...).
class ItemTypeTables {
public:
    // Reads any element carrying both an id-like and a name-like attribute ("id"/"Id"/"*_id" and
    // "name"/"Name"/"*_name") into the table named after the file (lower-case, without ".xml";
    // a mod's table patch "<table>__<suffix>.xml" extends "<table>").
    // override_existing: a server mod's patch may rename an id the base table already has.
    void add_table_xml(const std::string& file_name, std::string_view text, bool override_existing = false);
    // nullptr when the table or the id is unknown.
    const std::string* lookup(const std::string& table, const std::string& id) const;
    bool has_table(const std::string& table) const { return tables_.count(table) != 0; }

private:
    std::map<std::string, std::unordered_map<std::string, std::string>> tables_;
};

struct ItemSourceFile {
    std::string name;  // file name within Libs/Tables/item, e.g. item__dlc.xml
    std::string text;
    std::string origin = "Tables.pak";  // layer label: "Tables.pak" or "server mod <modid>"
    std::string archive_path;           // "<pak file>/<entry path>"; derived from origin/name when empty
    // Mod layer (KCD2 table-patch semantics): a record whose Id already exists REPLACES the earlier
    // definition instead of being dropped as a duplicate. Within the base game the first wins.
    bool is_mod = false;
};

struct ItemLoadStats {
    std::size_t files_read = 0;
    std::size_t elements_seen = 0;    // item-kind elements, plus unknown-kind elements that carry an Id
    std::size_t nested_elements = 0;  // other elements with attributes (e.g. a Document's DocumentContent/Image/Phase)
    std::size_t skipped_without_id = 0;
    std::size_t skipped_unknown_kind = 0;
    std::size_t duplicate_ids = 0;
    std::size_t records_with_issues = 0;
    std::size_t localized_en = 0;  // records with an English display name
    std::size_t localized_pl = 0;
    std::size_t mod_records = 0;    // records read from server-mod files (including overrides)
    std::size_t mod_overrides = 0;  // of those, how many replaced an earlier definition of the same Id
};

class ItemDatabase {
public:
    const std::vector<ItemRecord>& records() const { return records_; }
    const ItemRecord* find(const std::string& id) const;
    const ItemLoadStats& stats() const { return stats_; }
    std::size_t count(ItemCategory c) const;

private:
    friend ItemDatabase build_item_database(const std::vector<ItemSourceFile>&, const ItemTypeTables&,
                                            const LocalizationTable*, const LocalizationTable*);
    std::vector<ItemRecord> records_;
    std::unordered_map<std::string, std::size_t> by_id_;
    ItemLoadStats stats_;
};

// en/pl may be null (localization pak missing): names then fall back to the internal name.
ItemDatabase build_item_database(const std::vector<ItemSourceFile>& files, const ItemTypeTables& tables,
                                 const LocalizationTable* en, const LocalizationTable* pl);

bool is_item_kind(std::string_view tag);

}  // namespace kt::items
