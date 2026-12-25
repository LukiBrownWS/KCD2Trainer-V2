// What the "Multiplayer (KCD:MP)" panel shows, as plain data - so every line (and every honest
// "Unavailable" reason) is unit-testable without ImGui. mp_panel.cpp only draws these lines.
#pragma once
#include <string>
#include <vector>

#include "contracts/item_grant.hpp"
#include "contracts/multiplayer_state.hpp"
#include "catalog/item_catalog.hpp"
#include "render/status_label.hpp"

namespace kt::render {

struct PanelLine {
    // Unavailable: kUnavailableLabel, never a reason. Checking: the probe has not answered yet ("sprawdzam…").
    enum class Kind { Heading, Text, Unavailable, Checking, Note };
    Kind kind;
    std::string text;
};

std::vector<PanelLine> build_mp_panel(const MultiplayerState& state);

// Which multiplayer functions work on the current server, and why the others do not.
enum class Availability { Works, Checking, Unavailable };
const char* availability_label(Availability a);  // "działa" / "sprawdzam…" / kUnavailableLabel
struct MpFunction {
    std::string name;
    Availability state;
    std::string note;    // how it works, only when it does (never a reason)
    std::string reason;  // why not, unless it works: for the Status page, not for the function's own page
};
std::vector<MpFunction> build_mp_functions(const MultiplayerState& state, const GrantServiceView& grant,
                                           const items::RepoStatus& catalog);  // empty in Single Player

// Whether "add to inventory" can be used, in Single Player and in KCD:MP: what the Item Browser and the
// function list both say. reason: why not (the Status page shows it); note: how it works.
struct GrantAvailability {
    Availability state = Availability::Unavailable;
    std::string reason, note;
};
GrantAvailability grant_availability(const GrantServiceView& grant);

// The "My inventory" tab: Works = the list can be drawn; Checking = no answer yet; Unavailable = the
// server's reason is on the Status page.
Availability own_inventory_availability(const MultiplayerState& state);

}  // namespace kt::render
