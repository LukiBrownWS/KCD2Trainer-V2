// ImGui drawing of build_mp_panel()'s lines. Same contract as draw_player_state_panel(): called
// between NewFrame() and Render(), draws only the snapshot it was handed.
#pragma once
#include "data/mp_poller.hpp"

namespace kt::render {
void draw_multiplayer_panel(const MultiplayerState& state);
}
