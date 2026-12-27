#include "catalog/item_model.hpp"

namespace kt::items {

ItemFamily family_of(ItemCategory c) {
    switch (c) {
        case ItemCategory::MeleeWeapon:
        case ItemCategory::Shield:
        case ItemCategory::RangedWeapon:
        case ItemCategory::Ammo: return ItemFamily::Weapons;
        case ItemCategory::Armor:
        case ItemCategory::HorseGear:
        case ItemCategory::UnclassifiedWearable: return ItemFamily::Armor;
        case ItemCategory::Clothing:
        case ItemCategory::Jewelry: return ItemFamily::Clothing;
        case ItemCategory::Food: return ItemFamily::Food;
        case ItemCategory::Potion: return ItemFamily::Potions;
        case ItemCategory::Herb:
        case ItemCategory::CraftingMaterial: return ItemFamily::Materials;
        case ItemCategory::Consumable:
        case ItemCategory::Key:
        case ItemCategory::Dice: return ItemFamily::Usable;
        case ItemCategory::Document: return ItemFamily::Documents;
        default: return ItemFamily::Other;
    }
}

const char* to_string(ItemCategory c) {
    switch (c) {
        case ItemCategory::MeleeWeapon: return "Melee weapon";
        case ItemCategory::Shield: return "Shield";
        case ItemCategory::RangedWeapon: return "Ranged weapon";
        case ItemCategory::Ammo: return "Ammunition";
        case ItemCategory::Armor: return "Armour";
        case ItemCategory::Clothing: return "Clothing";
        case ItemCategory::Jewelry: return "Jewellery / accessory";
        case ItemCategory::HorseGear: return "Horse gear";
        case ItemCategory::UnclassifiedWearable: return "Wearable (unclassified)";
        case ItemCategory::Food: return "Food / drink";
        case ItemCategory::Potion: return "Potion / alchemy";
        case ItemCategory::Consumable: return "Kit / bandage / ointment";
        case ItemCategory::Herb: return "Herb";
        case ItemCategory::CraftingMaterial: return "Crafting material";
        case ItemCategory::Document: return "Document";
        case ItemCategory::Key: return "Key";
        case ItemCategory::Money: return "Money";
        case ItemCategory::Dice: return "Dice / badge";
        case ItemCategory::Container: return "Container";
        case ItemCategory::Misc: return "Miscellaneous";
        case ItemCategory::Pickable: return "Pickable object";
        case ItemCategory::NpcTool: return "NPC tool";
        case ItemCategory::Alias: return "Alias";
        default: return "Other";
    }
}

const char* to_string(ItemFamily f) {
    switch (f) {
        case ItemFamily::Weapons: return "Weapons";
        case ItemFamily::Armor: return "Armour";
        case ItemFamily::Clothing: return "Clothing";
        case ItemFamily::Food: return "Food";
        case ItemFamily::Potions: return "Potions";
        case ItemFamily::Materials: return "Materials";
        case ItemFamily::Usable: return "Usable";
        case ItemFamily::Documents: return "Documents";
        default: return "Other";
    }
}

const char* label_pl(ItemCategory c) {
    switch (c) {
        case ItemCategory::MeleeWeapon: return "Broń biała";
        case ItemCategory::Shield: return "Tarcza";
        case ItemCategory::RangedWeapon: return "Broń dystansowa";
        case ItemCategory::Ammo: return "Amunicja";
        case ItemCategory::Armor: return "Zbroja";
        case ItemCategory::Clothing: return "Ubranie";
        case ItemCategory::Jewelry: return "Biżuteria / dodatek";
        case ItemCategory::HorseGear: return "Rząd koński";
        case ItemCategory::UnclassifiedWearable: return "Noszone (bez klasy)";
        case ItemCategory::Food: return "Jedzenie / napój";
        case ItemCategory::Potion: return "Mikstura / alchemia";
        case ItemCategory::Consumable: return "Zestaw / bandaż / maść";
        case ItemCategory::Herb: return "Zioło";
        case ItemCategory::CraftingMaterial: return "Surowiec";
        case ItemCategory::Document: return "Dokument";
        case ItemCategory::Key: return "Klucz";
        case ItemCategory::Money: return "Pieniądze";
        case ItemCategory::Dice: return "Kości / odznaka";
        case ItemCategory::Container: return "Pojemnik";
        case ItemCategory::Misc: return "Różne";
        case ItemCategory::Pickable: return "Przedmiot do podniesienia";
        case ItemCategory::NpcTool: return "Narzędzie postaci niezależnej";
        case ItemCategory::Alias: return "Alias";
        default: return "Inne";
    }
}

const char* label_pl(ItemFamily f) {
    switch (f) {
        case ItemFamily::Weapons: return "Broń";
        case ItemFamily::Armor: return "Zbroje";
        case ItemFamily::Clothing: return "Ubrania";
        case ItemFamily::Food: return "Jedzenie";
        case ItemFamily::Potions: return "Mikstury";
        case ItemFamily::Materials: return "Surowce";
        case ItemFamily::Usable: return "Przedmioty użytkowe";
        case ItemFamily::Documents: return "Dokumenty";
        default: return "Pozostałe";
    }
}

const std::string* ItemRecord::attr(std::string_view name) const {
    for (const auto& a : attributes)
        if (a.name == name) return &a.value;
    return nullptr;
}

const std::string& ItemRecord::display_name(Language lang) const {
    const std::string& first = lang == Language::Polish ? name_pl : name_en;
    const std::string& second = lang == Language::Polish ? name_en : name_pl;
    if (!first.empty()) return first;
    if (!second.empty()) return second;
    return internal_name.empty() ? id : internal_name;
}

const std::string& ItemRecord::description(Language lang) const {
    const std::string& first = lang == Language::Polish ? desc_pl : desc_en;
    return first.empty() ? (lang == Language::Polish ? desc_en : desc_pl) : first;
}

bool item_known_to_base_game(const ItemRecord& r) {
    if (!r.from_mod) return true;
    for (const auto& o : r.overrides)
        if (o == "Tables.pak") return true;
    return false;
}

}  // namespace kt::items
