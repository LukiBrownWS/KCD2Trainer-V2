#include "test.hpp"

#include <clocale>
#include <string>

#include "render/mp_panel_model.hpp"

using kt::render::build_mp_panel;
using kt::render::PanelLine;

namespace {
bool has(const std::vector<PanelLine>& lines, PanelLine::Kind kind, const std::string& needle) {
    for (const auto& l : lines)
        if (l.kind == kind && l.text.find(needle) != std::string::npos) return true;
    return false;
}
kt::MultiplayerState base() {
    kt::MultiplayerState s;
    s.is_multiplayer = true;
    s.endpoint_known = true;
    s.link_code = "01Z0ZABJPX";
    return s;
}
}  // namespace

TEST(mp_panel_shows_session_and_vitals_when_ok) {
    auto s = base();
    s.session_state = kt::ProbeState::Ok;
    s.server.ok = true;
    s.server.name = "srv";
    s.server.level = "klaster";
    s.server.gamemode = "freeroam";
    s.server.version = "0.53.0";
    s.server.players = 2;
    s.server.max_players = 32;
    s.server.uptime_seconds = 3725;
    s.self_listed = 1;
    s.vitals_state = kt::ProbeState::Ok;
    s.vitals.outcome = kt::VitalsOutcome::Ok;
    s.vitals.in_world = true;
    s.vitals.health = 73.5;
    s.vitals.max_health = 100;
    s.vitals.stamina = 40;
    s.vitals.max_stamina = 120;
    const auto lines = build_mp_panel(s);
    CHECK(has(lines, PanelLine::Kind::Text, "Serwer: srv"));
    CHECK(has(lines, PanelLine::Kind::Text, "Gracze: 2 / 32"));
    CHECK(has(lines, PanelLine::Kind::Text, "Serwer działa od: 1h 02m"));
    CHECK(has(lines, PanelLine::Kind::Text, "liście graczy: jest"));
    CHECK(has(lines, PanelLine::Kind::Text, "Zdrowie: 73.5 / 100.0"));
    CHECK(has(lines, PanelLine::Kind::Text, "Wytrzymałość: 40.0 / 120.0"));
    CHECK(!has(lines, PanelLine::Kind::Unavailable, ""));
    for (const auto& l : lines) CHECK(l.text.find("01Z0ZABJPX") == std::string::npos);  // the code is never shown
}

TEST(mp_panel_unknown_fields_say_unknown_not_zero) {
    auto s = base();
    s.session_state = kt::ProbeState::Ok;
    s.server.ok = true;
    s.server.name = "srv";
    const auto lines = build_mp_panel(s);
    CHECK(has(lines, PanelLine::Kind::Text, "Gracze: nieznane"));
    CHECK(has(lines, PanelLine::Kind::Text, "działa od: nieznane"));
    CHECK(has(lines, PanelLine::Kind::Text, "liście graczy: nie wiadomo"));
}

// KCD:MP 0.54.0 migration (DECISIONS.md D16): the panel says which client build and protocol are in play.
TEST(mp_panel_shows_client_and_server_protocol_for_0_54_0) {
    auto s = base();
    s.kcdmp_module_loaded = true;
    s.client_version = "0.54.0";
    s.client_protocol = 138;
    s.session_state = kt::ProbeState::Ok;
    s.server.ok = true;
    s.server.name = "srv";
    s.server.version = "0.54.0";
    s.server.protocol = 138;
    const auto lines = build_mp_panel(s);
    CHECK(has(lines, PanelLine::Kind::Text, "Klient KCD:MP: 0.54.0 (protokół 138)"));
    CHECK(has(lines, PanelLine::Kind::Text, "Wersja serwera: 0.54.0 (protokół 138)"));
    CHECK(!has(lines, PanelLine::Kind::Note, "różni się"));
}

TEST(mp_panel_warns_when_client_and_server_protocols_differ) {
    auto s = base();
    s.kcdmp_module_loaded = true;
    s.client_version = "0.54.0";
    s.client_protocol = 138;
    s.session_state = kt::ProbeState::Ok;
    s.server.ok = true;
    s.server.version = "0.52.1";
    s.server.protocol = 128;
    const auto lines = build_mp_panel(s);
    CHECK(has(lines, PanelLine::Kind::Note, "protokół klienta (138) różni się od protokołu serwera (128)"));
}

TEST(mp_panel_client_version_unknown_cases_are_said_not_guessed) {
    auto s = base();  // endpoint known, but KcdMp_client.dll is not in this process
    s.session_state = kt::ProbeState::Ok;
    s.server.ok = true;
    auto lines = build_mp_panel(s);
    CHECK(has(lines, PanelLine::Kind::Text, "Klient KCD:MP: nie załadowany w tym procesie"));
    CHECK(has(lines, PanelLine::Kind::Text, "Wersja serwera: nieznane"));
    CHECK(!has(lines, PanelLine::Kind::Note, "różni się"));  // nothing to compare

    s.kcdmp_module_loaded = true;  // loaded, but the version resource could not be read
    lines = build_mp_panel(s);
    CHECK(has(lines, PanelLine::Kind::Text, "Klient KCD:MP: wersja nieodczytana"));

    s.client_version = "0.99.0";  // a build the trainer has no protocol for
    lines = build_mp_panel(s);
    CHECK(has(lines, PanelLine::Kind::Text, "Klient KCD:MP: 0.99.0 (protokół nieznany trenerowi)"));
    CHECK(has(lines, PanelLine::Kind::Note, "nie była sprawdzana"));
}

// The client line does not depend on the server probe: it is shown while the status is still unavailable.
TEST(mp_panel_shows_the_client_even_when_the_server_status_failed) {
    auto s = base();
    s.kcdmp_module_loaded = true;
    s.client_version = "0.54.0";
    s.client_protocol = 138;
    s.session_state = kt::ProbeState::Failed;
    s.session_reason = "the server answered HTTP 503";
    const auto lines = build_mp_panel(s);
    CHECK(has(lines, PanelLine::Kind::Text, "Klient KCD:MP: 0.54.0 (protokół 138)"));
    CHECK(has(lines, PanelLine::Kind::Unavailable, kt::render::kUnavailableLabel));
    CHECK(!has(lines, PanelLine::Kind::Note, "HTTP 503"));  // the reason is on the Status page (UI-1)
}

// UI-1: an unavailable section says "niedostępne" and nothing longer; its reason is the Status page's.
TEST(mp_panel_unavailable_sections_say_niedostepne_without_the_reason) {
    auto s = base();
    s.session_state = kt::ProbeState::Failed;
    s.session_reason = "the server answered HTTP 503: nobody can join it right now";
    s.vitals_state = kt::ProbeState::Failed;
    s.vitals_reason = "z tego samego adresu IP gra kilku graczy";
    s.vitals.outcome = kt::VitalsOutcome::NotLinked;
    const auto lines = build_mp_panel(s);
    int unavailable = 0;
    for (const auto& l : lines) {
        if (l.kind == PanelLine::Kind::Unavailable) {
            ++unavailable;
            CHECK_EQ(l.text, std::string(kt::render::kUnavailableLabel));
        }
        CHECK(l.text.find("HTTP 503") == std::string::npos);
        CHECK(l.text.find("kilku graczy") == std::string::npos);
    }
    CHECK_EQ(unavailable, 2);  // the server status and the character
    CHECK(!has(lines, PanelLine::Kind::Text, "Zdrowie"));
}

// A probe that has not answered yet is not "unavailable": the status stays true in both directions.
TEST(mp_panel_pending_sections_say_checking_not_unavailable) {
    auto s = base();
    s.session_state = kt::ProbeState::Pending;
    s.session_reason = "jeszcze nie odczytano";
    s.vitals_state = kt::ProbeState::Pending;
    s.vitals_reason = "jeszcze nie odczytano";
    const auto lines = build_mp_panel(s);
    CHECK(!has(lines, PanelLine::Kind::Unavailable, ""));
    int checking = 0;
    for (const auto& l : lines)
        if (l.kind == PanelLine::Kind::Checking) {
            ++checking;
            CHECK_EQ(l.text, std::string(kt::render::availability_label(kt::render::Availability::Checking)));
        }
    CHECK_EQ(checking, 2);
    for (const auto& l : lines) CHECK(l.text.find("jeszcze nie odczytano") == std::string::npos);
}

// No chat step anywhere: the panel never shows a link command or the link code (the companion links by address).
TEST(mp_panel_never_asks_for_a_chat_command) {
    for (auto state : {kt::ProbeState::NotConfigured, kt::ProbeState::Failed, kt::ProbeState::Pending}) {
        auto s = base();
        s.vitals_state = state;
        s.vitals_reason = "companion not configured: set companion_port";
        s.vitals.outcome = kt::VitalsOutcome::NotLinked;
        const auto lines = build_mp_panel(s);
        for (const auto& l : lines) {
            CHECK(l.text.find("/kt_link") == std::string::npos);
            CHECK(l.text.find("01Z0ZABJPX") == std::string::npos);
            CHECK(l.text.find("companion_port") == std::string::npos);  // the reason is not drawn here (UI-1)
        }
    }
}

TEST(mp_panel_marks_a_dead_character) {
    auto s = base();
    s.vitals_state = kt::ProbeState::Ok;
    s.vitals.outcome = kt::VitalsOutcome::Ok;
    s.vitals.in_world = true;
    s.vitals.dead = true;
    s.vitals.max_health = 100;
    s.vitals.max_stamina = 100;
    CHECK(has(build_mp_panel(s), PanelLine::Kind::Text, "nie żyje"));
}

TEST(mp_panel_outside_multiplayer_says_so) {
    kt::MultiplayerState s;
    const auto lines = build_mp_panel(s);
    // UI-2: a mode-neutral line (no "Single Player") - there is one program now (D21).
    CHECK(has(lines, PanelLine::Kind::Unavailable, "Nie wykryto serwera KCD:MP"));
}

TEST(mp_panel_number_formatting_ignores_the_crt_locale) {
    const char* old = std::setlocale(LC_NUMERIC, nullptr);
    std::string saved = old ? old : "C";
    std::setlocale(LC_NUMERIC, "de-DE");
    auto s = base();
    s.vitals_state = kt::ProbeState::Ok;
    s.vitals.outcome = kt::VitalsOutcome::Ok;
    s.vitals.in_world = true;
    s.vitals.health = 73.5;
    s.vitals.max_health = 100;
    s.vitals.stamina = 40;
    s.vitals.max_stamina = 120;
    const auto lines = build_mp_panel(s);
    std::setlocale(LC_NUMERIC, saved.c_str());
    CHECK(has(lines, PanelLine::Kind::Text, "Zdrowie: 73.5 / 100.0"));
}
