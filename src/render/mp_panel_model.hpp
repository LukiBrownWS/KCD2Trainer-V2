// The multiplayer availability models, as plain data - so every "Unavailable" reason is unit-testable
// without ImGui. UI-3 removed the on-screen session panel; what stays here is the availability logic the
// item browser and the function list rely on.
#pragma once
#include <string>
#include <vector>

#include "contracts/item_grant.hpp"
#include "contracts/multiplayer_state.hpp"
#include "catalog/item_catalog.hpp"
#include "render/status_label.hpp"

namespace kt::render {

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
