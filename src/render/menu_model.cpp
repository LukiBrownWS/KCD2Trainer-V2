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
             with(toggles({T::GodMode, T::InfiniteStamina, T::NoExhaustion, T::NoHunger, T::NoAlcoholism, T::NoBleeding, T::HealthRegen,
                           T::NeedsRate, T::ImmuneAilments}),
                  {A::Heal, A::RestoreNeeds, A::Wash, A::RepairAll, A::ItemsOwnStolen, A::ItemsRemoveStolen, A::StopBleeding,
                   A::HealInjuries, A::CurePoison, A::SoberUp, A::CureAlcoholism, A::RemoveOvereating, A::CurePlague, A::CureAll},
                  options({"herbs."})), true},
            {"ruch", "GRACZ", "Ruch", "Prędkość, przenikanie i super skok",
             with(toggles({T::MoveSpeed, T::Noclip}), {A::SuperJump}), true},
            {"stealth", "GRACZ", "Skradanie", "Niewidzialność, mistrz skradania i list gończy",
             with(toggles({T::StealthInvisible, T::StealthBoost}), {A::ClearWanted}), true},
            {"progress", "GRACZ", "Postęp", "Atrybuty, umiejętności i doświadczenie",
             with(toggles({T::SkillXp, T::AbilitiesUnlocked}), {A::MaxActivitySkills}), true},
            {"horse", "GRACZ", "Koń", "Wierzchowiec: leczenie, przywołanie, dosiadanie, ekwipunek i cechy",
             with({}, {A::HorseHeal, A::HorseSummon, A::HorseMount, A::HorseDismount, A::HorseInventory, A::HorseMaxStats}), true},
            {"dog", "GRACZ", "Pies", "Pies: karmienie i odwołanie bieżącego polecenia",
             with({}, {A::DogFeed, A::DogCancel}), true},
            {"items", "GRACZ", "Przedmioty", "Katalog przedmiotów i dodawanie do ekwipunku", {}, false},
            {"crafting", "ŚWIAT", "Rzemiosło", "Kowalstwo i ostrzenie", toggles({T::EasySmithing, T::SafeSharpening, T::SharpeningSpeed}), true},
            {"world", "ŚWIAT", "Świat", "Teleportacja, czas, pogoda i mapa",
             with(toggles({T::FastTravel}), {A::TeleportMarker, A::RevealMap, A::SaveGame, A::QuickSave}), false},
            {"settings", "SYSTEM", "Ustawienia", "Klawisze, wygląd i profil", options({"ui."}), true},
            {"status", "SYSTEM", "Status", "Stan trainera", {}, false},
        };
    }();
    return k;
}

const Page& find_page(const std::string& id) {
    for (const Page& p : pages())
        if (id == p.id) return p;
    return pages()[1];
}

const std::vector<MenuCard>& menu_cards() {
    static const std::vector<MenuCard> k = {
        {"sword", "Walka", {"sword.combat_stamina", "sword.exhaust_enemies"}},
        {"sword", "Umiejętności", {"max_weapon_skills"}},
        {"ranged", "Celowanie", {"ranged.steady_aim", "ranged.infinite_ammo"}},
        {"ranged", "Umiejętności", {"max_marksmanship"}},
        {"visuals", "Pole widzenia", {"visuals.fov"}},
        {"visuals", "Interfejs", {"visuals.hide_hud", "visuals.hide_compass", "visuals.hide_stats", "visuals.hide_cursor_dot"}},
        {"visuals", "Postać", {"visuals.always_clean"}},
        {"damage", "Otrzymywane", {"damage.ignore_hits", "damage.taken", "player.no_fall_damage"}},
        {"damage", "Zadawane", {"damage.multiplier", "damage.one_hit_kill"}},
        {"damage", "Cel na muszce", {"kill_target", "heal_target"}},
        {"progress", "Rozwój", {"progress.skill_xp", "progress.unlock_abilities", "max_activity_skills"}},
        {"crafting", "Kowalstwo", {"crafting.easy_smithing"}},
        {"crafting", "Ostrzenie", {"crafting.safe_sharpening", "crafting.sharpening_speed"}},
        {"esp", "ESP postaci", {"esp.enabled", "esp.max_distance", "esp.hidden", "esp.relations", "esp.enemy.colour", "esp.wall_check"}},
        {"esp", "Styl", {"esp.box", "esp.name", "esp.distance", "esp.snapline"}},
        {"esp", "Cele", {"esp.people", "esp.predators", "esp.animals", "esp.horses"}},
        {"esp", "Opis i filtry",
         {"loot.names", "loot.distance", "loot.hidden", "loot.legal_only", "loot.pickable_only", "loot.mark_stealing",
          "loot.hide_searched", "loot.hide_empty"}},
    };
    return k;
}

const std::vector<std::string>& card_ids(const char* page, const char* title) {
    static const std::vector<std::string> none;
    for (const MenuCard& card : menu_cards())
        if (std::string_view(card.page) == page && std::string_view(card.title) == title) return card.ids;
    return none;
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
