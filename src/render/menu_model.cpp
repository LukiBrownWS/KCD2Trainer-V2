#include "render/menu_model.hpp"

#include <string_view>

#include "config/options.hpp"

namespace kt::render {

const std::vector<Page>& pages() {
    static const std::vector<Page> k = [] {
        const auto options = [](std::initializer_list<const char*> prefixes) {
            std::vector<std::string> out;
            for (const OptionDef& d : option_defs())
                for (const char* p : prefixes)
                    if (std::string_view(d.id).substr(0, std::string_view(p).size()) == p) out.push_back(d.id);
            return out;
        };
        const auto toggles = [](std::initializer_list<PlayerToggle> list) {
            std::vector<std::string> out;
            for (const PlayerToggle t : list) out.push_back(player_toggle_id(t));
            return out;
        };
        const auto with = [](std::vector<std::string> a, std::initializer_list<ActionKind> list, std::vector<std::string> b = {}) {
            for (const ActionKind k : list) a.push_back(action_id(k));
            a.insert(a.end(), b.begin(), b.end());
            return a;
        };
        using T = PlayerToggle;
        using A = ActionKind;
        return std::vector<Page>{
            {"favourites", "", "Ulubione", "Prawy przycisk myszy na funkcji dodaje ją tutaj", {}, true},
            {"esp", "WIZUALNE", "ESP", "Postacie, zwierzęta, łupy i celownik na ekranie", options({"esp.", "cross.", "loot."}), true},
            {"visuals", "WIZUALNE", "Ekran", "Pole widzenia, interfejs gry i czysta postać",
             toggles({T::Fov, T::HideHud, T::HideCompass, T::HideStats, T::HideCursorDot, T::AlwaysClean}), true},
            {"sword", "WALKA", "Walka mieczem", "Wytrzymałość w walce i umiejętności bojowe",
             with(toggles({T::CombatStamina, T::ExhaustEnemies}), {A::MaxWeaponSkills}), true},
            {"ranged", "WALKA", "Broń dystansowa", "Celność, amunicja i strzelectwo",
             with(toggles({T::SteadyAim, T::InfiniteAmmo}), {A::MaxMarksmanship}), true},
            {"damage", "WALKA", "Obrażenia", "Zadawane, otrzymywane i cel na muszce",
             with(toggles({T::IgnoreHits, T::DamageTaken, T::NoFallDamage, T::DamageDealt, T::OneHitKills}),
                  {A::KillTarget, A::HealTarget}), true},
            {"survival", "GRACZ", "Przetrwanie", "Zdrowie, potrzeby, dolegliwości i zioła",
             with(toggles({T::GodMode, T::InfiniteStamina, T::NoExhaustion, T::NoHunger, T::NoAlcoholism, T::NeedsRate, T::ImmuneAilments}),
                  {A::Heal, A::RestoreNeeds, A::Wash, A::RepairAll, A::StopBleeding, A::HealInjuries, A::CurePoison, A::SoberUp,
                   A::CureAlcoholism, A::RemoveOvereating, A::CurePlague, A::CureAll},
                  options({"herbs."})), true},
            {"progress", "GRACZ", "Postęp", "Atrybuty, umiejętności i doświadczenie", toggles({T::SkillXp, T::AbilitiesUnlocked}), true},
            {"items", "GRACZ", "Przedmioty", "Katalog przedmiotów i dodawanie do ekwipunku", {}, false},
            {"crafting", "ŚWIAT", "Rzemiosło", "Kowalstwo i ostrzenie", toggles({T::EasySmithing, T::SafeSharpening, T::SharpeningSpeed}), true},
            {"world", "ŚWIAT", "Świat", "Teleportacja, czas, pogoda i mapa",
             with(toggles({T::FastTravel}), {A::TeleportMarker, A::RevealMap, A::SaveGame}), false},
            {"settings", "SYSTEM", "Ustawienia", "Klawisze, wygląd i profil", options({"ui."}), true},
            {"status", "SYSTEM", "Status", "Stan trainera i lista funkcji", {}, false},
        };
    }();
    return k;
}

const Page& find_page(const std::string& id) {
    for (const Page& p : pages())
        if (id == p.id) return p;
    return pages()[1];
}

namespace {
PageAvailability ok() { return {true, {}}; }
PageAvailability no(std::string why, const char* fallback) { return {false, why.empty() ? fallback : std::move(why)}; }
}  // namespace

PageAvailability page_availability(const std::string& id, const MenuInputs& in) {
    // Pages that need nothing from the game: they always open.
    if (id == "favourites" || id == "settings" || id == "status") return ok();
    if (id == "esp") {
        if (in.multiplayer)
            return no("w sesji KCD:MP ESP jest wyłączone – trener nie daje przewagi nad innymi graczami", "");
        if (!in.esp_provider) return no("brak dostawcy danych o świecie gry", "");
        if (!in.esp_reason.empty()) return no(in.esp_reason, "");
        return ok();
    }
    if (id == "items") {
        if (!in.items) return no("uruchamianie", "");
        if (in.catalog.state == items::RepoState::Failed)
            return no(in.catalog.message, "katalog przedmiotów nie wczytał się z plików gry");
        return ok();
    }
    // The player and world pages: the game actions service (the game's own client Lua channel, which the
    // KCD:MP client blocks).
    if (!in.actions) return no("uruchamianie", "");
    if (!in.actions->available) return no(in.actions->reason, "gra nie odpowiada");
    return ok();
}

bool option_needs_esp(const std::string& option_id) {
    for (const char* prefix : {"esp.", "loot.", "herbs.", "herb.hide."})
        if (option_id.rfind(prefix, 0) == 0) return true;
    return false;
}

}  // namespace kt::render
