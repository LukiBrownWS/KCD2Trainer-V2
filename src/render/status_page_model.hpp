// UI-3: the Status page's whole content, as plain data. After UI-3 the Status page shows exactly three
// short lines and nothing else - the trainer's version, its state, and the current session - so the owner's
// removed diagnostics table, feature table, companion card, server data and player read cannot creep back.
// No ImGui here: the draw function just prints these lines one per row, which is what makes "exactly three
// lines" testable. `mp` is null outside a KCD:MP session.
#pragma once
#include <string>
#include <vector>

#include "contracts/multiplayer_state.hpp"
#include "render/renderer.hpp"

namespace kt::render {

std::vector<std::string> status_page_lines(const char* version, RendererStatus status, const MultiplayerState* mp);

}  // namespace kt::render
