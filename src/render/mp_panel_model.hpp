// What the "Multiplayer (KCD:MP)" panel shows, as plain data - so every line (and every honest
// "Unavailable" reason) is unit-testable without ImGui. mp_panel.cpp only draws these lines.
#pragma once
#include <string>
#include <vector>

#include "data/mp_poller.hpp"

namespace kt::render {

struct PanelLine {
    enum class Kind { Heading, Text, Unavailable, Reason, LinkCode, Note };
    Kind kind;
    std::string text;
};

std::vector<PanelLine> build_mp_panel(const MultiplayerState& state);

}  // namespace kt::render
