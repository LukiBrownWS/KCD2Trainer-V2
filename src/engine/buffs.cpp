#include "engine/buffs.hpp"

namespace kt {

const std::vector<const char*> kBleedingBuffs = {
    "0c903899-fcc9-4cf2-9ee3-1130ac08b0fc",   // bleeding
    "3e9b2099-d1e5-493d-8fe4-8de9ea9e9e8a",   // bleeding_thickblooded
    "ae48b141-6946-4714-9818-a253f81e792d"};  // heavy_bleeding
const std::vector<const char*> kInjuryBuffs = {
    "10fc25ca-c095-44c6-b88b-d54ad58ab0a6", "34f0885b-7287-4881-907f-f19751a5e831",   // left leg, left arm
    "37d59205-3782-446d-b32e-89a9f786725d", "738f8a07-c5fd-4687-9408-34ffb0bcd17e",   // torso, right leg
    "c48e48e2-ae85-4429-9dd6-4fb94c388001", "ce3737db-b0a3-459d-8d47-d58695d58be3",   // head, right arm
    "3d530e43-375f-4739-a6ee-3bbcf9292601", "83ef27f9-4ce2-4894-bd42-d2cc61a6f758"};  // injured_tag, ..._persistent
const std::vector<const char*> kPoisonBuffs = {
    "04218e40-e756-476b-914e-03d67a24e733",   // food_poison
    "aeef8e78-896a-4106-ab2f-62bec1d98378",   // food_poisoning
    "8544ebca-1e30-400c-b31c-2a1839f1cab8"};  // deadly_poison
const std::vector<const char*> kDrunkBuffs = {
    "690ed604-ebe9-448a-b87c-b9d1df82a527", "362c7a34-218d-46dd-a001-f46095cb091a",   // drunk, drunk_nonpersistent
    "ff92671b-2a82-4def-8d59-51627e0ecfc7", "7e252c71-5e41-472c-ad32-f223a664faab"};  // drunkenness, hangover
const std::vector<const char*> kAlcoholismBuffs = {
    "cd727cba-0507-4e97-bab9-ae4fe6d55d07",                                           // alcoholism, then levels 1-6
    "072de769-e653-4191-80e6-8c1fcd207d59", "26ddafa9-42ff-4416-bf7d-2d9aa4075ad0",
    "ccc546e2-5a5f-428b-8c79-5d7953218180", "529f69fb-3da9-4971-b128-4e4bf8c55fe6",
    "aa59e6c0-9233-4aab-8a6f-c1c02bd17924", "57095908-1351-40a3-b8c2-c3f8216b77ad"};
const std::vector<const char*> kOvereatingBuffs = {"e855944d-493e-4a25-b77c-005dcdf503fe"};
const std::vector<const char*> kPlagueBuffs = {
    "49cba93a-bf78-4457-ad28-e1c62b304f1a", "2889a407-27a8-40b0-874b-d056e2c67010", "00b17b49-762d-46d0-bdd7-19de7559aa3d"};

std::vector<const char*> all_ailment_buffs() {
    std::vector<const char*> all;
    for (const auto* g : {&kBleedingBuffs, &kInjuryBuffs, &kPoisonBuffs, &kOvereatingBuffs, &kPlagueBuffs})
        all.insert(all.end(), g->begin(), g->end());
    return all;
}

std::string lua_buff_list(const std::vector<const char*>& buffs) {
    std::string o = "{";
    for (const char* b : buffs) o += "'" + std::string(b) + "',";
    return o + "}";
}

}  // namespace kt
