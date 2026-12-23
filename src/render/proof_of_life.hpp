// The renderer's own lines in the "Status" tab: its real status, not a hard-coded "OK".
#pragma once

#include <cstdint>

#include "render/renderer.hpp"

namespace kt::render {

// Must be called between ImGui::NewFrame() and ImGui::Render(), inside a window.
void draw_proof_of_life(std::uint64_t frame_count, RendererStatus status);

}  // namespace kt::render
