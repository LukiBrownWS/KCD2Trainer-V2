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
    CHECK(!has(lines, PanelLine::Kind::LinkCode, ""));  // no need to show the code once linked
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

TEST(mp_panel_unavailable_sections_carry_exact_reasons) {
    auto s = base();
    s.session_state = kt::ProbeState::Failed;
    s.session_reason = "the server answered HTTP 503: nobody can join it right now";
    s.vitals_state = kt::ProbeState::Failed;
    s.vitals_reason = "not linked yet: type the /kt_link command below in the game chat";
    s.vitals.outcome = kt::VitalsOutcome::NotLinked;
    const auto lines = build_mp_panel(s);
    CHECK(has(lines, PanelLine::Kind::Reason, "HTTP 503"));
    CHECK(has(lines, PanelLine::Kind::Reason, "not linked yet"));
    CHECK(has(lines, PanelLine::Kind::LinkCode, "/kt_link 01Z0ZABJPX"));
    CHECK(!has(lines, PanelLine::Kind::Text, "Zdrowie"));
}

TEST(mp_panel_not_configured_companion_still_offers_the_link_command) {
    auto s = base();
    s.vitals_state = kt::ProbeState::NotConfigured;
    s.vitals_reason = "companion not configured: set companion_port";
    const auto lines = build_mp_panel(s);
    CHECK(has(lines, PanelLine::Kind::Reason, "companion_port"));
    CHECK(has(lines, PanelLine::Kind::LinkCode, "/kt_link 01Z0ZABJPX"));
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
    CHECK(has(lines, PanelLine::Kind::Unavailable, "nie jest sesja KCD:MP"));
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
