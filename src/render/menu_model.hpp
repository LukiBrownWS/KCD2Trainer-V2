// The menu's pages and, for each, whether it can be used now and why not - without ImGui, so it is
// unit tested with stand-in providers. The window (main_window.cpp) draws the reason at the top of a
// page that is unavailable. Missing providers are a normal state: no Lua answer, no companion, no
// KCD:MP session, no item catalogue - none of them stops the menu from opening.
#pragma once
#include <string>
#include <vector>

#include "catalog/item_catalog.hpp"
#include "contracts/game_actions.hpp"

namespace kt::render {

struct Page {
    const char* id;
    const char* group;
    const char* label;
    const char* subtitle;
    std::vector<std::string> ids;  // for the counter, the search and Reset
    bool columns;                  // rows and cards; false = the page draws itself over the whole area
};

const std::vector<Page>& pages();
const Page& find_page(const std::string& id);  // unknown id = the ESP page

// A card on a column page, with the exact option / toggle / action ids it holds. This is the single source
// of truth for those ids, shared by the window (main_window draw_page / draw_esp_page) and the test that
// checks every card id resolves to a toggle, action or option (UI-2) - so a mistyped id (the empty "Walka
// mieczem" card bug) is a test failure, never a silent empty card. Pages that draw themselves without id
// cards (survival, world, items, status, the attribute/skill cards of progress) are not listed here.
struct MenuCard {
    const char* page;
    const char* title;
    std::vector<std::string> ids;
};
const std::vector<MenuCard>& menu_cards();
// The ids of the card (page, title); an empty, never-null vector when there is no such card.
const std::vector<std::string>& card_ids(const char* page, const char* title);

// What the window knows about its providers this frame. Everything may be missing.
struct MenuInputs {
    bool multiplayer = false;                 // a KCD:MP session
    const GameActionsView* actions = nullptr;  // null = the player/world service is not built (yet)
    bool esp_provider = false;
    std::string esp_reason;                   // the ESP provider's own "" / why not
    bool items = false;                       // the item browser exists
    items::RepoStatus catalog;                // its catalogue's state
};

struct PageAvailability {
    bool available = false;
    std::string reason;  // non-empty whenever !available
};

PageAvailability page_availability(const std::string& page_id, const MenuInputs& in);

// The options that only mean something while the ESP provider works (ESP, loot markers, herbs from afar), on
// whichever page they are drawn: they are greyed out, with "niedostępne", when the "esp" page is unavailable.
// The crosshair is drawn locally and does not need it.
bool option_needs_esp(const std::string& option_id);

}  // namespace kt::render
