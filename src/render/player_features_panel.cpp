#include "render/player_features_panel.hpp"

#include <algorithm>
#include <cstdio>

#include "render/ui_common.hpp"
#include "render/ui_widgets.hpp"

namespace kt::render {
namespace {

void value_row(IGameActions& actions, const GameActionsView& v, PlayerTabState& ui, const char* label, ActionKind kind,
               const std::optional<double>& now, const std::optional<double>& max, float& wanted) {
    ImGui::PushID(static_cast<int>(kind));
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::TableSetColumnIndex(1);
    char text[48] = "–";
    float part = 0;
    if (now && max && *max > 0) {
        std::snprintf(text, sizeof(text), "%.0f / %.0f", *now, *max);
        part = static_cast<float>(std::clamp(*now / *max, 0.0, 1.0));
    } else if (now) {
        std::snprintf(text, sizeof(text), "%.0f", *now);
    }
    ImGui::ProgressBar(part, ImVec2(-1, 0), text);
    ImGui::TableSetColumnIndex(2);
    ImGui::BeginDisabled(!v.available || !v.supports(kind));
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 3);
    ImGui::InputFloat("##v", &wanted, 0, 0, "%.0f");
    ImGui::SameLine();
    if (ImGui::Button("Ustaw")) ui.error = actions.submit({kind, wanted, 0, 0, false, {}});
    ImGui::EndDisabled();
    ImGui::PopID();
}

template <std::size_t N>
void level_table(IGameActions& actions, const GameActionsView& v, PlayerTabState& ui, const char* id, ActionKind kind,
                 const std::array<NamedAttribute, N>& names, const std::array<int, N>& now, std::array<int, N>& wanted) {
    draw_note(v.note(kind));
    ImGui::BeginDisabled(!v.available || !v.supports(kind));
    for (std::size_t i = 0; i < N; ++i) {
        ImGui::PushID(id);
        ImGui::PushID(static_cast<int>(i));
        const std::string title = std::string(names[i].label) + "   " + (now[i] >= 0 ? std::to_string(now[i]) : "–");
        row_text(title.c_str(), "", 170);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
        ImGui::InputInt("##lvl", &wanted[i]);
        wanted[i] = std::clamp(wanted[i], 0, kMaxLevel);
        ImGui::SameLine();
        if (ImGui::Button("Ustaw")) ui.error = actions.submit({kind, static_cast<double>(wanted[i]), 0, 0, false, names[i].id});
        row_end();
        ImGui::PopID();
        ImGui::PopID();
    }
    ImGui::EndDisabled();
}

}  // namespace

void draw_values_card(RowContext& c, PlayerTabState& ui) {
    if (begin_card("Stan postaci") && c.actions) {
        const GameActionsView& v = c.view;
        if (!v.available) unavailable_note();  // greyed out below; the reason is on the Status page
        if (ImGui::BeginTable("values", 3, ImGuiTableFlags_SizingStretchProp)) {
            const float u = ImGui::GetFontSize() / 17.0f;
            ImGui::TableSetupColumn("n", ImGuiTableColumnFlags_WidthFixed, 100 * u);
            ImGui::TableSetupColumn("b", ImGuiTableColumnFlags_WidthStretch, 1);
            ImGui::TableSetupColumn("s", ImGuiTableColumnFlags_WidthFixed, 130 * u);
            const GameStateSnapshot& s = v.state;
            value_row(*c.actions, v, ui, "Zdrowie", ActionKind::SetHealth, s.health, s.max_health, ui.health);
            value_row(*c.actions, v, ui, "Wytrzymałość", ActionKind::SetStamina, s.stamina, s.max_stamina, ui.stamina);
            value_row(*c.actions, v, ui, "Energia", ActionKind::SetEnergy, s.energy, s.max_energy, ui.energy);
            value_row(*c.actions, v, ui, "Najedzenie", ActionKind::SetNourishment, s.nourishment, s.max_nourishment, ui.nourishment);
            ImGui::EndTable();
        }
        for (const ActionKind k : {ActionKind::SetHealth, ActionKind::SetStamina, ActionKind::SetEnergy, ActionKind::SetNourishment})
            draw_note(v.note(k));
    }
    end_card();
}

void draw_attributes_card(RowContext& c, PlayerTabState& ui) {
    if (begin_card("Atrybuty") && c.actions) {
        const GameActionsView& v = c.view;
        if (!v.available) unavailable_note();
        if (v.available && !v.can_lower_levels) ImGui::TextDisabled("Gra pozwala tylko podnosić poziomy.");
        level_table(*c.actions, v, ui, "stats", ActionKind::SetStat, kStats, v.state.stats, ui.stats);
        ImGui::BeginDisabled(!v.available || !v.supports(ActionKind::RaiseAll));
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.5f);
        ImGui::InputInt("##raise", &ui.raise_to);
        ui.raise_to = std::clamp(ui.raise_to, 1, kMaxLevel);
        ImGui::SameLine();
        if (ImGui::Button("Podnieś wszystko"))
            ui.error = c.actions->submit({ActionKind::RaiseAll, static_cast<double>(ui.raise_to), 0, 0, false, {}});
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextDisabled("atrybuty i umiejętności");
        draw_note(v.note(ActionKind::RaiseAll));
    }
    end_card();
}

void draw_skills_card(RowContext& c, PlayerTabState& ui) {
    if (begin_card("Umiejętności") && c.actions) {
        if (!c.view.available) unavailable_note();
        level_table(*c.actions, c.view, ui, "skills", ActionKind::SetSkill, kSkills, c.view.state.skills, ui.skills);
        // SP-4: unlock every perk from the game's own perk table (reads it in-engine, supplies no GUIDs).
        action_row(c, ActionKind::UnlockAllPerks, "Dodaje wszystkie atuty z tabeli perków gry", "Odblokuj");
    }
    end_card();
}

}  // namespace kt::render
