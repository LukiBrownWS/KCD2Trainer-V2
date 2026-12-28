#include "render/mp_panel_model.hpp"

namespace kt::render {

const char* availability_label(Availability a) {
    switch (a) {
        case Availability::Works: return "działa";
        case Availability::Checking: return "sprawdzam…";
        case Availability::Unavailable: break;
    }
    return kUnavailableLabel;
}

GrantAvailability grant_availability(const GrantServiceView& g) {
    using A = Availability;
    GrantAvailability a;  // Unavailable until shown otherwise
    if (!g.available) {
        a.reason = g.unavailable_reason.empty() ? "uruchamianie" : g.unavailable_reason;
    } else if (g.local) {
        a.state = A::Works;  // local grant (the game itself): no server rules to wait for
    } else if (!g.caps.known) {
        a.state = g.caps_error.empty() ? A::Checking : A::Unavailable;
        a.reason = g.caps_error.empty() ? "pytam serwer o zasady" : g.caps_error;
    } else if (!g.caps.enabled) {
        a.reason = "serwer: " + g.caps.message;
    } else if (g.caps.who == "admins" && !g.caps.admin) {
        a.reason = "na tym serwerze przedmioty może dodawać tylko administrator";
    } else {
        a.state = A::Works;
        if (g.caps.link == "address")
            a.note = "postać ustalona po adresie IP (jedyny gracz z tego adresu na serwerze); wynik potwierdza "
                     "ekwipunek serwera";
    }
    return a;
}

Availability own_inventory_availability(const MultiplayerState& s) {
    if (s.inventory_state == ProbeState::Ok) return s.inventory ? Availability::Works : Availability::Checking;
    return s.inventory_state == ProbeState::Pending ? Availability::Checking : Availability::Unavailable;
}

std::vector<MpFunction> build_mp_functions(const MultiplayerState& s, const GrantServiceView& g,
                                           const items::RepoStatus& catalog) {
    using A = Availability;
    std::vector<MpFunction> out;
    if (!s.is_multiplayer) return out;
    const auto probe = [&out](const char* name, ProbeState p, const std::string& reason) {
        const A a = p == ProbeState::Ok ? A::Works : p == ProbeState::Pending ? A::Checking : A::Unavailable;
        out.push_back({name, a, std::string(), a == A::Works ? std::string() : reason});
    };
    probe("Status serwera", s.session_state, s.session_reason);
    probe("Twoja postać", s.vitals_state, s.vitals_reason);
    probe("Mój ekwipunek", s.inventory_state, s.inventory_reason);

    const bool catalog_failed = catalog.state == items::RepoState::Failed;
    out.push_back({"Katalog przedmiotów",
                   catalog.state == items::RepoState::Ready ? A::Works : catalog_failed ? A::Unavailable : A::Checking,
                   std::string(), catalog.state == items::RepoState::Ready ? std::string() : catalog.message});

    const GrantAvailability grant = grant_availability(g);
    out.push_back({"Dodawanie przedmiotów", grant.state, grant.note, grant.reason});

    out.push_back({"Pole widzenia kamery", A::Unavailable, std::string(),
                   "KCD:MP nie udostępnia zmiany pola widzenia własnej kamery"});
    return out;
}

}  // namespace kt::render
