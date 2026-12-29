#include "contracts/game_actions.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace kt {
namespace {
constexpr ToggleInfo kToggles[] = {
    {"player.god_mode", "Nieśmiertelność", "Zdrowie nie spada do zera i jest stale uzupełniane"},
    {"player.inf_stamina", "Nieskończona wytrzymałość", "Wytrzymałość jest stale pełna"},
    {"player.no_hunger", "Bez głodu", "Najedzenie zostaje na 100"},
    {"player.no_exhaustion", "Bez zmęczenia", "Energia zostaje na 100"},
    {"player.no_alcoholism", "Bez alkoholizmu", "Poziom alkoholizmu zostaje na zerze"},
    {"world.fast_travel_anywhere", "Szybka podróż z każdego miejsca", "Gra stale dostaje zgodę na szybką podróż"},
    {"damage.ignore_hits", "Ignoruj trafienia", "Zdrowie stracone od ciosu wraca od razu. Cios śmiertelny blokuje tylko nieśmiertelność"},
    {"damage.taken", "Otrzymywane obrażenia podzielone przez", "Część straconego zdrowia wraca od razu", 1, 20, 2, "%.1fx"},
    {"player.no_fall_damage", "Bez obrażeń od upadku", "Efekt gry. Zapis zrobiony przy włączonej opcji go zachowa"},
    {"damage.multiplier", "Twoje obrażenia", "Mnoży każdą utratę zdrowia postaci do 40 m od Ciebie, także w walce między nimi", 1, 20, 2, "%.1fx"},
    {"damage.one_hit_kill", "Zabójstwo jednym ciosem", "Każda zraniona postać do 40 m od Ciebie ginie. Psy i konie są pomijane"},
    {"player.needs_rate", "Tempo głodu i zmęczenia", "0 = nie rosną, 1 = jak w grze", 0, 1, 0.5, "%.2fx"},
    {"progress.skill_xp", "Doświadczenie umiejętności i atrybutów", "Dokłada resztę do każdego zdobytego doświadczenia", 1, 20, 2, "%.1fx"},
    {"player.immune_ailments", "Odporność na dolegliwości", "Usuwa krwawienie, urazy, zatrucie, przejedzenie i zarazę, gdy się pojawią"},
    {"progress.unlock_abilities", "Odblokuj wszystkie zdolności", "Komenda konsoli gry (wh_rpg_unlockAll 1) – gra nie potwierdza wyniku"},
    {"crafting.easy_smithing", "Bezpieczne kucie", "Idealne uderzenia, przedmiot nie pęka, nie stygnie i nie traci jakości"},
    {"crafting.safe_sharpening", "Bezpieczne ostrzenie", "Zły kąt nie psuje ostrza"},
    {"crafting.sharpening_speed", "Szybkość ostrzenia", "Mnożnik postępu ostrzenia", 1, 10, 3, "%.1fx"},
    {"sword.combat_stamina", "Wytrzymałość w walce", "W walce wytrzymałość jest stale pełna (poza walką bez zmian)"},
    {"sword.exhaust_enemies", "Wyczerpuj przeciwników", "W walce przeciwnicy w pobliżu tracą wytrzymałość, co łamie ich gardę i ataki"},
    {"ranged.steady_aim", "Pewna ręka", "Efekt gry stabilizujący celowanie z łuku i kuszy"},
    {"ranged.infinite_ammo", "Nieskończona amunicja", "Strzały i bełty wracają do liczby z chwili włączenia"},
    {"visuals.hide_hud", "Ukryj interfejs", "Chowa cały interfejs gry (wh_ui_ShowHud)"},
    {"visuals.hide_compass", "Ukryj kompas", "Chowa kompas (wh_ui_showCompass)"},
    {"visuals.hide_stats", "Ukryj paski stanu", "Chowa paski zdrowia i wytrzymałości (wh_ui_ShowStats)"},
    {"visuals.hide_cursor_dot", "Ukryj kropkę celownika", "Chowa kropkę celowania do strzału (wh_pl_showfirecursor)"},
    {"visuals.always_clean", "Zawsze czysty", "Co chwilę zmywa z postaci brud i krew"},
    {"visuals.fov", "Pole widzenia", "Mnożnik pola widzenia gry; stosowany co chwilę, bo gra je zeruje", 0.4, 2.0, 1.25, "%.2fx"},
    {"player.no_bleeding", "Bez krwawienia", "Krwawienie wszystkich części ciała jest stale tamowane"},
    {"player.regen", "Regeneracja zdrowia", "Odnawia ten procent maksymalnego zdrowia na sekundę, póki nie jest pełne", 1, 100, 5, "%.0f%%/s"},
    {"player.speed", "Prędkość ruchu", "Mnożnik prędkości poruszania się postaci", 0.25, 5, 1.5, "%.2fx"},
    {"player.noclip", "Przenikanie (noclip)", "Wyłącza kolizje i grawitację – swobodny lot, także przez ściany"},
    {"stealth.invisible", "Niewidzialność", "Efekt gry ukrywający postać przed NPC (buff test_invisible)"},
    {"stealth.boost", "Mistrz skradania", "Efekty gry zwiększające skradanie i zmniejszające pole widoczności"},
};
static_assert(sizeof(kToggles) / sizeof(kToggles[0]) == kPlayerToggles);

struct Info {
    const char* id;
    const char* label;
    double lo, hi;  // allowed range of `a`; lo > hi = no number
};
constexpr Info kInfo[] = {
    {"set_health", "Ustaw zdrowie", 0, 100000},
    {"set_stamina", "Ustaw wytrzymałość", 0, 100000},
    {"set_energy", "Ustaw energię", 0, 100000},
    {"set_nourishment", "Ustaw najedzenie", 0, 100000},
    {"heal", "Ulecz", 1, 0},
    {"restore_needs", "Uzupełnij jedzenie i energię", 1, 0},
    {"set_stat", "Ustaw atrybut", 0, kMaxLevel},
    {"set_skill", "Ustaw umiejętność", 0, kMaxLevel},
    {"raise_all", "Podnieś wszystkie atrybuty i umiejętności", 1, kMaxLevel},
    {"teleport_to", "Teleport", -1e6, 1e6},
    {"teleport_forward", "Teleport do przodu", -10000, 10000},
    {"teleport_marker", "Teleport do znacznika", 1, 0},
    {"set_hour", "Ustaw godzinę", 0, 24},
    {"skip_hours", "Przewiń czas", 0.01, 24 * 365},
    {"set_time_ratio", "Tempo czasu", 0, 100000},
    {"set_weather", "Pogoda", 0, 3600},
    {"set_rain", "Deszcz", -1, 1},
    {"reveal_map", "Odkryj mapę", 1, 0},
    {"save_game", "Zapisz grę", 1, 0},
    {"fly", "Latanie", 0, 1},
    {"wash", "Umyj postać i ubranie", 1, 0},
    {"repair_all", "Napraw broń i zbroje", 1, 0},
    {"stop_bleeding", "Zatamuj krwawienie", 1, 0},
    {"heal_injuries", "Wylecz urazy", 1, 0},
    {"cure_poison", "Wylecz zatrucie", 1, 0},
    {"sober_up", "Wytrzeźwiej", 1, 0},
    {"cure_alcoholism", "Wylecz alkoholizm", 1, 0},
    {"remove_overeating", "Usuń przejedzenie", 1, 0},
    {"cure_plague", "Wylecz zarazę", 1, 0},
    {"cure_all", "Wylecz wszystko", 1, 0},
    {"max_weapon_skills", "Umiejętności bojowe na maksimum", 1, 0},
    {"max_marksmanship", "Strzelectwo na maksimum", 1, 0},
    {"kill_target", "Zabij cel", 1, 0},
    {"heal_target", "Ulecz cel", 1, 0},
    {"clear_wanted", "Wyczyść list gończy", 1, 0},
    {"super_jump", "Super skok", 0, 40},  // force: 0 (a key bind) = the default 8
    {"unlock_all_perks", "Odblokuj wszystkie atuty", 1, 0},
    {"max_activity_skills", "Umiejętności zajęć na maksimum", 1, 0},
    {"quick_save", "Szybki zapis", 1, 0},
    {"horse_heal", "Ulecz wierzchowca", 1, 0},
    {"horse_summon", "Przywołaj wierzchowca", 1, 0},
    {"horse_mount", "Dosiądź wierzchowca", 1, 0},
    {"horse_dismount", "Zsiądź z wierzchowca", 1, 0},
    {"horse_inventory", "Ekwipunek wierzchowca", 1, 0},
    {"horse_max_stats", "Cechy wierzchowca na maksimum", 1, 0},
    {"dog_feed", "Nakarm psa", 1, 0},
    {"dog_cancel", "Odwołaj psa", 1, 0},
    {"own_stolen", "Oznacz kradzione jako swoje", 1, 0},
    {"remove_stolen", "Usuń kradzione z ekwipunku", 1, 0},
};
static_assert(sizeof(kInfo) / sizeof(kInfo[0]) == kActionKinds);

const Info& info(ActionKind k) { return kInfo[static_cast<int>(k)]; }

template <class Table>
const NamedAttribute* find_named(const Table& t, std::string_view id) {
    for (const auto& e : t)
        if (id == e.id) return &e;
    return nullptr;
}

std::string shown(double v) {
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof(buf), std::round(v * 100.0) / 100.0);
    return r.ec == std::errc() ? std::string(buf, r.ptr) : std::string("?");
}
}  // namespace

const std::array<NamedAttribute, kStatCount> kStats = {{
    {"strength", "Siła"}, {"agility", "Zwinność"}, {"vitality", "Witalność"}, {"speech", "Retoryka"},
    {"prestige", "Prestiż kowala"},
}};

const std::array<NamedAttribute, kSkillCount> kSkills = {{
    {"weapon_sword", "Miecze"}, {"heavy_weapons", "Broń ciężka"}, {"weapon_large", "Broń drzewcowa"},
    {"weapon_unarmed", "Walka wręcz"}, {"weapon_dagger", "Sztylety"}, {"weapon_shield", "Tarcza"},
    {"defense", "Obrona"}, {"fencing", "Sztuka wojenna"}, {"marksmanship", "Strzelectwo"},
    {"horse_riding", "Jeździectwo"}, {"stealth", "Skradanie się"}, {"thievery", "Złodziejstwo"},
    {"alchemy", "Alchemia"}, {"craftsmanship", "Rzemiosło"}, {"survival", "Sztuka przetrwania"},
    {"scholarship", "Uczoność"}, {"drinking", "Picie"}, {"houndmaster", "Psiarz"},
    {"first_aid", "Pierwsza pomoc"}, {"cooking", "Gotowanie"}, {"fishing", "Wędkarstwo"}, {"mining", "Górnictwo"},
    {"bard", "Bard"}, {"gambling", "Hazard"}, {"tailoring", "Krawiectwo"}, {"armourer", "Płatnerstwo"},
    {"weaponsmithing", "Miecznictwo"}, {"shoemaking", "Szewstwo"}, {"gunsmithing", "Rusznikarstwo"},
    {"bowyery", "Łukmistrzostwo"},
}};

const std::array<NamedAttribute, kWeatherCount> kWeather = {{
    {"cloudless_sunny", "Bezchmurnie"}, {"cloudless_sunny_B", "Bezchmurnie (B)"},
    {"semicloudy_clear", "Lekkie zachmurzenie"}, {"semicloudy_clear_B", "Lekkie zachmurzenie (B)"},
    {"cloudy_no_rain", "Pochmurno"}, {"cloudy_no_rain_B", "Pochmurno (B)"}, {"cloudy_no_rain_C", "Pochmurno (C)"},
    {"summer_overcast", "Letnie zachmurzenie"}, {"summer_overcast_B", "Letnie zachmurzenie z deszczem (B)"},
    {"summer_overcast_C", "Letnie zachmurzenie z deszczem (C)"},
    {"summer_overcast_B_no_rain", "Letnie zachmurzenie bez deszczu (B)"},
    {"cloudy_frequent_showers", "Przelotne opady"}, {"cloudy_frequent_showers_B", "Przelotne opady (B)"},
    {"foggy_drizzly", "Mgła i mżawka"}, {"foggy_drizzly_B", "Mgła i mżawka (B)"},
    {"foggy_storm", "Burza"}, {"foggy_storm_B", "Burza (B)"}, {"foggy_storm_no_rain", "Burza bez deszczu"},
}};

const char* player_toggle_id(PlayerToggle t) { return toggle_info(t).id; }
const ToggleInfo& toggle_info(PlayerToggle t) { return kToggles[static_cast<int>(t)]; }
double clamp_toggle_value(PlayerToggle t, double v) {
    const ToggleInfo& i = toggle_info(t);
    if (!i.has_value()) return 0;
    return std::isfinite(v) ? std::min(std::max(v, i.lo), i.hi) : i.preset;
}
const char* action_id(ActionKind k) { return info(k).id; }
const char* action_label(ActionKind k) { return info(k).label; }

std::string validate_action(const GameAction& a) {
    const int k = static_cast<int>(a.kind);
    if (k < 0 || k >= kActionKinds) return "nieznana operacja";
    if (!std::isfinite(a.a) || !std::isfinite(a.b) || !std::isfinite(a.c)) return "nieprawidłowa liczba";
    const Info& i = info(a.kind);
    if (i.lo <= i.hi && (a.a < i.lo || a.a > i.hi))
        return "wartość musi być w zakresie " + shown(i.lo) + "–" + shown(i.hi);
    if (a.kind == ActionKind::TeleportTo && (std::fabs(a.b) > 1e6 || std::fabs(a.c) > 1e6))
        return "współrzędne poza zakresem";
    if (a.kind == ActionKind::SetStat && !find_named(kStats, a.text)) return "nieznany atrybut";
    if (a.kind == ActionKind::SetSkill && !find_named(kSkills, a.text)) return "nieznana umiejętność";
    if (a.kind == ActionKind::SetWeather && !find_named(kWeather, a.text)) return "nieznana pogoda";
    return {};
}

const char* feature_state_label(FeatureState s) {
    switch (s) {
        case FeatureState::Inactive: return "";
        case FeatureState::Pending: return "włączam…";
        case FeatureState::Active: return "działa";
        case FeatureState::Sent: return "wysłano – gra nie potwierdza";
        case FeatureState::Unavailable: return "niedostępne";
        case FeatureState::Error: return "błąd";
    }
    return "";
}

FeatureState state_of(ActionOutcome o) {
    switch (o) {
        case ActionOutcome::None: return FeatureState::Inactive;
        case ActionOutcome::Queued: return FeatureState::Pending;
        case ActionOutcome::Done: return FeatureState::Active;
        case ActionOutcome::Sent: return FeatureState::Sent;
        case ActionOutcome::Failed: return FeatureState::Error;
    }
    return FeatureState::Inactive;
}

std::string describe_action(const GameAction& a) {
    const std::string label = action_label(a.kind);
    switch (a.kind) {
        case ActionKind::SetStat:
        case ActionKind::SetSkill: {
            const NamedAttribute* n =
                a.kind == ActionKind::SetStat ? find_named(kStats, a.text) : find_named(kSkills, a.text);
            return label + ": " + (n ? n->label : a.text.c_str()) + " " + shown(a.a);
        }
        case ActionKind::SetWeather: {
            const NamedAttribute* n = find_named(kWeather, a.text);
            return label + ": " + (n ? n->label : a.text.c_str());
        }
        case ActionKind::TeleportTo:
            return label + ": " + shown(a.a) + ", " + shown(a.b) + (a.has_z ? ", " + shown(a.c) : ", na ziemi");
        case ActionKind::SetRain:
            return a.a < 0 ? label + ": zgodnie z pogodą" : label + ": " + shown(a.a);
        case ActionKind::Fly: return label + (a.a > 0 ? ": włącz" : ": wyłącz");
        default: break;
    }
    const Info& i = info(a.kind);
    return i.lo <= i.hi ? label + ": " + shown(a.a) : label;
}

}  // namespace kt
