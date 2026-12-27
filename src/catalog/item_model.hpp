// The item data model: one ItemRecord per item definition read from the game's own Tables.pak.
// Everything here is plain data - no file access, no game access.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "catalog/item_xml.hpp"

namespace kt::items {

enum class Language { English, Polish };

// Fine-grained category. Derived only from values present in the data (record kind, the type ids
// resolved through the game's own type tables, UiSound for wearables); when the data does not say,
// the category says so (UnclassifiedWearable / Other) instead of guessing.
enum class ItemCategory : std::uint8_t {
    MeleeWeapon, Shield, RangedWeapon, Ammo,
    Armor, Clothing, Jewelry, HorseGear, UnclassifiedWearable,
    Food, Potion, Consumable,
    Herb, CraftingMaterial,
    Document, Key, Money, Dice, Container, Misc, Pickable, NpcTool, Alias, Other,
    Count
};

// The browser's top-level filter groups.
enum class ItemFamily : std::uint8_t { Weapons, Armor, Clothing, Food, Potions, Materials, Usable, Documents, Other, Count };

ItemFamily family_of(ItemCategory c);
const char* to_string(ItemCategory c);
const char* to_string(ItemFamily f);
const char* label_pl(ItemCategory c);  // UI names
const char* label_pl(ItemFamily f);

struct ItemRecord {
    std::string id;             // GUID-like Id attribute
    std::string internal_name;  // Name attribute
    std::string kind;           // XML element name (MeleeWeapon, Armor, Food, ...)
    std::string source_file;    // e.g. item.xml, item__dlc.xml
    std::string origin;         // "Tables.pak", or "server mod <modid>" for a KCD:MP server mod
    std::string source_path;    // full path of the definition: <archive>/<path inside the archive>
    bool from_mod = false;      // defined (or last overridden) by a server mod
    std::vector<std::string> overrides;  // origins of earlier definitions of the same Id this one replaced
    std::vector<XmlAttribute> attributes;  // every attribute, in file order (the full definition)

    ItemCategory category = ItemCategory::Other;
    std::string type_label;  // resolved type/class name, or an explicit "not in <table>" note; empty if n/a

    std::string ui_key, info_key;  // UIName / UIInfo localization keys
    std::string name_en, name_pl, desc_en, desc_pl;  // empty when the localization has no entry

    std::optional<double> price, weight;
    std::optional<int> max_quality;
    bool quest = false;
    bool dev = false;  // from a developer/test table (item__test.xml, item__autotests.xml)

    std::vector<std::string> issues;  // data problems found while reading this record

    const std::string* attr(std::string_view name) const;
    // Localized name in `lang`, else the other language, else the internal name, else the id.
    const std::string& display_name(Language lang) const;
    const std::string& description(Language lang) const;
};

// Whether the base game's own Tables.pak defines this class, so the game can create it in a non-KCD:MP
// session. True for a plain base record, and for a server-mod record that only overrides an id the base
// game already has; false for a class that exists only in a server mod (the base game never created it).
bool item_known_to_base_game(const ItemRecord& r);

}  // namespace kt::items
