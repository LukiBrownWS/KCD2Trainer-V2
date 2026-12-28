#include "config/options.hpp"

#include <algorithm>
#include <cmath>

namespace kt {

const std::vector<OptionDef>& option_defs() {
    using K = OptionKind;
    static const std::vector<OptionDef> k = {
        {"esp.enabled", "Włączony", "", K::Switch, 0},
        {"esp.max_distance", "Maksymalna odległość", "", K::Number, 150, 10, 500, "%.0f m"},
        {"esp.hidden", "Pokazuj ukryte obiekty", "Także te, których gra teraz nie rysuje", K::Switch, 0},
        {"esp.relations", "Wrogów pokazuj osobnym kolorem", "Postacie, które z Tobą walczą", K::Switch, 1},
        {"esp.enemy.colour", "Kolor wrogów", "", K::Colour, 0xFF3B30},
        {"esp.wall_check", "Sprawdzaj ściany", "Postać za ścianą lub terenem jest przygaszona", K::Switch, 0},
        {"esp.box", "Ramka", "", K::Switch, 1},
        {"esp.name", "Nazwa", "", K::Switch, 1},
        {"esp.distance", "Odległość", "", K::Switch, 1},
        {"esp.snapline", "Linia do celu", "", K::Switch, 0},
        {"esp.people", "Ludzie", "", K::Switch, 1},
        {"esp.people.colour", "Ludzie", "", K::Colour, 0xF2F2F2},
        {"esp.predators", "Wilki, dzikie psy, dziki", "", K::Switch, 1},
        {"esp.predators.colour", "Wilki, dzikie psy, dziki", "", K::Colour, 0xF27321},
        {"esp.animals", "Pozostałe zwierzęta", "", K::Switch, 0},
        {"esp.animals.colour", "Pozostałe zwierzęta", "", K::Colour, 0x8BC34A},
        {"esp.horses", "Konie", "", K::Switch, 0},
        {"esp.horses.colour", "Konie", "", K::Colour, 0x5AC8FA},
        {"cross.enabled", "Włączony", "", K::Switch, 0},
        {"cross.style", "Styl", "", K::Choice, 0, 0, 2, "Krzyżyk|Kropka|Okrąg"},
        {"cross.size", "Rozmiar", "", K::Number, 8, 2, 40, "%.0f px"},
        {"cross.thickness", "Grubość", "", K::Number, 2, 1, 8, "%.0f px"},
        {"cross.offset_x", "Przesunięcie w poziomie", "Względem środka ekranu", K::Number, 0, -400, 400, "%.0f px"},
        {"cross.offset_y", "Przesunięcie w pionie", "Względem środka ekranu", K::Number, 0, -400, 400, "%.0f px"},
        {"cross.colour", "Kolor", "", K::Colour, 0xF27321},
        {"loot.enabled", "Włączone", "", K::Switch, 0},
        {"loot.range", "Zasięg", "", K::Number, 60, 5, 140, "%.0f m"},
        {"loot.chests", "Skrzynie, szafy, wozy", "", K::Switch, 1},
        {"loot.chests.colour", "Skrzynie, szafy, wozy", "", K::Colour, 0xFFD60A},
        {"loot.bodies", "Ciała", "", K::Switch, 1},
        {"loot.bodies.colour", "Ciała", "", K::Colour, 0xB0A090},
        {"loot.items", "Przedmioty na ziemi", "", K::Switch, 1},
        {"loot.items.colour", "Przedmioty na ziemi", "", K::Colour, 0xFFFFFF},
        {"loot.herbs", "Zioła", "", K::Switch, 0},
        {"loot.herbs.colour", "Zioła", "", K::Colour, 0x4CD964},
        {"loot.locks", "Zamknięte na zamek", "Skrzynie i drzwi, które można otworzyć wytrychem", K::Switch, 0},
        {"loot.locks.colour", "Zamknięte na zamek", "", K::Colour, 0xFF9F0A},
        {"loot.doors", "Drzwi", "", K::Switch, 0},
        {"loot.doors.colour", "Drzwi", "", K::Colour, 0x9A8C7C},
        {"loot.names", "Nazwy", "", K::Switch, 1},
        {"loot.distance", "Odległość", "", K::Switch, 1},
        {"loot.hidden", "Pokazuj ukryte", "", K::Switch, 0},
        {"loot.legal_only", "Tylko legalne", "Bez rzeczy, których zabranie jest kradzieżą", K::Switch, 0},
        {"loot.pickable_only", "Tylko to, co da się podnieść", "", K::Switch, 1},
        {"loot.mark_stealing", "Oznaczaj kradzież", "Dopisek „kradzież” na czerwono", K::Switch, 1},
        {"loot.hide_searched", "Ukryj przeszukane", "Skrzynie otwarte przy włączonym podglądzie", K::Switch, 0},
        {"loot.hide_empty", "Ukryj puste", "", K::Switch, 1},
        {"herbs.enabled", "Pokazuj zioła z daleka", "Działa także bez ESP łupów", K::Switch, 0},
        {"herbs.range", "Zasięg", "", K::Number, 144, 10, 300, "%.0f m"},
        {"ui.menu_key", "Menu", "", K::Key, 0x2D},
        {"ui.panic_key", "Wyładowanie", "Wyłącza funkcje i zdejmuje wszystkie hooki", K::Key, 0x2E},
        {"ui.quickbar", "Szybki pasek", "Przytrzymaj klawisz przy zamkniętym menu: 1–0 przełączają ulubione", K::Switch, 0},
        {"ui.quickbar_key", "Klawisz paska", "", K::Key, 0x02},
        {"ui.theme", "Motyw", "", K::Choice, 0, 0, 1, "Ciemny|Jasny"},
        {"ui.scale", "Skala interfejsu", "", K::Number, 1, 0.7, 2, "%.2fx"},
    };
    return k;
}

const OptionDef* find_option(std::string_view id) {
    for (const auto& d : option_defs())
        if (id == d.id) return &d;
    return nullptr;
}

bool can_open_menu(int vk) {
    const bool modifier = (vk >= 0x10 && vk <= 0x12) || (vk >= 0xA0 && vk <= 0xA5) || vk == 0x5B || vk == 0x5C;
    return vk >= 0x08 && vk < 255 && !modifier && vk != 0x79 && vk != 0x1B && vk != 0x2C;
}

OptionProfile default_profile() {
    OptionProfile p;
    p.keys = {{"cross.enabled", 0x4A}, {"loot.enabled", 0x76}};  // J, F7
    return p;
}

double LiveOptions::get(const std::string& id) const {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (const auto it = profile_.values.find(id); it != profile_.values.end()) return it->second;
    }
    const OptionDef* d = find_option(id);
    return d ? d->preset : 0;
}

void LiveOptions::set(const std::string& id, double value) {
    if (!std::isfinite(value)) return;
    if (id == "ui.menu_key" && !can_open_menu(static_cast<int>(std::min(std::max(value, 0.0), 255.0)))) return;
    const OptionDef* d = find_option(id);
    if (d) {
        const double lo = d->kind == OptionKind::Number || d->kind == OptionKind::Choice ? d->lo : 0;
        const double hi = d->kind == OptionKind::Switch   ? 1
                          : d->kind == OptionKind::Colour ? 0xFFFFFF
                          : d->kind == OptionKind::Key    ? 254
                                                          : d->hi;
        value = std::min(std::max(value, lo), hi);
        if (d->kind != OptionKind::Number) value = std::floor(value);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (value == (d ? d->preset : 0)) profile_.values.erase(id);
    else profile_.values[id] = value;
}

void LiveOptions::reset(const std::vector<std::string>& ids) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& id : ids) profile_.values.erase(id);
}

int LiveOptions::key(const std::string& id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = profile_.keys.find(id);
    return it == profile_.keys.end() ? 0 : it->second;
}

void LiveOptions::set_key(const std::string& id, int vk) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::erase_if(profile_.keys, [&](const auto& k) { return k.second == vk || k.first == id; });
    if (vk > 0 && vk < 255) profile_.keys[id] = vk;
}

void LiveOptions::clear_keys() {
    std::lock_guard<std::mutex> lock(mutex_);
    profile_.keys.clear();
}

std::vector<std::string> LiveOptions::bound_to(int vk) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> out;
    for (const auto& [id, k] : profile_.keys)
        if (k == vk) out.push_back(id);
    return out;
}

bool LiveOptions::favourite(const std::string& id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return profile_.favourites.count(id) != 0;
}

void LiveOptions::set_favourite(const std::string& id, bool on) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (on) profile_.favourites.insert(id);
    else profile_.favourites.erase(id);
}

OptionProfile LiveOptions::profile() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return profile_;
}

void LiveOptions::load(OptionProfile p) {
    std::lock_guard<std::mutex> lock(mutex_);
    profile_ = std::move(p);
    saved_ = profile_;
}

void LiveOptions::mark_saved() {
    std::lock_guard<std::mutex> lock(mutex_);
    saved_ = profile_;
}

bool LiveOptions::changed() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !(profile_ == saved_);
}

}  // namespace kt
