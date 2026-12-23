#include "render/proof_of_life.hpp"

#include <imgui.h>

namespace kt::render {

void draw_proof_of_life(std::uint64_t frame_count, RendererStatus status) {
    const char* status_text = "nieuruchomiony";
    if (status == RendererStatus::Active) {
        status_text = "działa";
    } else if (status == RendererStatus::Error) {
        status_text = "błąd";
    }

    ImGui::Text("Renderer D3D12: %s", status_text);
    ImGui::Text("Klatki od ostatniego uruchomienia renderera: %llu", static_cast<unsigned long long>(frame_count));
    ImGui::Text("INSERT albo ESC zamyka okno.");
}

}  // namespace kt::render
