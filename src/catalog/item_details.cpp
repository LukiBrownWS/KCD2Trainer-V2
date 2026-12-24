#include "catalog/item_details.hpp"

#include <charconv>
#include <cmath>
#include <utility>

namespace kt::items {
namespace {

constexpr const char* kNoData = "(not in the item data)";

bool is_number(const std::string& s) {
    if (s.empty()) return false;
    double v = 0;
    const char* first = s.data() + (s[0] == '+' ? 1 : 0);
    const auto r = std::from_chars(first, s.data() + s.size(), v);
    return r.ec == std::errc() && r.ptr == s.data() + s.size() && std::isfinite(v);
}

struct Field {
    const char* attr;
    const char* label;
    bool numeric;
};

// Attribute names as they appear in KCD2 1.5.6's item tables (see the Stage 3 audit in WORKLOG.md).
const Field kWeapon[] = {{"Attack", "Attack", true},          {"AttackModStab", "Attack mod (stab)", true},
                         {"AttackModSlash", "Attack mod (slash)", true}, {"AttackModSmash", "Attack mod (smash)", true},
                         {"Defense", "Defence", true},        {"Power", "Power", true},
                         {"StrReq", "Strength required", true}, {"AgiReq", "Agility required", true},
                         {"MaxStatus", "Durability (MaxStatus)", true}, {"Charisma", "Charisma", true}};
const Field kAmmo[] = {{"AttackStab", "Attack (stab)", true}, {"AttackSlash", "Attack (slash)", true},
                       {"AttackSmash", "Attack (smash)", true}, {"PowerMod", "Power modifier", true}};
const Field kWearable[] = {{"DefenseStab", "Defence (stab)", true}, {"DefenseSlash", "Defence (slash)", true},
                           {"DefenseSmash", "Defence (smash)", true}, {"StrReq", "Strength required", true},
                           {"Noise", "Noise", true},           {"Visibility", "Visibility", true},
                           {"Conspicuousness", "Conspicuousness", true}, {"Charisma", "Charisma", true},
                           {"MaxStatus", "Durability (MaxStatus)", true}, {"Clothing", "Clothing model", false}};
const Field kFood[] = {{"HealthBenefit", "Health benefit", true},     {"NutritionBenefit", "Nutrition benefit", true},
                       {"RefreshBenefit", "Refresh benefit", true},   {"AlcoholContent", "Alcohol content", true},
                       {"DecayTime", "Decay time", true},             {"BuffDefinitionId", "Buff id", false}};
const Field kHerb[] = {{"LatinName", "Latin name", false}, {"Poisonous", "Poisonous", false}, {"DecayTime", "Decay time", true}};
const Field kPoison[] = {{"WeaponChargeCount", "Weapon charges", true}, {"AmmoApplyCount", "Ammo applications", true},
                         {"BuffDefinitionId", "Buff id", false}};

void add(std::vector<DetailRow>& rows, const std::string& label, const std::string& value, bool known = true) {
    rows.push_back({label, value, known});
}

void add_fields(std::vector<DetailRow>& rows, const ItemRecord& r, const Field* begin, const Field* end) {
    for (const Field* f = begin; f != end; ++f) {
        const std::string* v = r.attr(f->attr);
        if (!v) continue;  // kind-specific fields are listed only when the record has them
        if (f->numeric && !is_number(*v)) add(rows, f->label, "\"" + *v + "\" (not a number)", false);
        else add(rows, f->label, *v);
    }
}

std::string num(double v) {
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof(buf), v);
    return res.ec == std::errc() ? std::string(buf, res.ptr) : "?";
}

void add_optional(std::vector<DetailRow>& rows, const ItemRecord& r, const char* attr, const char* label,
                  const std::optional<double>& parsed) {
    if (parsed) return add(rows, label, num(*parsed));
    if (const std::string* raw = r.attr(attr)) return add(rows, label, "\"" + *raw + "\" (not a number)", false);
    add(rows, label, kNoData, false);
}

// The rows are built in English; the Polish UI gets its own labels and notes.
void translate(std::vector<DetailRow>& rows) {
    static const std::pair<const char*, const char*> kLabels[] = {
        {"Name", "Nazwa"}, {"Internal name", "Nazwa wewnętrzna"}, {"ID", "Item ID"}, {"Category", "Kategoria"},
        {"Record kind", "Rodzaj rekordu"}, {"Type", "Typ"}, {"Source", "Źródło"}, {"Overrides", "Zastępuje"},
        {"Note", "Uwaga"}, {"Quest item", "Przedmiot z zadania"}, {"Price", "Cena"}, {"Weight", "Waga"},
        {"Max quality", "Najwyższa jakość"}, {"Description", "Opis"}, {"Data issue", "Problem z danymi"},
        {"Attack", "Atak"}, {"Attack mod (stab)", "Modyfikator ataku (kłute)"}, {"Attack mod (slash)", "Modyfikator ataku (cięte)"},
        {"Attack mod (smash)", "Modyfikator ataku (obuchowe)"}, {"Defence", "Obrona"}, {"Power", "Moc"},
        {"Strength required", "Wymagana siła"}, {"Agility required", "Wymagana zwinność"},
        {"Durability (MaxStatus)", "Wytrzymałość (MaxStatus)"}, {"Charisma", "Charyzma"}, {"Attack (stab)", "Atak (kłute)"},
        {"Attack (slash)", "Atak (cięte)"}, {"Attack (smash)", "Atak (obuchowe)"}, {"Power modifier", "Modyfikator mocy"},
        {"Defence (stab)", "Obrona (kłute)"}, {"Defence (slash)", "Obrona (cięte)"}, {"Defence (smash)", "Obrona (obuchowe)"},
        {"Noise", "Hałas"}, {"Visibility", "Widoczność"}, {"Conspicuousness", "Rzucanie się w oczy"},
        {"Clothing model", "Model ubioru"}, {"Health benefit", "Zdrowie"}, {"Nutrition benefit", "Najedzenie"},
        {"Refresh benefit", "Energia"}, {"Alcohol content", "Zawartość alkoholu"}, {"Decay time", "Czas psucia się"},
        {"Buff id", "Efekt (buff)"}, {"Latin name", "Nazwa łacińska"}, {"Poisonous", "Trujące"},
        {"Weapon charges", "Użycia na broni"}, {"Ammo applications", "Użycia na amunicji"}};
    static const std::pair<const char*, const char*> kNotes[] = {
        {"(not in the item data)", "(brak w danych gry)"}, {"(not in the localization data)", "(brak w tłumaczeniach)"},
        {"(EN - no PL entry)", "(EN – brak polskiej nazwy)"}, {"(no localized name)", "(brak nazwy w tłumaczeniach)"},
        {"(not a number)", "(to nie jest liczba)"}, {"(unreadable)", "(nieczytelne)"},
        {" groschen", " gr"}, {"the definition from ", "definicję z: "}, {"developer/test table - not normally obtainable", "tabela testowa twórców – normalnie niedostępny"}};
    for (DetailRow& r : rows) {
        if (r.label == "Quest item") r.value = "tak";
        for (const auto& [en, pl] : kLabels)
            if (r.label == en) {
                r.label = pl;
                break;
            }
        for (const auto& [en, pl] : kNotes)
            if (const auto at = r.value.find(en); at != std::string::npos) r.value.replace(at, std::string(en).size(), pl);
    }
}

}  // namespace

std::string price_text(double table_price) { return num(std::round(table_price * 10) / 100); }

std::vector<DetailRow> build_item_details(const ItemRecord& r, Language lang) {
    std::vector<DetailRow> rows;
    const std::string& wanted = lang == Language::Polish ? r.name_pl : r.name_en;
    const std::string& other = lang == Language::Polish ? r.name_en : r.name_pl;
    const char* fallback_note = lang == Language::Polish ? " (EN - no PL entry)" : " (PL - no EN entry)";
    if (!wanted.empty()) add(rows, "Name", wanted);
    else if (!other.empty()) add(rows, "Name", other + fallback_note);
    else add(rows, "Name", (r.internal_name.empty() ? r.id : r.internal_name) + " (no localized name)", false);
    add(rows, "Internal name", r.internal_name.empty() ? kNoData : r.internal_name, !r.internal_name.empty());
    add(rows, "ID", r.id);
    add(rows, "Category", to_string(r.category));
    add(rows, "Record kind", r.kind);
    if (!r.type_label.empty()) add(rows, "Type", r.type_label);
    add(rows, "Source", r.source_path);
    for (const auto& o : r.overrides) add(rows, "Overrides", "the definition from " + o);
    if (r.dev) add(rows, "Note", "developer/test table - not normally obtainable");
    if (r.quest) add(rows, "Quest item", "yes");
    if (r.price) add(rows, "Price", price_text(*r.price) + " groschen");
    else add_optional(rows, r, "Price", "Price", r.price);
    add_optional(rows, r, "Weight", "Weight", r.weight);
    if (r.max_quality) add(rows, "Max quality", std::to_string(*r.max_quality));
    else if (const std::string* raw = r.attr("MaxQuality")) add(rows, "Max quality", "\"" + *raw + "\" (unreadable)", false);
    else add(rows, "Max quality", kNoData, false);

    switch (r.category) {
        case ItemCategory::MeleeWeapon:
        case ItemCategory::Shield:
        case ItemCategory::RangedWeapon: add_fields(rows, r, std::begin(kWeapon), std::end(kWeapon)); break;
        case ItemCategory::Ammo: add_fields(rows, r, std::begin(kAmmo), std::end(kAmmo)); break;
        case ItemCategory::Armor:
        case ItemCategory::Clothing:
        case ItemCategory::Jewelry:
        case ItemCategory::HorseGear:
        case ItemCategory::UnclassifiedWearable: add_fields(rows, r, std::begin(kWearable), std::end(kWearable)); break;
        case ItemCategory::Food: add_fields(rows, r, std::begin(kFood), std::end(kFood)); break;
        case ItemCategory::Potion:
            add_fields(rows, r, std::begin(kFood), std::end(kFood));
            add_fields(rows, r, std::begin(kPoison), std::end(kPoison));
            break;
        case ItemCategory::Herb: add_fields(rows, r, std::begin(kHerb), std::end(kHerb)); break;
        default: break;
    }
    const std::string& desc_wanted = lang == Language::Polish ? r.desc_pl : r.desc_en;
    const std::string& desc_other = lang == Language::Polish ? r.desc_en : r.desc_pl;
    if (!desc_wanted.empty()) add(rows, "Description", desc_wanted);
    else if (!desc_other.empty()) add(rows, "Description", desc_other + fallback_note);
    else add(rows, "Description", "(not in the localization data)", false);
    for (const auto& issue : r.issues) add(rows, "Data issue", issue, false);
    if (lang == Language::Polish) {
        for (DetailRow& row : rows)
            if (row.label == "Category") row.value = label_pl(r.category);
        translate(rows);
    }
    return rows;
}

}  // namespace kt::items
