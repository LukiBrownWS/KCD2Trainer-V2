#include "render/mp_panel.hpp"

#include <imgui.h>

#include "render/mp_panel_model.hpp"
#include "render/ui_common.hpp"

namespace kt::render {

void draw_multiplayer_panel(const MultiplayerState& state) {
    for (const PanelLine& line : build_mp_panel(state)) {
        switch (line.kind) {
            case PanelLine::Kind::Heading: ImGui::SeparatorText(line.text.c_str()); break;
            case PanelLine::Kind::Text: ImGui::TextUnformatted(line.text.c_str()); break;
            case PanelLine::Kind::Unavailable: ImGui::TextColored(kOrange, "%s", line.text.c_str()); break;
            case PanelLine::Kind::Reason: ImGui::TextWrapped("%s", line.text.c_str()); break;
            case PanelLine::Kind::Note:
                ImGui::Spacing();
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("%s", line.text.c_str());
                ImGui::PopStyleColor();
                break;
        }
    }
}

}  // namespace kt::render
