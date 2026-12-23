// The cards with live values, attributes and skills. Only reads IGameActions::view() and queues
// actions on it (no game access) - the same code for Single Player and KCD:MP.
#pragma once
#include <array>
#include <string>

#include "contracts/game_actions.hpp"

namespace kt::render {

struct PlayerTabState {
    float health = 100, stamina = 100, energy = 100, nourishment = 100;
    std::array<int, kStatCount> stats;
    std::array<int, kSkillCount> skills;
    int raise_to = kMaxLevel;
    std::string error;
    PlayerTabState() {
        stats.fill(kMaxLevel);
        skills.fill(kMaxLevel);
    }
};
struct RowContext;
void draw_values_card(RowContext& c, PlayerTabState& ui);
void draw_attributes_card(RowContext& c, PlayerTabState& ui);
void draw_skills_card(RowContext& c, PlayerTabState& ui);

}  // namespace kt::render
