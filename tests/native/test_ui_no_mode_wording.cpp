// UI-2: no text a UI model returns names a product mode. After UNIFY-1 / D21 there is one program, so no line
// the menu draws may say "Single Player", the mode name "Multiplayer", or the phrase "w trybie". This walks
// every UI model (build_mp_panel, build_mp_functions, build_diagnostics, esp_status_text, availability_label)
// and the companion diagnosis that feeds the diagnostics, in a session with a server and without one.
#include "test.hpp"

#include <memory>
#include <string>
#include <vector>

#include "contracts/companion_diagnosis.hpp"
#include "contracts/item_grant.hpp"
#include "contracts/multiplayer_state.hpp"
#include "render/diagnostics_model.hpp"
#include "render/esp_view.hpp"
#include "render/menu_model.hpp"
#include "render/mp_panel_model.hpp"

using namespace kt;
using namespace kt::render;

namespace {

// The wording the one program must never use any more.
const char* kForbidden[] = {"Single Player", "Multiplayer", "w trybie"};

void check_clean(const std::string& where, const std::string& text) {
    for (const char* bad : kForbidden)
        if (text.find(bad) != std::string::npos)
            kt_test::fail(__FILE__, __LINE__, where + " contains forbidden wording \"" + bad + "\": " + text);
}

MultiplayerState with_server() {
    MultiplayerState s;
    s.is_multiplayer = true;
    s.session_state = ProbeState::Ok;
    s.server.ok = true;
    s.server.name = "srv";
    s.server.version = "0.54.0";
    s.server.protocol = 138;
    s.vitals_state = ProbeState::Ok;
    s.vitals.health = 90;
    s.vitals.max_health = 100;
    s.client_version = "0.54.0";
    s.client_protocol = 138;
    return s;
}

MultiplayerState no_session() { return MultiplayerState{}; }  // is_multiplayer = false

MultiplayerState silent_companion() {
    MultiplayerState s;
    s.is_multiplayer = true;
    s.session_state = ProbeState::Failed;
    CompanionWhere where;
    where.host = "nie.istnieje";
    where.source = CompanionHostSource::Setting;
    where.port = 27880;
    // the bad-host reason used to send the player to a "Multiplayer tab" that no longer exists
    s.vitals_state = ProbeState::Failed;
    s.vitals_reason = companion_cause_text(CompanionCause::BadHost, where, {});
    s.inventory_state = ProbeState::Failed;
    s.inventory_reason = s.vitals_reason;
    return s;
}

}  // namespace

TEST(mp_panel_model_never_names_a_mode) {
    for (const MultiplayerState& s : {with_server(), no_session(), silent_companion()})
        for (const PanelLine& l : build_mp_panel(s)) check_clean("build_mp_panel", l.text);
}

TEST(mp_functions_model_never_names_a_mode) {
    GrantServiceView grant;
    items::RepoStatus catalog;
    for (const MultiplayerState& s : {with_server(), no_session(), silent_companion()})
        for (const MpFunction& f : build_mp_functions(s, grant, catalog)) {
            check_clean("build_mp_functions.name", f.name);
            check_clean("build_mp_functions.note", f.note);
            check_clean("build_mp_functions.reason", f.reason);
        }
}

TEST(diagnostics_model_never_names_a_mode) {
    GrantServiceView grant;
    MenuInputs menu;  // nothing built: the player pages explain themselves, none names a mode
    for (const MultiplayerState& s : {with_server(), no_session(), silent_companion()})
        for (const DiagnosticLine& l : build_diagnostics(menu, s, grant)) {
            check_clean("build_diagnostics.area", l.area);
            check_clean("build_diagnostics.reason", l.reason);
        }
}

TEST(companion_diagnosis_text_never_names_a_mode) {
    CompanionWhere where;
    where.host = "host.example";
    where.source = CompanionHostSource::Setting;
    where.port = 27880;
    for (const CompanionCause cause :
         {CompanionCause::Timeout, CompanionCause::NoReply, CompanionCause::Refused, CompanionCause::BadHost,
          CompanionCause::ConnectionLost, CompanionCause::OtherService, CompanionCause::NoGrantModule, CompanionCause::TransportError})
        check_clean("companion_cause_text", companion_cause_text(cause, where, "detail"));
}

TEST(esp_status_text_never_names_a_mode) {
    EspRequest req;
    req.kinds = "p";
    req.actor_range = 50;
    EspFrame frame;  // not valid yet
    check_clean("esp_status_text/no source", esp_status_text(false, {}, req, frame, 0));
    check_clean("esp_status_text/reason", esp_status_text(true, "lista jeszcze niegotowa", req, frame, 0));
    check_clean("esp_status_text/no camera", esp_status_text(true, {}, req, frame, 0));
    frame.valid = true;
    frame.entities = std::make_shared<const std::vector<EspEntity>>();
    check_clean("esp_status_text/empty", esp_status_text(true, {}, req, frame, 0));
}

TEST(availability_label_never_names_a_mode) {
    for (const Availability a : {Availability::Works, Availability::Checking, Availability::Unavailable})
        check_clean("availability_label", availability_label(a));
}
