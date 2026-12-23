// Turns the scanner's list into what the overlay draws. Pure: no ImGui, no game access.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "config/options.hpp"
#include "engine/esp_scan.hpp"

namespace kt::render {

EspRequest esp_request(const LiveOptions& o);  // what the current options need from the game

struct EspMark {
    double x = 0, y = 0;                    // where the text goes: below the box / at the point
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // the box, when has_box
    bool has_box = false, snapline = false, dim = false;
    std::uint32_t colour = 0;  // 0xRRGGBB
    std::string text;
    std::string warning;  // drawn in red after the text
};
// item_name: class GUID -> name shown to the player ("" = unknown).
std::vector<EspMark> build_esp_marks(const EspFrame& frame, const LiveOptions& o, double width, double height,
                                     const std::function<std::string(const std::string&)>& item_name);

}  // namespace kt::render
