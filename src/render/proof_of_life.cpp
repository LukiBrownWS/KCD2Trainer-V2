#include "render/proof_of_life.hpp"

#include <imgui.h>

namespace kt::render {

void draw_proof_of_life(std::uint64_t frame_count, RendererStatus status) {
    const char* status_text = "NotImplemented";
    if (status == RendererStatus::Active) {
        status_text = "Active";
    } else if (status == RendererStatus::Error) {
        status_text = "Error";
    }

    ImGui::Begin("KCD2Trainer-V2 - Stage 2A");
    ImGui::Text("D3D12 renderer: %s", status_text);
    ImGui::Text("Frames presented since last (re)init: %llu", static_cast<unsigned long long>(frame_count));
    ImGui::Text("Press INSERT or ESC to close.");
    ImGui::End();
}

}  // namespace kt::render
