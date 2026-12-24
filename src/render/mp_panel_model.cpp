#include "render/mp_panel_model.hpp"

#include <charconv>
#include <cstdio>

namespace kt::render {
namespace {

// std::to_chars, not snprintf: independent of the CRT locale (review M8).
std::string fmt1(double v) {
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed, 1);
    return res.ec == std::errc() ? std::string(buf, res.ptr) : std::string("?");
}

std::string or_unknown(const std::string& s) { return s.empty() ? "nieznane" : s; }

std::string uptime(long seconds) {
    if (seconds < 0) return "nieznane";
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%ldh %02ldm", seconds / 3600, (seconds / 60) % 60);
    return buf;
}

}  // namespace

std::vector<PanelLine> build_mp_panel(const MultiplayerState& s) {
    using K = PanelLine::Kind;
    std::vector<PanelLine> out;
    if (!s.is_multiplayer) {
        out.push_back({K::Unavailable, "To nie jest sesja KCD:MP – trainer działa w trybie Single Player"});
        return out;
    }

    out.push_back({K::Heading, "Sesja (status serwera KCD:MP)"});
    // The client's own build comes first: it does not depend on whether the server answered.
    if (s.client_version.empty()) {
        out.push_back({K::Text, s.kcdmp_module_loaded ? "Klient KCD:MP: wersja nieodczytana"
                                                      : "Klient KCD:MP: nie załadowany w tym procesie"});
    } else if (s.client_protocol >= 0) {
        out.push_back({K::Text, "Klient KCD:MP: " + s.client_version + " (protokół " + std::to_string(s.client_protocol) + ")"});
    } else {
        out.push_back({K::Text, "Klient KCD:MP: " + s.client_version + " (protokół nieznany trenerowi)"});
        out.push_back({K::Note, "Ta wersja klienta nie była sprawdzana z trenerem; jej protokół jest nieznany "
                                "(znane wydania: 0.51.0–0.54.0)."});
    }
    if (s.session_state == ProbeState::Ok) {
        const ServerStatus& v = s.server;
        out.push_back({K::Text, "Serwer: " + or_unknown(v.name)});
        out.push_back({K::Text, "Mapa: " + or_unknown(v.level) + "   Tryb gry: " + or_unknown(v.gamemode)});
        out.push_back({K::Text, "Wersja serwera: " + or_unknown(v.version) +
                                    (v.protocol >= 0 ? " (protokół " + std::to_string(v.protocol) + ")"
                                                     : std::string())});
        if (s.client_protocol >= 0 && v.protocol >= 0 && s.client_protocol != v.protocol)
            out.push_back({K::Note, "Uwaga: protokół klienta (" + std::to_string(s.client_protocol) +
                                        ") różni się od protokołu serwera (" + std::to_string(v.protocol) +
                                        ") – KCD:MP łączy klienta i serwer tylko na tym samym protokole."});
        out.push_back({K::Text, v.players >= 0 && v.max_players >= 0
                                    ? "Gracze: " + std::to_string(v.players) + " / " + std::to_string(v.max_players)
                                    : std::string("Gracze: nieznane")});
        out.push_back({K::Text, "Serwer działa od: " + uptime(v.uptime_seconds) + "   Czas w świecie: " + or_unknown(v.world_time)});
        out.push_back({K::Text, std::string("Twoje imię na liście graczy: ") +
                                    (s.self_listed == 1 ? "jest"
                                     : s.self_listed == 0 ? "nie ma"
                                                          : "nie wiadomo")});
    } else {
        out.push_back({K::Unavailable, "Niedostępne"});
        out.push_back({K::Reason, s.session_reason.empty() ? "(bez podanej przyczyny)" : s.session_reason});
    }

    out.push_back({K::Heading, "Twoja postać (dane z serwera)"});
    if (s.vitals_state == ProbeState::Ok) {
        const VitalsReply& v = s.vitals;
        out.push_back({K::Text, "Zdrowie: " + fmt1(v.health) + " / " + fmt1(v.max_health)});
        out.push_back({K::Text, "Wytrzymałość: " + fmt1(v.stamina) + " / " + fmt1(v.max_stamina)});
        if (v.dead) out.push_back({K::Text, "Stan: postać nie żyje"});
    } else {
        out.push_back({K::Unavailable, "Niedostępne"});
        out.push_back({K::Reason, s.vitals_reason.empty() ? "(bez podanej przyczyny)" : s.vitals_reason});
    }
    out.push_back({K::Note, "Wszystkie wartości pochodzą z serwera: z publicznego statusu KCD:MP i z companiona kt_vitals operatora."});
    return out;
}

std::vector<MpFunction> build_mp_functions(const MultiplayerState& s, const GrantServiceView& g,
                                           const items::RepoStatus& catalog) {
    using A = Availability;
    std::vector<MpFunction> out;
    if (!s.is_multiplayer) return out;
    const auto probe = [&out](const char* name, ProbeState p, const std::string& reason) {
        const A a = p == ProbeState::Ok ? A::Works : p == ProbeState::Pending ? A::Checking : A::Unavailable;
        out.push_back({name, a, a == A::Works ? std::string() : reason});
    };
    probe("Status serwera", s.session_state, s.session_reason);
    probe("Twoja postać", s.vitals_state, s.vitals_reason);
    probe("Mój ekwipunek", s.inventory_state, s.inventory_reason);

    const bool catalog_failed = catalog.state == items::RepoState::Failed;
    out.push_back({"Katalog przedmiotów",
                   catalog.state == items::RepoState::Ready ? A::Works : catalog_failed ? A::Unavailable : A::Checking,
                   catalog.state == items::RepoState::Ready ? std::string() : catalog.message});

    MpFunction grant{"Dodawanie przedmiotów", A::Unavailable, ""};
    if (!g.available) grant.note = g.unavailable_reason;
    else if (!g.caps.known) {
        grant.state = g.caps_error.empty() ? A::Checking : A::Unavailable;
        grant.note = g.caps_error.empty() ? "pytam serwer o zasady" : g.caps_error;
    } else if (!g.caps.enabled) grant.note = "serwer: " + g.caps.message;
    else if (g.caps.who == "admins" && !g.caps.admin) grant.note = "na tym serwerze przedmioty może dodawać tylko administrator";
    else {
        grant.state = A::Works;
        if (g.caps.link == "address")
            grant.note = "postać ustalona po adresie IP (jedyny gracz z tego adresu na serwerze); wynik potwierdza "
                         "ekwipunek serwera";
    }
    out.push_back(std::move(grant));

    out.push_back({"Pole widzenia kamery", A::Unavailable, "KCD:MP nie udostępnia zmiany pola widzenia własnej kamery"});
    return out;
}

}  // namespace kt::render
