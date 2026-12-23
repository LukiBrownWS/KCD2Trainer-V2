// What is drawn over the game with or without the menu: ESP, crosshair, quick bar, the last message.
#pragma once
#include <functional>
#include <string>

#include "render/esp_view.hpp"
#include "render/hotkeys.hpp"

namespace kt::render {

// Draws the marks and returns how many were drawn.
std::size_t draw_esp(const EspFrame& frame, const LiveOptions& o,
                     const std::function<std::string(const std::string&)>& item_name);
// The ESP status line (esp_status_text) in the top left corner; nothing for "".
void draw_esp_status(const std::string& text);
void draw_crosshair(const LiveOptions& o);
void draw_quick_bar(const LiveOptions& o, const GameActionsView& v);

}  // namespace kt::render
