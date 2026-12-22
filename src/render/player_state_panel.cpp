#include "render/player_state_panel.hpp"

#include <imgui.h>

namespace kt::render {

void draw_player_state_panel(const PlayerState& state) {
    ImGui::Begin("KCD2Trainer-V2 - Player State (Single Player)");
    if (state.available) {
        ImGui::Text("Health:  %.1f", state.health);
        ImGui::Text("Stamina: %.1f", state.stamina);
    } else {
        // Honest unavailable/error status - never a fabricated or last-known-good number (Stage
        // 2B rule: "nie wyświetlaj wymyślonych ani przykładowych statystyk jako rzeczywistych
        // wartości postaci").
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.0f, 1.0f), "Unavailable");
        ImGui::TextWrapped("%s", state.error.empty() ? "(no reason given)" : state.error.c_str());
    }
    ImGui::End();
}

}  // namespace kt::render
