// Stage 2B's first real feature: read-only lines (inside the caller's window) showing the player's live health and
// stamina. Pure presentation - never touches the game, the script system or the data source
// itself (see docs/DECISIONS.md: "no direct game-memory access inside an ImGui callback"). The
// caller (Dx12Renderer::draw_frame()) already fetched the PlayerState snapshot before calling in.
#pragma once

#include "contracts/data_source.hpp"

namespace kt::render {

// Must be called between ImGui::NewFrame() and ImGui::Render(), same contract as
// draw_proof_of_life() in this same file set.
void draw_player_state_panel(const PlayerState& state);

}  // namespace kt::render
