// Stage 2A Task 8: a small, visible ImGui window the renderer draws while its menu toggle is open.
// It exists so the real-game test (Task 10) has something concrete to see over the game's own frame,
// and it reports the renderer's real status rather than a hard-coded "OK".
#pragma once

#include <cstdint>

#include "render/renderer.hpp"

namespace kt::render {

// Must be called between ImGui::NewFrame() and ImGui::Render(), from inside Dx12Renderer::draw_frame().
void draw_proof_of_life(std::uint64_t frame_count, RendererStatus status);

}  // namespace kt::render
