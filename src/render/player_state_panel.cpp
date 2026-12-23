#include "render/player_state_panel.hpp"

#include <imgui.h>

namespace kt::render {

void draw_player_state_panel(const PlayerState& state) {
    ImGui::SeparatorText("Odczyt postaci (Single Player)");
    if (state.available) {
        ImGui::Text("Zdrowie: %.1f", state.health);
        ImGui::Text("Wytrzymałość: %.1f", state.stamina);
    } else {
        // Honest unavailable/error status - never a fabricated or last-known-good number (Stage
        // 2B rule: "nie wyświetlaj wymyślonych ani przykładowych statystyk jako rzeczywistych
        // wartości postaci").
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.0f, 1.0f), "Niedostępny");
        ImGui::TextWrapped("%s", state.error.empty() ? "(bez podanej przyczyny)" : state.error.c_str());
    }
}

}  // namespace kt::render
