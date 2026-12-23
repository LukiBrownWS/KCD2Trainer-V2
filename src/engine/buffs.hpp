// GUIDs of the game's own status effects (Libs/Tables/rpg/buff*.xml), grouped by what the player calls them.
#pragma once
#include <string>
#include <vector>

namespace kt {

extern const std::vector<const char*> kBleedingBuffs, kInjuryBuffs, kPoisonBuffs, kDrunkBuffs, kAlcoholismBuffs,
    kOvereatingBuffs, kPlagueBuffs;

// Bleeding, injuries, poison, overeating and the plague - what "immune to ailments" keeps away.
std::vector<const char*> all_ailment_buffs();
std::string lua_buff_list(const std::vector<const char*>& buffs);  // {'guid','guid',}

}  // namespace kt
