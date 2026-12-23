// What the "Multiplayer (KCD:MP)" panel shows, as plain data - so every line (and every honest
// "Unavailable" reason) is unit-testable without ImGui. mp_panel.cpp only draws these lines.
#pragma once
#include <string>
#include <vector>

#include "contracts/item_grant.hpp"
#include "contracts/multiplayer_state.hpp"
#include "items/item_repository.hpp"

namespace kt::render {

struct PanelLine {
    enum class Kind { Heading, Text, Unavailable, Reason, LinkCode, Note };
    Kind kind;
    std::string text;
};

std::vector<PanelLine> build_mp_panel(const MultiplayerState& state);

// Which multiplayer functions work on the current server, and why the others do not.
enum class Availability { Works, Checking, Unavailable };
struct MpFunction {
    std::string name;
    Availability state;
    std::string note;  // why, unless it works
};
std::vector<MpFunction> build_mp_functions(const MultiplayerState& state, const GrantServiceView& grant,
                                           const items::RepoStatus& catalog);  // empty in Single Player

}  // namespace kt::render
