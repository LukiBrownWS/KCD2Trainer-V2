// Stage 3: the UI font. ImGui's built-in font covers ASCII/Latin-1 only, so Polish/Czech item names
// (a-ogonek, l-stroke, ...) from the game's localization would render as '?'. Called once, right
// after ImGui::CreateContext(), before the backend builds the font atlas; falls back to the built-in
// font (logged) when the system font cannot be loaded.
#pragma once
struct ImGuiIO;
namespace kt::render {
void add_ui_font(ImGuiIO& io);
}
