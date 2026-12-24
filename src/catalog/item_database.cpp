#include "catalog/item_database.hpp"

#include <charconv>
#include <cmath>

namespace kt::items {
namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

bool ends_with(std::string_view s, std::string_view suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Strict, locale-independent number parse; the whole string must be a finite number.
std::optional<double> to_number(const std::string& s) {
    if (s.empty()) return std::nullopt;
    double v = 0;
    const char* first = s.data();
    if (*first == '+') ++first;
    const auto r = std::from_chars(first, s.data() + s.size(), v);
    if (r.ec != std::errc() || r.ptr != s.data() + s.size() || !std::isfinite(v)) return std::nullopt;
    return v;
}

// The record kinds of Libs/Tables/item/item*.xml (KCD2 1.5.6, ItemClasses version 8).
constexpr std::string_view kKinds[] = {
    "MeleeWeapon", "MissileWeapon", "Ammo", "Armor", "Helmet", "Hood", "Food", "Herb", "CraftingMaterial",
    "AlchemyBase", "Ointment", "Poison", "Document", "MiscItem", "Money", "DiceBadge", "Die", "Key", "KeyRing",
    "QuickSlotContainer", "PickableItem", "NPCTool", "ItemAlias"};

std::string resolve(const ItemTypeTables& t, const ItemRecord& r, const char* attr, const std::string& table) {
    const std::string* v = r.attr(attr);
    if (!v || v->empty()) return {};
    if (const std::string* name = t.lookup(table, *v)) return *name;
    const std::string file = table.substr(0, table.find(':')) + ".xml";
    return std::string(attr[0] == 'C' ? "class " : "type ") + *v + " (not in " + file + ")";
}

void classify(ItemRecord& r, const ItemTypeTables& t) {
    const std::string& k = r.kind;
    const std::string* sound = r.attr("UiSound");
    const std::string snd = sound ? *sound : std::string();
    if (k == "MeleeWeapon") {
        r.type_label = resolve(t, r, "Class", "weapon_class:MeleeWeaponClass");
        r.category = (r.type_label == "shield" || r.type_label == "shield_broken") ? ItemCategory::Shield
                                                                                 : ItemCategory::MeleeWeapon;
    } else if (k == "MissileWeapon") {
        r.category = ItemCategory::RangedWeapon;
        r.type_label = resolve(t, r, "Class", "weapon_class:MissileWeaponClass");
    } else if (k == "Ammo") {
        r.category = ItemCategory::Ammo;
        r.type_label = resolve(t, r, "Type", "ammo_class");
    } else if (k == "Armor" || k == "Helmet" || k == "Hood") {
        static const std::string kArmorPrefix = "ui_inv_item_armor_";
        if (r.source_file == "item__horse.xml" || snd == "ui_inv_item_horseshoe") {
            r.category = ItemCategory::HorseGear;
        } else if (k == "Hood" || snd == "ui_inv_item_clothes" || snd == "ui_inv_item_cap") {
            r.category = ItemCategory::Clothing;
        } else if (snd == "ui_inv_item_jewel" || snd == "ui_inv_item_spurs") {
            r.category = ItemCategory::Jewelry;
        } else if (k == "Helmet" || snd.rfind(kArmorPrefix, 0) == 0) {
            r.category = ItemCategory::Armor;
        } else {
            r.category = ItemCategory::UnclassifiedWearable;
        }
        if (snd.rfind(kArmorPrefix, 0) == 0) r.type_label = snd.substr(kArmorPrefix.size());
        else if (snd.rfind("ui_inv_item_", 0) == 0) r.type_label = snd.substr(12);
    } else if (k == "Food") {
        r.type_label = resolve(t, r, "Type", "food_type");
        r.category = r.type_label == "potion" ? ItemCategory::Potion : ItemCategory::Food;
    } else if (k == "AlchemyBase") {
        r.category = ItemCategory::Potion;
        r.type_label = "alchemy base";
    } else if (k == "Poison") {
        r.category = ItemCategory::Potion;
        r.type_label = "poison";
    } else if (k == "Ointment") {
        r.category = ItemCategory::Consumable;
        r.type_label = resolve(t, r, "Type", "ointment_item_type");
    } else if (k == "Herb") {
        r.category = ItemCategory::Herb;
    } else if (k == "CraftingMaterial") {
        r.category = ItemCategory::CraftingMaterial;
        r.type_label = resolve(t, r, "Type", "crafting_material_type");
    } else if (k == "Document") {
        r.category = ItemCategory::Document;
        r.type_label = resolve(t, r, "Type", "document_class");
    } else if (k == "MiscItem") {
        r.category = ItemCategory::Misc;
        r.type_label = resolve(t, r, "Type", "misc_type");
    } else if (k == "Money") {
        r.category = ItemCategory::Money;
    } else if (k == "DiceBadge" || k == "Die") {
        r.category = ItemCategory::Dice;
        if (k == "DiceBadge") r.type_label = resolve(t, r, "Type", "dice_badge_type");
        else r.type_label = "die";
    } else if (k == "Key" || k == "KeyRing") {
        r.category = ItemCategory::Key;
        r.type_label = k == "KeyRing" ? "key ring" : "key";
    } else if (k == "QuickSlotContainer") {
        r.category = ItemCategory::Container;
    } else if (k == "PickableItem") {
        r.category = ItemCategory::Pickable;
    } else if (k == "NPCTool") {
        r.category = ItemCategory::NpcTool;
        r.type_label = resolve(t, r, "Type", "npc_tool_type");
    } else if (k == "ItemAlias") {
        r.category = ItemCategory::Alias;
        if (const std::string* src = r.attr("SourceItemId")) r.type_label = "alias of " + *src;
    }
}

}  // namespace

bool is_item_kind(std::string_view tag) {
    for (auto k : kKinds)
        if (k == tag) return true;
    return false;
}

void ItemTypeTables::add_table_xml(const std::string& file_name, std::string_view text, bool override_existing) {
    std::string stem = lower(file_name);
    if (ends_with(stem, ".xml")) stem.resize(stem.size() - 4);
    if (const auto patch = stem.find("__"); patch != std::string::npos && patch > 0) stem.resize(patch);
    xml_for_each_element(text, [&](const XmlElement& e) {
        const std::string* id = nullptr;
        const std::string* name = nullptr;
        for (const auto& a : e.attributes) {
            const std::string n = lower(a.name);
            if (!id && (n == "id" || (ends_with(n, "_id") && n.find("category") == std::string::npos))) id = &a.value;
            if (!name && (n == "name" || (ends_with(n, "_name") && n[0] != '_'))) name = &a.value;
        }
        if (!id || !name) return;
        auto put = [&](std::unordered_map<std::string, std::string>& m) {
            if (override_existing) m[*id] = *name;  // later (mod) patch wins
            else m.emplace(*id, *name);             // within the base game the first wins
        };
        put(tables_[stem]);
        put(tables_[stem + ":" + e.tag]);  // disambiguated by element kind
    });
}

const std::string* ItemTypeTables::lookup(const std::string& table, const std::string& id) const {
    auto t = tables_.find(table);
    if (t == tables_.end()) return nullptr;
    auto it = t->second.find(id);
    return it == t->second.end() ? nullptr : &it->second;
}

const ItemRecord* ItemDatabase::find(const std::string& id) const {
    auto it = by_id_.find(id);
    return it == by_id_.end() ? nullptr : &records_[it->second];
}

std::size_t ItemDatabase::count(ItemCategory c) const {
    std::size_t n = 0;
    for (const auto& r : records_) n += r.category == c;
    return n;
}

ItemDatabase build_item_database(const std::vector<ItemSourceFile>& files, const ItemTypeTables& tables,
                                 const LocalizationTable* en, const LocalizationTable* pl) {
    ItemDatabase db;
    ItemLoadStats& s = db.stats_;
    for (const ItemSourceFile& file : files) {
        ++s.files_read;
        const std::string lname = lower(file.name);
        const bool dev = lname == "item__test.xml" || lname == "item__autotests.xml";
        xml_for_each_element(file.text, [&](const XmlElement& e) {
            if (e.tag == "ItemClasses" || e.tag == "database") return;
            if (!is_item_kind(e.tag)) {
                if (e.attr("Id")) {
                    ++s.elements_seen;
                    ++s.skipped_unknown_kind;
                } else {
                    ++s.nested_elements;
                }
                return;
            }
            ++s.elements_seen;
            const std::string* id = e.attr("Id");
            if (!id || id->empty()) {
                ++s.skipped_without_id;
                return;
            }
            const auto existing = db.by_id_.find(*id);
            if (existing != db.by_id_.end() && !file.is_mod) {
                ++s.duplicate_ids;
                return;
            }
            ItemRecord r;
            r.id = *id;
            r.kind = e.tag;
            r.source_file = file.name;
            r.origin = file.origin;
            r.from_mod = file.is_mod;
            r.source_path = !file.archive_path.empty() ? file.archive_path
                                                       : file.origin + "/Libs/Tables/item/" + file.name;
            r.attributes = e.attributes;
            r.dev = dev;
            if (const std::string* n = e.attr("Name"); n && !n->empty()) r.internal_name = *n;
            else r.issues.push_back("no Name attribute");
            if (const std::string* v = e.attr("UIName")) r.ui_key = *v;
            if (const std::string* v = e.attr("UIInfo")) r.info_key = *v;
            auto num = [&](const char* key, std::optional<double>& dst) {
                const std::string* v = e.attr(key);
                if (!v) return;
                dst = to_number(*v);
                if (!dst) r.issues.push_back(std::string(key) + " is not a number: \"" + *v + "\"");
            };
            num("Price", r.price);
            num("Weight", r.weight);
            std::optional<double> q;
            num("MaxQuality", q);
            if (q) {
                if (*q >= 0 && *q <= 1000 && std::floor(*q) == *q) r.max_quality = static_cast<int>(*q);
                else r.issues.push_back("MaxQuality out of range: " + *e.attr("MaxQuality"));
            }
            if (const std::string* v = e.attr("IsQuestItem")) r.quest = lower(*v) == "true";
            // KCD2 1.5.6's own Tables.pak has a few UIName values with a trailing newline; their
            // trimmed keys are not in the localization either (checked on the real data), so lookups
            // stay exact - trim() only keeps the issue text on one line.
            auto trim = [](const std::string& s) {
                std::size_t b = 0, e = s.size();
                while (b < e && (s[b] == ' ' || s[b] == '\n' || s[b] == '\r' || s[b] == '\t')) ++b;
                while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\n' || s[e - 1] == '\r' || s[e - 1] == '\t')) --e;
                return s.substr(b, e - b);
            };
            auto loc = [](const LocalizationTable* t, const std::string& key) -> std::string {
                if (!t || key.empty()) return {};
                auto it = t->find(key);
                return it == t->end() ? std::string() : it->second;
            };
            r.name_en = loc(en, r.ui_key);
            r.name_pl = loc(pl, r.ui_key);
            r.desc_en = loc(en, r.info_key);
            r.desc_pl = loc(pl, r.info_key);
            if (!r.ui_key.empty() && (en || pl) && r.name_en.empty() && r.name_pl.empty())
                r.issues.push_back("UIName \"" + trim(r.ui_key) + "\" has no localization entry");
            classify(r, tables);
            s.mod_records += file.is_mod;
            if (existing != db.by_id_.end()) {  // a mod overrides an earlier definition
                ItemRecord& old = db.records_[existing->second];
                r.overrides = std::move(old.overrides);
                r.overrides.push_back(old.origin);
                ++s.mod_overrides;
                s.localized_en -= !old.name_en.empty();
                s.localized_pl -= !old.name_pl.empty();
                s.records_with_issues -= !old.issues.empty();
                s.localized_en += !r.name_en.empty();
                s.localized_pl += !r.name_pl.empty();
                s.records_with_issues += !r.issues.empty();
                old = std::move(r);
                return;
            }
            s.localized_en += !r.name_en.empty();
            s.localized_pl += !r.name_pl.empty();
            s.records_with_issues += !r.issues.empty();
            db.by_id_.emplace(r.id, db.records_.size());
            db.records_.push_back(std::move(r));
        });
    }
    return db;
}

}  // namespace kt::items
