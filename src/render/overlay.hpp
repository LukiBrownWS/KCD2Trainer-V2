// What is drawn over the game with or without the menu: ESP, crosshair, quick bar, the last message.
#pragma once
#include <cstdint>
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

// The crosshair the overlay draws, resolved from the options: where, how big, how thick, which style and
// colour. Pure: no ImGui, no game access, so the geometry can be tested on its own. The centre is the
// screen centre shifted by cross.offset_x / cross.offset_y (already clamped by LiveOptions). visible is
// cross.enabled; when it is false nothing is drawn.
struct CrosshairGeometry {
    bool visible = false;
    double cx = 0, cy = 0;    // centre on screen (screen centre + offset)
    double size = 0;          // radius / half-length in px
    double thickness = 0;     // line / ring thickness in px (cross and ring styles)
    int style = 0;            // 0 cross, 1 dot, 2 ring
    std::uint32_t colour = 0;  // 0xRRGGBB
};
CrosshairGeometry crosshair_geometry(const LiveOptions& o, double width, double height);

void draw_crosshair(const LiveOptions& o);
void draw_quick_bar(const LiveOptions& o, const GameActionsView& v);

}  // namespace kt::render
