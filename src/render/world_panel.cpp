#include "render/world_panel.hpp"

#include "render/ui_common.hpp"
#include "render/ui_widgets.hpp"

namespace kt::render {
namespace {

// A button for one action, disabled when the mode does not have it, with its last result next to it.
void action_button(IGameActions& actions, const GameActionsView& v, WorldTabState& ui, const char* label, const GameAction& a) {
    ImGui::BeginDisabled(!v.available || !v.supports(a.kind));
    if (ImGui::Button(label)) ui.error = actions.submit(a);
    ImGui::EndDisabled();
}
void note_line(const GameActionsView& v, ActionKind k) {
    if (v.note(k).outcome != ActionOutcome::None) draw_note(v.note(k));
}

void draw_teleport(IGameActions& actions, const GameActionsView& v, SettingsStore* settings, WorldTabState& ui) {
    const GameStateSnapshot& s = v.state;
    if (s.x && s.y && s.z) {
        ImGui::Text("Pozycja: %.1f, %.1f, %.1f", *s.x, *s.y, *s.z);
        ImGui::SameLine();
        if (ImGui::SmallButton("Wpisz bieżącą")) {
            ui.x = *s.x;
            ui.y = *s.y;
            ui.z = *s.z;
        }
    } else {
        ImGui::TextUnformatted("Pozycja: –");
    }
    ImGui::SetNextItemWidth(110);
    ImGui::InputDouble("X", &ui.x, 0, 0, "%.1f");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110);
    ImGui::InputDouble("Y", &ui.y, 0, 0, "%.1f");
    ImGui::SameLine();
    ImGui::BeginDisabled(ui.on_ground);
    ImGui::SetNextItemWidth(110);
    ImGui::InputDouble("Z", &ui.z, 0, 0, "%.1f");
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::Checkbox("na ziemi", &ui.on_ground);
    ImGui::SameLine();
    action_button(actions, v, ui, "Teleportuj", {ActionKind::TeleportTo, ui.x, ui.y, ui.z, !ui.on_ground, {}});
    ImGui::SetNextItemWidth(110);
    ImGui::InputFloat("m", &ui.forward, 0, 0, "%.0f");
    ImGui::SameLine();
    action_button(actions, v, ui, "Teleportuj do przodu", {ActionKind::TeleportForward, ui.forward, 0, 0, false, {}});
    if (v.supports(ActionKind::TeleportMarker)) {
        ImGui::SameLine();
        action_button(actions, v, ui, "Teleportuj do znacznika na mapie", {ActionKind::TeleportMarker, 0, 0, 0, false, {}});
        if (s.marker_x && s.marker_y) ImGui::TextDisabled("Znacznik: %.0f, %.0f", *s.marker_x, *s.marker_y);
    }
    for (const ActionKind k : {ActionKind::TeleportTo, ActionKind::TeleportForward, ActionKind::TeleportMarker}) note_line(v, k);
    if (v.supports(ActionKind::Fly)) {
        bool fly = s.flying;
        if (ImGui::Checkbox("Latanie", &fly)) ui.error = actions.submit({ActionKind::Fly, fly ? 1.0 : 0.0, 0, 0, false, {}});
        note_line(v, ActionKind::Fly);
    }

    if (!settings) return;
    const Settings cfg = settings->get();
    ImGui::SetNextItemWidth(240);
    ImGui::InputTextWithHint("##place", "Nazwa miejsca", ui.place_name, sizeof(ui.place_name));
    ImGui::SameLine();
    ImGui::BeginDisabled(!ui.place_name[0] || !s.x || !s.y || !s.z);
    if (ImGui::Button("Zapisz bieżące miejsce")) {
        const SavedPlace p{ui.place_name, *s.x, *s.y, *s.z};
        settings->update([&p](Settings& c) { c.places.push_back(p); });
        ui.place_name[0] = 0;
    }
    ImGui::EndDisabled();
    for (std::size_t i = 0; i < cfg.places.size(); ++i) {
        const SavedPlace& p = cfg.places[i];
        ImGui::PushID(static_cast<int>(i));
        action_button(actions, v, ui, "Teleportuj", {ActionKind::TeleportTo, p.x, p.y, p.z, true, {}});
        ImGui::SameLine();
        if (ImGui::Button("Usuń"))
            settings->update([i, &p](Settings& c) {
                if (i < c.places.size() && c.places[i] == p) c.places.erase(c.places.begin() + static_cast<std::ptrdiff_t>(i));
            });
        ImGui::SameLine();
        ImGui::Text("%s  (%.0f, %.0f, %.0f)", p.name.c_str(), p.x, p.y, p.z);
        ImGui::PopID();
    }
}

void draw_time(IGameActions& actions, const GameActionsView& v, WorldTabState& ui) {
    if (v.state.hour) {
        const int minutes = static_cast<int>(*v.state.hour * 60 + 0.5) % (24 * 60);
        ImGui::Text("Godzina: %02d:%02d", minutes / 60, minutes % 60);
    } else {
        ImGui::TextUnformatted("Godzina: –");
    }
    if (v.state.ratio) {
        ImGui::SameLine();
        ImGui::Text("   Tempo: %.1f%s", *v.state.ratio, *v.state.ratio == 0 ? " (czas zatrzymany)" : "");
    }
    ImGui::SetNextItemWidth(240);
    ImGui::SliderFloat("##hour", &ui.hour, 0, 23.75f, "%.2f h");
    ImGui::SameLine();
    action_button(actions, v, ui, "Ustaw godzinę", {ActionKind::SetHour, ui.hour, 0, 0, false, {}});
    ImGui::SetNextItemWidth(240);
    ImGui::InputFloat("##skip", &ui.skip, 1, 6, "%.1f h");
    ImGui::SameLine();
    action_button(actions, v, ui, "Przewiń czas", {ActionKind::SkipHours, ui.skip, 0, 0, false, {}});
    ImGui::SetNextItemWidth(240);
    ImGui::InputFloat("##ratio", &ui.ratio, 1, 15, "%.1f");
    ImGui::SameLine();
    action_button(actions, v, ui, "Ustaw tempo", {ActionKind::SetTimeRatio, ui.ratio, 0, 0, false, {}});
    ImGui::SameLine();
    action_button(actions, v, ui, "Zatrzymaj czas", {ActionKind::SetTimeRatio, 0, 0, 0, false, {}});
    ImGui::SameLine();
    action_button(actions, v, ui, "Normalne tempo", {ActionKind::SetTimeRatio, 15, 0, 0, false, {}});
    for (const ActionKind k : {ActionKind::SetHour, ActionKind::SkipHours, ActionKind::SetTimeRatio}) note_line(v, k);
}

void draw_weather(IGameActions& actions, const GameActionsView& v, WorldTabState& ui) {
    if (!v.state.weather.empty()) ImGui::Text("Teraz: %s", v.state.weather.c_str());
    if (v.state.rain) ImGui::Text("Deszcz: %.0f%%", *v.state.rain * 100);
    ImGui::SetNextItemWidth(320);
    if (ImGui::BeginCombo("##weather", kWeather[static_cast<std::size_t>(ui.weather)].label)) {
        for (int i = 0; i < kWeatherCount; ++i)
            if (ImGui::Selectable(kWeather[static_cast<std::size_t>(i)].label, i == ui.weather)) ui.weather = i;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100);
    ImGui::InputFloat("##blend", &ui.blend, 0, 0, "%.0f s");
    ImGui::SameLine();
    action_button(actions, v, ui, "Ustaw pogodę",
                  {ActionKind::SetWeather, ui.blend, 0, 0, false, kWeather[static_cast<std::size_t>(ui.weather)].id});
    note_line(v, ActionKind::SetWeather);
    ImGui::SetNextItemWidth(320);
    ImGui::SliderFloat("##rain", &ui.rain, 0, 1, "deszcz %.2f");
    ImGui::SameLine();
    action_button(actions, v, ui, "Ustaw deszcz", {ActionKind::SetRain, ui.rain, 0, 0, false, {}});
    ImGui::SameLine();
    action_button(actions, v, ui, "Deszcz zgodny z pogodą", {ActionKind::SetRain, -1, 0, 0, false, {}});
    note_line(v, ActionKind::SetRain);
}

}  // namespace

void draw_world_tab(RowContext& c, SettingsStore* settings, WorldTabState& ui) {
    if (!c.actions) return;
    if (!ui.error.empty()) coloured_text(kOrange, ui.error);
    // The controls of an unavailable service are greyed out; the card says so in one word (reason: Status page).
    if (begin_card("Teleportacja")) {
        if (!c.view.available) unavailable_note();
        draw_teleport(*c.actions, c.view, settings, ui);
    }
    end_card();
    if (begin_card("Czas")) {
        if (!c.view.available) unavailable_note();
        draw_time(*c.actions, c.view, ui);
    }
    end_card();
    if (begin_card("Pogoda")) {
        if (!c.view.available) unavailable_note();
        draw_weather(*c.actions, c.view, ui);
    }
    end_card();
    if (begin_card("Mapa i zapis")) {
        toggle_row(c, PlayerToggle::FastTravel);
        action_row(c, ActionKind::RevealMap, "", "Odkryj");
        action_row(c, ActionKind::SaveGame, "", "Zapisz");
    }
    end_card();
}

}  // namespace kt::render
