#include "render/mp_panel.hpp"

#include <imgui.h>

#include "render/mp_panel_model.hpp"

namespace kt::render {

void draw_multiplayer_panel(const MultiplayerState& state) {
    ImGui::Begin("KCD2Trainer-V2 - Multiplayer (KCD:MP)");
    const ImVec4 orange(1.0f, 0.65f, 0.0f, 1.0f);
    int id = 0;
    for (const PanelLine& line : build_mp_panel(state)) {
        switch (line.kind) {
            case PanelLine::Kind::Heading: ImGui::SeparatorText(line.text.c_str()); break;
            case PanelLine::Kind::Text: ImGui::TextUnformatted(line.text.c_str()); break;
            case PanelLine::Kind::Unavailable: ImGui::TextColored(orange, "%s", line.text.c_str()); break;
            case PanelLine::Kind::Reason: ImGui::TextWrapped("%s", line.text.c_str()); break;
            case PanelLine::Kind::LinkCode:
                ImGui::TextUnformatted("Link command:");
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0.6f, 0.9f, 1.0f, 1.0f), "%s", line.text.c_str());
                ImGui::SameLine();
                ImGui::PushID(id++);
                if (ImGui::SmallButton("Copy")) ImGui::SetClipboardText(line.text.c_str());
                ImGui::PopID();
                break;
            case PanelLine::Kind::Note:
                ImGui::Spacing();
                ImGui::TextDisabled("%s", line.text.c_str());
                break;
        }
    }
    ImGui::End();
}

}  // namespace kt::render
