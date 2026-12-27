// The menu opens without the companion, without a KCD:MP session and without a working Lua channel, and
// every page that cannot be used says why (render/menu_model). Stand-in providers: a script channel that
// never answers (kt_out silent) under the real ScriptGameActions, no ESP provider, a failed
// catalogue.
#include "test.hpp"

#include "config/options.hpp"
#include "engine/player_features.hpp"
#include "engine/script_channel.hpp"
#include "engine/sp_game_actions.hpp"
#include "render/hotkeys.hpp"
#include "render/menu_model.hpp"

using namespace kt;
using namespace kt::render;

namespace {

// UI-2: an id resolves when it is a game toggle, a one-shot action, or an option (the same three that
// any_row draws). The resolution is replicated here instead of calling can_show (which pulls in ImGui).
bool resolves(const std::string& id) {
    PlayerToggle t;
    ActionKind k;
    return find_toggle(id, t) || find_action(id, k) || find_option(id) != nullptr;
}

struct SilentChannel final : IScriptChannel {
    int calls = 0;
    bool cvar = false;  // true = kt_out exists, but no script ever writes to it
    bool ensure_out_cvar() override { return cvar; }
    bool exec_lua(const std::string&, const char*) override {
        ++calls;
        return false;
    }
    std::string read_out() override { return {}; }
    void write_out(const char*) override {}
};

// Every page either works or has a reason; the pages that need nothing from the game always work.
void check_every_page_explains(const MenuInputs& in) {
    for (const Page& p : pages()) {
        const PageAvailability a = page_availability(p.id, in);
        if (!a.available) CHECK(!a.reason.empty());
        const std::string id = p.id;
        if (id == "favourites" || id == "settings" || id == "status") CHECK(a.available);
    }
}

}  // namespace

TEST(menu_opens_with_no_provider_built_and_every_page_says_why) {
    const MenuInputs nothing;  // the window can be drawn before the start-up thread built anything
    check_every_page_explains(nothing);
    CHECK_EQ(page_availability("survival", nothing).reason, std::string("uruchamianie"));
    CHECK_EQ(page_availability("esp", nothing).reason, std::string("brak dostawcy danych o świecie gry"));
    CHECK_EQ(page_availability("items", nothing).reason, std::string("uruchamianie"));
}

TEST(menu_without_lua_or_companion_explains_the_player_pages) {
    SilentChannel lua;
    PlayerFeatures toggles(lua, [] { return true; });
    ScriptGameActions actions(lua, toggles, [] { return true; }, [] { return 0.0; });
    actions.set_runtime_ready([] { return false; });  // the engine never attached: the channel is not ready
    GameActionsView view = actions.view();
    MenuInputs in;
    in.actions = &view;
    in.items = true;
    in.catalog.state = items::RepoState::Ready;
    check_every_page_explains(in);
    for (const char* id : {"damage", "survival", "progress", "crafting", "world"}) {
        const PageAvailability a = page_availability(id, in);
        CHECK(!a.available);
        CHECK_EQ(a.reason, view.reason);
    }
    CHECK(page_availability("items", in).available);  // the catalogue comes from the game files, not Lua

    // The engine is ready now, but the service reports its own failure: that reason surfaces, not the gate's.
    actions.set_runtime_ready([] { return true; });
    actions.set_unavailable("skrypty klienta nie odpowiadają");
    view = actions.view();
    CHECK_EQ(page_availability("world", in).reason, std::string("skrypty klienta nie odpowiadają"));
}

TEST(menu_with_a_silent_kt_out_stays_usable_and_never_reports_success) {
    SilentChannel lua;
    lua.cvar = true;  // the engine attached and kt_out exists, but Lua never answers
    PlayerFeatures toggles(lua, [] { return true; });
    ScriptGameActions actions(lua, toggles, [] { return true; }, [] { return 0.0; });
    actions.set_unavailable("");
    CHECK_EQ(actions.submit({ActionKind::Heal, 0, 0, 0, false, {}}), std::string());
    actions.on_main_tick(1.0);
    CHECK(lua.calls > 0);  // the action really went to the (silent) script channel
    GameActionsView view = actions.view();
    MenuInputs in;
    in.actions = &view;
    check_every_page_explains(in);
    CHECK(page_availability("survival", in).available);  // the menu does not lock up over one silent reply
    const ActionNote& note = view.note(ActionKind::Heal);
    CHECK(note.outcome != ActionOutcome::Done);  // no reply = never shown as done
    CHECK(!note.text.empty());
}

TEST(menu_in_kcdmp_without_companion_turns_esp_off_with_a_reason) {
    GameActionsView view;
    view.multiplayer = true;
    view.reason = "companion serwera nie odpowiada";
    MenuInputs in;
    in.multiplayer = true;
    in.actions = &view;
    in.esp_provider = true;  // even a provider that would answer: no ESP in a KCD:MP session (D7)
    check_every_page_explains(in);
    const PageAvailability esp = page_availability("esp", in);
    CHECK(!esp.available);
    CHECK(esp.reason.find("KCD:MP") != std::string::npos);
    CHECK(page_availability("status", in).available);  // server status lives on the Status page now (UNIFY-1)
    CHECK_EQ(page_availability("survival", in).reason, std::string("companion serwera nie odpowiada"));
}

TEST(menu_never_shows_an_empty_reason) {
    GameActionsView view;  // unavailable, and the provider forgot to say why
    MenuInputs in;
    in.actions = &view;
    in.esp_provider = true;
    in.esp_reason = "lista encji jeszcze niegotowa";
    in.items = true;
    in.catalog.state = items::RepoState::Failed;  // no message either
    check_every_page_explains(in);
    CHECK_EQ(page_availability("survival", in).reason, std::string("gra nie odpowiada"));
    CHECK_EQ(page_availability("items", in).reason, std::string("katalog przedmiotów nie wczytał się z plików gry"));
    CHECK_EQ(page_availability("esp", in).reason, std::string("lista encji jeszcze niegotowa"));
}

// UI-1: an ESP row greyed out on the ESP page is greyed out on every page it appears on (favourites, search,
// the herbs card on Przetrwanie) - and the crosshair, which is drawn locally, is not.
TEST(menu_knows_which_options_need_the_esp_provider) {
    for (const char* id : {"esp.enabled", "esp.max_distance", "esp.enemy.colour", "loot.enabled", "loot.herbs.colour", "herbs.enabled",
                           "herbs.range", "herb.hide.some-id"})
        CHECK(option_needs_esp(id));
    for (const char* id : {"cross.enabled", "cross.style", "cross.colour", "ui.menu_key", "ui.theme", "player.god_mode", "heal", ""})
        CHECK(!option_needs_esp(id));
    // every option the ESP page lists, except the crosshair, needs it
    for (const std::string& id : find_page("esp").ids) CHECK(option_needs_esp(id) == (id.rfind("cross.", 0) != 0));
}

// UI-2: every id drawn as a card (menu_cards) and every id a page declares (pages().ids) resolves to a
// toggle, action or option. A mistyped id - the "sword.max_weapon_skills" bug that drew an empty
// "Umiejętności" card with no button - is a named failure here, never a silent empty card.
TEST(every_card_and_page_id_resolves) {
    for (const MenuCard& card : menu_cards())
        for (const std::string& id : card.ids)
            if (!resolves(id)) kt_test::fail(__FILE__, __LINE__, std::string("card ") + card.page + "/" + card.title + ": unknown id " + id);
    for (const Page& p : pages())
        for (const std::string& id : p.ids)
            if (!resolves(id)) kt_test::fail(__FILE__, __LINE__, std::string("page ") + p.id + ": unknown id " + id);
}

// UI-2: the sword page's "Umiejętności" card really holds the "max it out" action, so its button is drawn.
TEST(sword_skills_card_holds_the_max_weapon_skills_action) {
    const std::vector<std::string>& ids = card_ids("sword", "Umiejętności");
    CHECK(ids == std::vector<std::string>{action_id(ActionKind::MaxWeaponSkills)});
    ActionKind k;
    CHECK(find_action(action_id(ActionKind::MaxWeaponSkills), k) && k == ActionKind::MaxWeaponSkills);
}

TEST(menu_with_everything_working_has_every_page_available) {
    GameActionsView view;
    view.available = true;
    MenuInputs in;
    in.actions = &view;
    in.esp_provider = true;
    in.items = true;
    in.catalog.state = items::RepoState::Ready;
    for (const Page& p : pages()) CHECK(page_availability(p.id, in).available);
}
