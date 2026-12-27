// UI-1: the main pages carry no long yellow explanations. A function that cannot be used is greyed out and
// says "niedostępne"; the full reason is on the Status page - once - and in the log. These tests pin both
// halves: what the main pages' models may say (no reason text anywhere), and what the diagnostics say
// (every reason exactly once, and a working function is never reported as a problem).
#include "test.hpp"

#include <string>
#include <vector>

#include "data/mp_poller.hpp"
#include "render/diagnostics_model.hpp"
#include "render/esp_view.hpp"
#include "render/hotkeys.hpp"
#include "render/mp_panel_model.hpp"

using namespace kt;
using namespace kt::render;

namespace {

// The six blocks UI-1 removes from the main interface. The first two are the two halves of a silent companion's
// reason, reworded by COMP-1 to name the cause (contracts/companion_diagnosis); the other four are unchanged.
const char* const kRemoved[] = {
    "companion nie odpowiada – upłynął czas łączenia",
    "kt_vitals na nim nie działa",
    "Przedmioty można dodać tylko na serwerze",
    "to sesja KCD:MP – postać i świat prowadzi serwer",
    "w sesji KCD:MP ESP jest wyłączone",
    "KCD:MP nie udostępnia zmiany pola widzenia",
};
const char* const kMpReason = "to sesja KCD:MP – postać i świat prowadzi serwer, a nie klient gry";  // trainer_entry.cpp

// A silent companion reached at the server's own address, as the poller now words it (COMP-1): a connect timeout
// (12002, nothing sent), whatever each probe's technical detail. The detail varies between probes; the cause does
// not, so the probes' reasons share one key (reason_key) and merge into a single diagnostics line.
std::string silent(const std::string& detail = "WinHttpSendRequest failed (12002)") {
    CompanionTarget t;
    t.host = "203.0.113.7";
    t.host_source = CompanionHostSource::ServerAddress;
    t.port = 27880;
    return describe_companion_failure(t, net::HttpResponse{false, 0, "", detail, true, 12002}).reason;
}

bool contains(const std::string& s, const std::string& needle) { return s.find(needle) != std::string::npos; }

int count_in_reasons(const std::vector<DiagnosticLine>& lines, const std::string& needle) {
    int n = 0;
    for (const DiagnosticLine& l : lines)
        for (std::size_t at = l.reason.find(needle); at != std::string::npos; at = l.reason.find(needle, at + 1)) ++n;
    return n;
}

const DiagnosticLine* line_with(const std::vector<DiagnosticLine>& lines, const std::string& needle) {
    for (const DiagnosticLine& l : lines)
        if (contains(l.reason, needle)) return &l;
    return nullptr;
}

// A KCD:MP session whose companion is silent: the state that used to produce every yellow block at once.
struct SilentCompanion {
    GameActionsView actions;
    MenuInputs menu;
    MultiplayerState mp;
    GrantServiceView grant;
    SilentCompanion() {
        actions.multiplayer = true;
        actions.reason = kMpReason;
        menu.multiplayer = true;
        menu.actions = &actions;
        menu.esp_provider = true;
        menu.esp_reason = "to sesja KCD:MP – skrypty klienta nie działają, a pozycji innych graczy nie pokazujemy";
        menu.items = true;
        menu.catalog.state = items::RepoState::Ready;
        mp.is_multiplayer = true;
        mp.session_state = ProbeState::Ok;
        mp.vitals_state = ProbeState::Failed;
        mp.vitals_reason = silent();
        mp.inventory_state = ProbeState::Failed;
        mp.inventory_reason = silent();
        grant.available = false;
        grant.unavailable_reason = silent("timeout") + ". " + grant_needs_operator_text();
        grant.caps_error = grant.unavailable_reason;
    }
};

}  // namespace

// ---- the Status page: every reason, once ----

TEST(diagnostics_list_each_removed_block_exactly_once) {
    SilentCompanion w;
    const auto lines = build_diagnostics(w.menu, w.mp, w.grant);
    for (const char* phrase : kRemoved) CHECK_EQ(count_in_reasons(lines, phrase), 1);
}

TEST(diagnostics_merge_the_same_cause_reported_by_several_functions) {
    SilentCompanion w;  // vitals, inventory and the grant service all found the same silent companion
    const auto lines = build_diagnostics(w.menu, w.mp, w.grant);
    const DiagnosticLine* companion = line_with(lines, "companion nie odpowiada");
    CHECK(companion != nullptr);
    if (!companion) return;
    CHECK(contains(companion->area, "Twoja postać"));
    CHECK(contains(companion->area, "Mój ekwipunek"));
    CHECK(contains(companion->area, "Dodawanie przedmiotów"));
    // no two lines with the same reason
    for (std::size_t i = 0; i < lines.size(); ++i)
        for (std::size_t j = i + 1; j < lines.size(); ++j) CHECK(reason_key(lines[i].reason) != reason_key(lines[j].reason));
}

TEST(diagnostics_split_the_operator_hint_from_the_silent_companion) {
    SilentCompanion w;
    const auto lines = build_diagnostics(w.menu, w.mp, w.grant);
    const DiagnosticLine* hint = line_with(lines, "Przedmioty można dodać tylko na serwerze");
    CHECK(hint != nullptr);
    if (!hint) return;
    CHECK(contains(hint->area, "Dodawanie przedmiotów"));
    CHECK(!contains(hint->reason, "companion nie odpowiada"));  // the cause is its own line
}

TEST(diagnostics_name_the_area_of_each_reason) {
    SilentCompanion w;
    const auto lines = build_diagnostics(w.menu, w.mp, w.grant);
    const DiagnosticLine* game = line_with(lines, "to sesja KCD:MP – postać i świat prowadzi serwer");
    CHECK(game != nullptr);
    if (game) {
        CHECK(contains(game->area, "Przetrwanie"));
        CHECK(contains(game->area, "Świat"));
    }
    const DiagnosticLine* esp = line_with(lines, "w sesji KCD:MP ESP jest wyłączone");
    CHECK(esp != nullptr);
    if (esp) CHECK(contains(esp->area, "ESP"));
    const DiagnosticLine* fov = line_with(lines, "KCD:MP nie udostępnia zmiany pola widzenia");
    CHECK(fov != nullptr);
    if (fov) CHECK(contains(fov->area, "Pole widzenia"));
}

TEST(diagnostics_merge_reasons_that_differ_only_in_the_technical_detail) {
    CHECK_EQ(reason_key(silent("timeout")), reason_key(silent("WinHttpSendRequest failed (12002)")));
    CHECK(reason_key("serwer odpowiedział HTTP 503") != reason_key("serwer odpowiedział HTTP 404"));
    CHECK_EQ(reason_key("bez nawiasu"), std::string("bez nawiasu"));
}

TEST(diagnostics_are_empty_when_everything_works_and_never_report_a_working_function) {
    GameActionsView actions;
    actions.available = true;
    MenuInputs menu;
    menu.actions = &actions;
    menu.esp_provider = true;
    menu.items = true;
    menu.catalog.state = items::RepoState::Ready;
    GrantServiceView grant;
    grant.available = true;
    grant.local = true;
    CHECK(build_diagnostics(menu, MultiplayerState{}, grant).empty());  // Single Player, all well
}

TEST(diagnostics_skip_what_is_only_pending) {
    SilentCompanion w;
    w.mp.session_state = ProbeState::Pending;
    w.mp.session_reason = "jeszcze nie odczytano";
    w.mp.vitals_state = ProbeState::Pending;
    w.mp.vitals_reason = "jeszcze nie odczytano";
    w.mp.inventory_state = ProbeState::Pending;
    w.mp.inventory_reason = "jeszcze nie odczytano";
    w.grant.available = true;  // rules not read yet
    w.grant.unavailable_reason.clear();
    w.grant.caps_error.clear();
    const auto lines = build_diagnostics(w.menu, w.mp, w.grant);
    CHECK(line_with(lines, "jeszcze nie odczytano") == nullptr);  // waiting is not a problem
    CHECK(line_with(lines, "pytam") == nullptr);
}

TEST(diagnostics_report_server_status_and_catalogue_failures) {
    SilentCompanion w;
    w.mp.session_state = ProbeState::Failed;
    w.mp.session_reason = "serwer odpowiedział HTTP 503";
    w.menu.catalog.state = items::RepoState::Failed;
    w.menu.catalog.message = "brak plików gry";
    const auto lines = build_diagnostics(w.menu, w.mp, w.grant);
    const DiagnosticLine* server = line_with(lines, "HTTP 503");
    CHECK(server != nullptr);
    if (server) CHECK(contains(server->area, "Status serwera"));
    const DiagnosticLine* catalog = line_with(lines, "brak plików gry");
    CHECK(catalog != nullptr);
    if (catalog) CHECK(contains(catalog->area, "Katalog przedmiotów"));  // Przedmioty page and the MP function: one line
    CHECK_EQ(count_in_reasons(lines, "brak plików gry"), 1);
}

TEST(diagnostics_in_single_player_report_the_game_services_once) {
    GameActionsView actions;
    actions.reason = "skrypty klienta nie odpowiadają";
    MenuInputs menu;
    menu.actions = &actions;
    menu.esp_provider = true;
    menu.esp_reason = "lista encji jeszcze niegotowa";
    menu.items = true;
    menu.catalog.state = items::RepoState::Ready;
    GrantServiceView grant;
    grant.local = true;
    grant.available = false;
    grant.unavailable_reason = "nie udało się podłączyć do silnika gry – szczegóły w trainer.log";
    const auto lines = build_diagnostics(menu, MultiplayerState{}, grant);
    CHECK_EQ(count_in_reasons(lines, "skrypty klienta nie odpowiadają"), 1);  // five pages, one line
    CHECK_EQ(count_in_reasons(lines, "lista encji jeszcze niegotowa"), 1);
    CHECK_EQ(count_in_reasons(lines, "nie udało się podłączyć do silnika gry"), 1);
    CHECK(line_with(lines, "KCD:MP nie udostępnia") == nullptr);  // no multiplayer functions in Single Player
    CHECK(line_with(lines, "Przedmioty można dodać") == nullptr);  // and no operator hint
}

TEST(diagnostics_explain_a_missing_grant_module_after_the_refusal) {
    SilentCompanion w;
    w.grant.available = true;  // the companion answers, but has no kt_grant (an old companion)
    w.grant.unavailable_reason.clear();
    w.grant.caps_error.clear();
    w.grant.caps.known = true;
    w.grant.caps.enabled = true;
    w.grant.current.state = GrantState::Refused;
    w.grant.current.code = "no_grant_module";
    const auto lines = build_diagnostics(w.menu, w.mp, w.grant);
    CHECK_EQ(count_in_reasons(lines, "Przedmioty można dodać tylko na serwerze"), 1);
}

// ---- the main pages: nothing but the short status ----

TEST(main_pages_never_carry_a_reason_for_an_unavailable_function) {
    SilentCompanion w;
    w.mp.session_state = ProbeState::Failed;
    w.mp.session_reason = "serwer odpowiedział HTTP 503";
    std::vector<std::string> drawn;  // everything the main pages' models can put on the screen
    for (const PanelLine& l : build_mp_panel(w.mp)) drawn.push_back(l.text);
    for (const MpFunction& f : build_mp_functions(w.mp, w.grant, w.menu.catalog)) {
        drawn.push_back(f.name);
        drawn.push_back(f.note);
        drawn.push_back(availability_label(f.state));
    }
    const GrantAvailability g = grant_availability(w.grant);
    drawn.push_back(g.note);
    drawn.push_back(availability_label(g.state));
    drawn.push_back(availability_label(own_inventory_availability(w.mp)));
    EspRequest request;
    request.kinds = "pw";
    request.actor_range = 150;
    drawn.push_back(esp_status_text(true, w.menu.esp_reason, request, EspFrame{}, 0));
    drawn.push_back(esp_status_text(false, "", request, EspFrame{}, 0));
    LiveOptions options;
    {
        struct Unavailable final : IGameActions {
            GameActionsView v;
            GameActionsView view() override { return v; }
            GameActionsView peek() const override { return v; }
            std::string submit(const GameAction&) override { return v.reason; }
            void set_toggle(PlayerToggle, bool) override {}
            void set_toggle_value(PlayerToggle, double) override {}
        } actions;
        actions.v.reason = kMpReason;
        drawn.push_back(flip("player.god_mode", options, &actions).text);
        drawn.push_back(flip("heal", options, &actions).text);
    }
    GrantResult refused;
    refused.state = GrantState::Refused;
    refused.code = "no_grant_module";
    drawn.push_back(describe_grant_result(refused));

    for (const std::string& text : drawn) {
        for (const char* phrase : kRemoved) CHECK(!contains(text, phrase));
        CHECK(!contains(text, "503"));    // the server status reason
        CHECK(!contains(text, "27880"));  // the companion's port is a detail of the reason
        CHECK(!contains(text, "WinHttp"));
    }
}

TEST(main_pages_say_niedostepne_and_nothing_longer) {
    CHECK_EQ(std::string(kUnavailableLabel), std::string("niedostępne"));
    CHECK_EQ(std::string(availability_label(Availability::Unavailable)), std::string(kUnavailableLabel));
    CHECK_EQ(std::string(availability_label(Availability::Works)), std::string("działa"));
    CHECK_EQ(std::string(availability_label(Availability::Checking)), std::string("sprawdzam…"));

    SilentCompanion w;
    for (const PanelLine& l : build_mp_panel(w.mp))
        if (l.kind == PanelLine::Kind::Unavailable) CHECK_EQ(l.text, std::string(kUnavailableLabel));
    MultiplayerState outside;  // not a KCD:MP session
    const auto panel = build_mp_panel(outside);
    CHECK(!panel.empty());
}

// ---- the status stays true ----

TEST(an_unavailable_function_never_looks_like_a_working_one) {
    SilentCompanion w;
    w.mp.session_state = ProbeState::Failed;
    w.mp.session_reason = "serwer odpowiedział HTTP 503";
    const auto fns = build_mp_functions(w.mp, w.grant, w.menu.catalog);
    const auto state_of = [&fns](const char* name) {
        for (const MpFunction& f : fns)
            if (f.name == name) return f.state;
        return Availability::Works;
    };
    CHECK(state_of("Status serwera") == Availability::Unavailable);
    CHECK(state_of("Twoja postać") == Availability::Unavailable);
    CHECK(state_of("Mój ekwipunek") == Availability::Unavailable);
    CHECK(state_of("Dodawanie przedmiotów") == Availability::Unavailable);
    CHECK(state_of("Pole widzenia kamery") == Availability::Unavailable);  // KCD:MP has no such call at all
    CHECK(own_inventory_availability(w.mp) == Availability::Unavailable);
    CHECK(grant_availability(w.grant).state == Availability::Unavailable);
    for (const MpFunction& f : fns) CHECK(f.state != Availability::Unavailable || !f.reason.empty());  // the reason is kept for the Status page
    for (const MpFunction& f : fns) CHECK(f.state == Availability::Unavailable || f.reason.empty() || f.state == Availability::Checking);
}

TEST(grant_availability_agrees_with_the_function_list_in_every_case) {
    MultiplayerState s;
    s.is_multiplayer = true;
    items::RepoStatus catalog;
    catalog.state = items::RepoState::Ready;
    const auto in_list = [&](const GrantServiceView& g) {
        for (const MpFunction& f : build_mp_functions(s, g, catalog))
            if (f.name == "Dodawanie przedmiotów") return f;
        return MpFunction{};
    };
    std::vector<GrantServiceView> cases;
    GrantServiceView g;
    cases.push_back(g);  // not available
    g.available = true;
    cases.push_back(g);  // rules not read
    g.caps_error = "timeout";
    cases.push_back(g);  // rules unreadable
    g.caps_error.clear();
    g.caps.known = true;
    cases.push_back(g);  // the server turned grants off
    g.caps.enabled = true;
    g.caps.who = "admins";
    cases.push_back(g);  // admins only, and not one
    g.caps.admin = true;
    cases.push_back(g);  // admins only, and one
    g.caps.who = "everyone";
    g.caps.admin = false;
    g.caps.link = "address";
    cases.push_back(g);  // an ordinary player, linked by address
    for (const GrantServiceView& c : cases) {
        const GrantAvailability a = grant_availability(c);
        const MpFunction f = in_list(c);
        CHECK(a.state == f.state);
        CHECK_EQ(a.reason, f.reason);
        CHECK_EQ(a.note, f.note);
        CHECK(a.state != Availability::Unavailable || !a.reason.empty());  // a reason always exists
        CHECK(a.state == Availability::Unavailable || a.reason.empty() || a.state == Availability::Checking);
    }
    CHECK(grant_availability(cases[5]).state == Availability::Works);
    CHECK(grant_availability(cases[4]).state == Availability::Unavailable);
    CHECK(contains(grant_availability(cases[6]).note, "adresie IP"));
}

TEST(grant_availability_in_single_player_follows_the_service) {
    GrantServiceView g;
    g.local = true;
    g.available = false;
    g.unavailable_reason = "nie udało się podłączyć do silnika gry";
    CHECK(grant_availability(g).state == Availability::Unavailable);
    CHECK_EQ(grant_availability(g).reason, g.unavailable_reason);
    g.available = true;
    g.unavailable_reason.clear();
    CHECK(grant_availability(g).state == Availability::Works);  // no server rules to wait for
}

TEST(own_inventory_availability_waits_instead_of_failing) {
    MultiplayerState s;
    s.is_multiplayer = true;
    s.inventory_state = ProbeState::Pending;
    CHECK(own_inventory_availability(s) == Availability::Checking);
    s.inventory_state = ProbeState::Ok;  // answered, list not delivered yet
    CHECK(own_inventory_availability(s) == Availability::Checking);
    s.inventory = std::make_shared<const OwnInventory>();
    CHECK(own_inventory_availability(s) == Availability::Works);
    s.inventory.reset();
    s.inventory_state = ProbeState::Failed;
    CHECK(own_inventory_availability(s) == Availability::Unavailable);
    s.inventory_state = ProbeState::NotConfigured;
    CHECK(own_inventory_availability(s) == Availability::Unavailable);
}
