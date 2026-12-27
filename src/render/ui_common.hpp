// Small drawing helpers shared by the tabs of the main window.
#pragma once
#include <imgui.h>

#include <string>

#include "contracts/game_actions.hpp"
#include "contracts/item_grant.hpp"

namespace kt::render {

// Changed by apply_theme() only (a light window needs darker ones).
inline ImVec4 kOrange(1.0f, 0.65f, 0.0f, 1.0f);
inline const ImVec4 kAccent(0.95f, 0.45f, 0.13f, 1.0f);
inline ImVec4 kGrey(0.6f, 0.6f, 0.6f, 1.0f);
inline ImVec4 kGreen(0.4f, 1.0f, 0.4f, 1.0f);
inline ImVec4 kRed(1.0f, 0.35f, 0.35f, 1.0f);
inline ImVec4 kBlue(0.6f, 0.9f, 1.0f, 1.0f);

// One line of text (or wrapped, inside PushTextWrapPos) in another size; the normal one when Segoe UI is missing.
inline void sized_text(int font, const char* text) {
    const auto& fonts = ImGui::GetIO().Fonts->Fonts;
    const bool have = font < fonts.Size;
    if (have) ImGui::PushFont(fonts[font]);
    ImGui::TextUnformatted(text);
    if (have) ImGui::PopFont();
}
inline void small_text(const char* text) { sized_text(1, text); }
inline void title_text(const char* text) { sized_text(2, text); }

inline void coloured_text(const ImVec4& colour, const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

// The result of an action, exactly as the game / server reported it.
inline void draw_note(const ActionNote& n) {
    if (n.outcome == ActionOutcome::None) return;
    const ImVec4& c = n.outcome == ActionOutcome::Done     ? kGreen
                      : n.outcome == ActionOutcome::Sent   ? kBlue
                      : n.outcome == ActionOutcome::Failed ? kOrange
                                                           : kGrey;
    coloured_text(c, n.text);
}

// STATE-1: the colour of a measured feature state. Active is the only green - a toggle is green only once a
// read confirmed its effect, never just because it is switched on.
inline ImVec4 feature_state_colour(FeatureState s) {
    switch (s) {
        case FeatureState::Active: return kGreen;
        case FeatureState::Error: return kOrange;
        case FeatureState::Pending:
        case FeatureState::Sent: return kBlue;
        default: return kGrey;
    }
}

inline ImVec4 grant_colour(GrantState s) {
    switch (s) {
        case GrantState::Granted: return kGreen;
        case GrantState::Unknown: return kRed;
        case GrantState::Refused:
        case GrantState::GrantedUnconfirmed:
        case GrantState::NotDelivered: return kOrange;
        default: return ImVec4(0.8f, 0.8f, 0.8f, 1.0f);
    }
}

// Shared top of the Player and World tabs. False = nothing to draw below. An unavailable service draws
// nothing here: its rows are greyed out and say "niedostępne" themselves, the reason is on the Status page.
inline bool draw_actions_header(const GameActionsView& v) {
    if (!v.available) return false;
    if (v.waiting) coloured_text(kOrange, "Czekam na postać – wczytaj zapis.");
    return true;
}

}  // namespace kt::render
