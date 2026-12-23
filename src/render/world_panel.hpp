// "Świat" tab: teleport, time, weather, map. Reads the frame's view and queues actions.
#pragma once
#include <string>

#include "config/settings.hpp"
#include "contracts/game_actions.hpp"

namespace kt::render {

struct WorldTabState {
    double x = 0, y = 0, z = 0;
    bool on_ground = true;
    float forward = 10;
    char place_name[64] = {};
    float hour = 12, skip = 1, ratio = 15, blend = 10, rain = 0.5f;
    int weather = 0;
    std::string error;
};
struct RowContext;
void draw_world_tab(RowContext& c, SettingsStore* settings, WorldTabState& ui);

}  // namespace kt::render
