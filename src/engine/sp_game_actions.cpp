#include "engine/sp_game_actions.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <vector>

#include "engine/buffs.hpp"

namespace kt {
namespace {

constexpr const char* kRevealMapPerk = "34e03c47-de53-482f-b3f5-555e7e36d70c";

std::string num(double v) {
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed, 4);
    return r.ec == std::errc() ? std::string(buf, r.ptr) : std::string("0");
}

// num(): "12.5" whatever the CRT locale says; everything a reply carries goes through it.
const char* kPrologue =
    "local function out(s) System.SetCVar('kt_out', s) end\n"
    "local p = player\n"
    "if type(p) ~= 'table' or p.id == nil or p.soul == nil then out('no_player') return end\n"
    "local s = p.soul\n"
    "local function num(v)\n"
    "  v = tonumber(v)\n"
    "  if v == nil then return '' end\n"
    "  return (string.gsub(string.format('%.2f', v), ',', '.'))\n"
    "end\n";

const char* kTeleportHelpers =
    "local function ground(x, y, from)\n"
    "  local g\n"
    "  pcall(function()\n"
    "    local hits = {}\n"
    "    local n = Physics.RayWorldIntersection({ x = x, y = y, z = from }, { x = 0, y = 0, z = -2000 }, 1, ent_all, p.id, nil, hits)\n"
    "    if n and n > 0 and hits[1] and tonumber(hits[1].dist) then g = from - tonumber(hits[1].dist) end\n"
    "  end)\n"
    "  local ok, t = pcall(System.GetTerrainElevation, { x = x, y = y, z = 0 })\n"
    "  t = ok and tonumber(t) or nil\n"
    "  if t and (g == nil or t > g) then g = t end\n"
    "  return g\n"
    "end\n"
    // on horseback the player sits on the horse and moving the player does nothing
    "local function ridden()\n"
    "  local ok, mounted = pcall(function() return p.human:IsMounted() end)\n"
    "  if not ok or not mounted or mounted == 0 then return p end\n"
    "  for _, e in pairs(System.GetEntitiesInSphere(p:GetWorldPos(), 4) or {}) do\n"
    "    local okr, rider = pcall(function() return e.horse and e.horse:HasRider() end)\n"
    "    if okr and rider and rider ~= 0 then return e end\n"
    "  end\n"
    "  return nil\n"
    "end\n"
    "local function place(x, y, z)\n"
    "  if z == nil then return fail('nie znaleziono podłoża w tym miejscu') end\n"
    "  local e = ridden()\n"
    "  if e == nil then return fail('jedziesz konno, ale nie znaleziono wierzchowca – zsiądź i spróbuj ponownie') end\n"
    "  e:SetWorldPos({ x = x, y = y, z = z })\n"
    "  local n = e:GetWorldPos()\n"
    "  local dx, dy = n.x - x, n.y - y\n"
    "  if dx * dx + dy * dy > 4 then return fail('gra nie przeniosła postaci') end\n"
    "  done('pozycja ' .. num(n.x) .. ', ' .. num(n.y) .. ', ' .. num(n.z))\n"
    "end\n";

// The player's own mount, found exactly as KCD2Trainer-SP does (player:GetHorseId -> System.GetEntity).
// Injected for the horse actions so each body can call horse(); needs no world scan, so no target ambiguity.
const char* kHorseHelpers =
    "local function horse()\n"
    "  if not (p.player and p.player.GetHorseId) then return nil end\n"
    "  local ok, id = pcall(p.player.GetHorseId, p.player)\n"
    "  if not ok or id == nil then return nil end\n"
    "  local oke, e = pcall(System.GetEntity, id)\n"
    "  if oke and type(e) == 'table' and e.soul then return e end\n"
    "  return nil\n"
    "end\n";

// state = the soul's name for it; limit = Lua expression of its maximum
std::string set_state(const char* state, const std::string& limit, double value) {
    return "local limit = " + limit +
           "\n"
           "local before = tonumber(s:GetState('" + state + "'))\n" +
           (std::string(state) == "health" ? "if before and before <= 0 then return fail('postać nie żyje') end\n" : "") +
           "local v = math.min(" + num(value) + ", limit)\n"
           "s:SetState('" + state + "', v)\n"
           "local now = tonumber(s:GetState('" + state + "'))\n"
           "if now and math.abs(now - v) <= 1 then done('teraz ' .. num(now) .. ' z ' .. num(limit))\n"
           "else fail('gra nie przyjęła wartości (teraz ' .. num(now) .. ')') end\n";
}

const char* kMaxHealth = "(function() local ok, v = pcall(function() return tonumber(p.actor:GetMaxHealth()) end) if ok and v and v > 0 then return v end return 100 end)()";
const char* kMaxStamina = "(function() local ok, v = pcall(function() return tonumber(s:GetDerivedStat('mst')) end) if ok and v and v > 0 then return v end return 100 end)()";

// GetStatLevel/GetSkillLevel return the EFFECTIVE level, which the character's current state (debuffs,
// encumbrance) can hold below the base level that AdvanceTo* actually sets - two attributes read the same
// lowered 28.9963 in the real game (SPFIX-1). SPFIX-2: the trainer does NOT read GetStatLevelRelative/
// GetSkillLevelRelative - those names are wh::rpgmodule::I_Soul reflection methods used by quest graphs
// (e.g. Quests/Final/Barbora/utils/rpg/getrelativeagilityininterval.xml), not confirmed Lua level getters,
// and "relative" may be a different scale. So the result classifies on the plain level only: a read at or
// above the target is done; a read that did not reach the target (even if it grew) is Sent, with the
// before/after and a note that the effective level is sometimes lowered by the character's state; a thrown
// call or an unknown name is a failure (the outer pcall / the nil read below). Every result names the
// attribute and the before/after.
std::string set_level(bool stat, const std::string& name, double level) {
    const std::string get = stat ? "GetStatLevel" : "GetSkillLevel", set = stat ? "AdvanceToStatLevel" : "AdvanceToSkillLevel";
    return "local nm = '" + name + "'\n"
           "local want = " + std::to_string(static_cast<int>(level)) + "\n"
           "local function eff() local ok, v = pcall(s." + get + ", s, nm) return ok and tonumber(v) or nil end\n"
           "local before = eff()\n"
           "if before == nil then return fail('gra nie zna: ' .. nm) end\n"
           // The game only ever raises a level; a target below the current read is refused (not a false
           // "done: 25 -> 25"). A target equal to the current read is already achieved - nothing to do.
           "if want < before then return fail('gra pozwala tylko podnosić poziom (teraz ' .. num(before) .. ')') end\n"
           "if want == before then return done(nm .. ': poziom ' .. num(before) .. ' już osiągnięty') end\n"
           "s:" + set + "(nm, want)\n"
           "local now = eff() or before\n"
           "if now >= want then done(nm .. ': ' .. num(before) .. ' → ' .. num(now))\n"
           "else sent(nm .. ': ' .. num(before) .. ' → ' .. num(now) .. ' (cel ' .. want .. '); poziom efektywny bywa obniżony stanem postaci') end\n";
}

template <class Table>
std::string lua_list(const Table& t) {
    std::string o = "{";
    for (const auto& e : t) o += "'" + std::string(e.id) + "',";
    return o + "}";
}

// SP-2 (ported from KCD2Trainer-SP lua/runtime/14_combat.lua, KT.look_target): the living actor closest
// to the view direction within `range` metres and a ~20 deg cone (cos >= 0.94). Leaves `best` (the entity)
// and `name` (its display name) set, or fail()s with a reason. The camera falls back to the player's own
// position and facing when the view camera is not available.
std::string look_target(double range) {
    return "local cpos, cdir\n"
           "local okp, cp = pcall(System.GetViewCameraPos)\n"
           "local okd, cd = pcall(System.GetViewCameraDir)\n"
           "if okp and okd and type(cp) == 'table' and type(cd) == 'table' then cpos, cdir = cp, cd\n"
           "else cpos, cdir = p:GetWorldPos(), p:GetWorldDir() end\n"
           "if type(cpos) ~= 'table' or type(cdir) ~= 'table' then return fail('nieznana pozycja kamery') end\n"
           "local dl = math.sqrt((cdir.x or 0) ^ 2 + (cdir.y or 0) ^ 2 + (cdir.z or 0) ^ 2)\n"
           "if dl <= 0 then return fail('nieznany kierunek patrzenia') end\n"
           "local me, best, best_cos = tostring(p.id), nil, nil\n"
           "for _, e in pairs(System.GetEntitiesInSphere(p:GetWorldPos(), " + num(range) + ") or {}) do\n"
           "  if type(e) == 'table' and e.soul and e.actor and e.id and tostring(e.id) ~= me then\n"
           "    local okh, h = pcall(e.soul.GetState, e.soul, 'health')\n"
           "    h = okh and tonumber(h) or nil\n"
           "    if h and h > 0 then\n"
           "      local okp2, ep = pcall(e.GetWorldPos, e)\n"
           "      if okp2 and type(ep) == 'table' then\n"
           "        local vx, vy, vz = ep.x - cpos.x, ep.y - cpos.y, (ep.z + 1.2) - cpos.z\n"
           "        local vl = math.sqrt(vx ^ 2 + vy ^ 2 + vz ^ 2)\n"
           "        if vl > 0 then\n"
           "          local c = (vx * cdir.x + vy * cdir.y + vz * cdir.z) / (vl * dl)\n"
           "          if c >= 0.94 and (best_cos == nil or c > best_cos) then best, best_cos = e, c end\n"
           "        end\n"
           "      end\n"
           "    end\n"
           "  end\n"
           "end\n"
           "if best == nil then return fail('brak celu – wyceluj w postać lub zwierzę') end\n"
           "local name = tostring(best.class or 'cel')\n"
           "pcall(function() local n = best:GetName() if type(n) == 'string' and n ~= '' then name = n end end)\n";
}

// The game does not say which effects are active, so the result is "sent", never "done".
std::string cure(const std::vector<const char*>& buffs, const std::string& extra) {
    return "local ok, bad = 0, nil\n"
           "for _, g in ipairs(" + lua_buff_list(buffs) + ") do\n"
           "  local fine, err = pcall(s.RemoveAllBuffsByGuid, s, g)\n"
           "  if fine then ok = ok + 1 else bad = err end\n"
           "end\n" + extra +
           "if ok == 0 then fail('gra odrzuciła usunięcie efektów: ' .. tostring(bad)) else sent('wysłano do gry – sprawdź ikony efektów') end\n";
}

std::string body(const GameAction& a) {
    switch (a.kind) {
        case ActionKind::SetHealth: return set_state("health", kMaxHealth, a.a);
        case ActionKind::SetStamina: return set_state("stamina", kMaxStamina, a.a);
        case ActionKind::SetEnergy: return set_state("exhaust", "100", a.a);
        case ActionKind::SetNourishment: return set_state("hunger", "100", a.a);
        case ActionKind::Heal:
            return "local mh, ms = " + std::string(kMaxHealth) + ", " + kMaxStamina +
                   "\n"
                   "if (tonumber(s:GetState('health')) or 0) <= 0 then return fail('postać nie żyje') end\n"
                   "s:SetState('health', mh)\ns:SetState('stamina', ms)\n"
                   "for part = 1, 6 do pcall(s.HealBleeding, s, 1, part) end\n"
                   "local h = tonumber(s:GetState('health')) or 0\n"
                   "if h >= mh - 1 then done('zdrowie ' .. num(h) .. ' z ' .. num(mh)) else fail('gra nie przyjęła wartości (zdrowie ' .. num(h) .. ')') end\n";
        case ActionKind::RestoreNeeds:
            return "s:SetState('hunger', 100)\ns:SetState('exhaust', 100)\n"
                   "local h, e = tonumber(s:GetState('hunger')) or 0, tonumber(s:GetState('exhaust')) or 0\n"
                   "if h >= 99 and e >= 99 then done('najedzenie ' .. num(h) .. ', energia ' .. num(e)) "
                   "else fail('gra nie przyjęła wartości (najedzenie ' .. num(h) .. ', energia ' .. num(e) .. ')') end\n";
        case ActionKind::SetStat: return set_level(true, a.text, a.a);
        case ActionKind::SetSkill: return set_level(false, a.text, a.a);
        // SPFIX-2: an attribute whose read did not reach the target is NOT counted as raised (the old else
        // branch did, turning the whole batch into a false "done"). It counts as unconfirmed; done comes only
        // when every read reached the target. A single stuck attribute makes the batch Sent, never Failed,
        // never a false done. Classified on the plain level only (no GetStat/SkillLevelRelative, see set_level).
        case ActionKind::RaiseAll:
            return "local want, raised, short, known = " + std::to_string(static_cast<int>(a.a)) +
                   ", 0, 0, 0\n"
                   "local function raise(names, get, set)\n"
                   "  for _, n in ipairs(names) do\n"
                   "    local ok, before = pcall(s[get], s, n)\n"
                   "    before = ok and tonumber(before) or nil\n"
                   "    if before then\n"
                   "      known = known + 1\n"
                   "      if before < want then\n"
                   "        pcall(s[set], s, n, want)\n"
                   "        local okn, now = pcall(s[get], s, n) now = okn and tonumber(now) or before\n"
                   "        if now >= want then raised = raised + 1 else short = short + 1 end\n"
                   "      end\n"
                   "    end\n"
                   "  end\n"
                   "end\n"
                   "raise(" + lua_list(kStats) + ", 'GetStatLevel', 'AdvanceToStatLevel')\n"
                   "raise(" + lua_list(kSkills) + ", 'GetSkillLevel', 'AdvanceToSkillLevel')\n"
                   "if known == 0 then fail('gra nie zna atrybutów ani umiejętności')\n"
                   "elseif short > 0 then sent('podniesiono: ' .. raised .. ', bez potwierdzenia: ' .. short .. ' – poziom efektywny bywa obniżony stanem postaci')\n"
                   "else done('podniesiono: ' .. raised) end\n";
        case ActionKind::TeleportTo:
            return "place(" + num(a.a) + ", " + num(a.b) + ", " +
                   (a.has_z ? num(a.c)
                            : "(function() local g = ground(" + num(a.a) + ", " + num(a.b) + ", 1000) return g and g + 0.2 end)()") +
                   ")\n";
        case ActionKind::TeleportForward:
            return "local pos, dir = p:GetWorldPos(), p:GetWorldDir()\n"
                   "local len = math.sqrt(dir.x * dir.x + dir.y * dir.y)\n"
                   "if len < 0.01 then return fail('nieznany kierunek patrzenia') end\n"
                   "local x, y = pos.x + dir.x / len * " + num(a.a) + ", pos.y + dir.y / len * " + num(a.a) + "\n"
                   "local g = ground(x, y, pos.z + 2.5)\n"
                   "place(x, y, g and g + 0.2 or pos.z)\n";
        case ActionKind::TeleportMarker:
            return "local m = KT2MAP and KT2MAP.marker\n"
                   "if not m then return fail('brak znacznika – postaw własny znacznik na mapie świata przy otwartym trenerze') end\n"
                   "local g = ground(m.x, m.y, 1000)\n"
                   "place(m.x, m.y, g and g + 0.2)\n";
        // the game's clock only moves forward
        case ActionKind::SetHour:
            return "local want = " + num(a.a) + " % 24\n"
                   "local delta = (want - tonumber(Calendar.GetWorldHourOfDay())) % 24\n"
                   "if delta > 1 / 60 then Calendar.SetWorldTime(tonumber(Calendar.GetWorldTime()) + math.floor(delta * 3600 + 0.5)) end\n"
                   "local now = tonumber(Calendar.GetWorldHourOfDay())\n"
                   "local off = math.abs(now - want)\n"
                   "if math.min(off, 24 - off) < 0.1 then done('jest godzina ' .. num(now)) else fail('gra nie zmieniła czasu (godzina ' .. num(now) .. ')') end\n";
        case ActionKind::SkipHours:
            return "local before = tonumber(Calendar.GetWorldTime())\n"
                   "local step = math.floor(" + num(a.a) + " * 3600 + 0.5)\n"
                   "Calendar.SetWorldTime(before + step)\n"
                   "if tonumber(Calendar.GetWorldTime()) - before >= step - 60 then done('jest godzina ' .. num(Calendar.GetWorldHourOfDay())) else fail('gra nie zmieniła czasu') end\n";
        case ActionKind::SetTimeRatio:
            return "Calendar.SetWorldTimeRatio(" + num(a.a) + ")\n"
                   "local now = tonumber(Calendar.GetWorldTimeRatio())\n"
                   "if now and math.abs(now - " + num(a.a) + ") < 0.5 then done('tempo ' .. num(now)) else fail('gra nie przyjęła tempa (teraz ' .. num(now) .. ')') end\n";
        case ActionKind::SetWeather:
            return "local ratio = tonumber(Calendar.GetWorldTimeRatio()) or 15\n"
                   "EnvironmentModule.BlendTimeOfDay('" + a.text + "', math.floor(" + num(a.a) + " * ratio), true)\n"
                   "sent('wysłano do gry – gra nie podaje nazwy bieżącej pogody')\n";
        case ActionKind::SetRain:
            return "System.SetCVar('wh_env_RainIntensityOverride', '" + num(a.a < 0 ? -1 : a.a) + "')\n"
                   "pcall(EnvironmentModule.RebuildClouds)\npcall(EnvironmentModule.ForceImmediateWeatherUpdate)\n"
                   "local now = tonumber(System.GetCVar('wh_env_RainIntensityOverride'))\n"
                   "if now and math.abs(now - " + num(a.a < 0 ? -1 : a.a) + ") < 0.02 then done('ustawiono') else fail('gra nie przyjęła wartości') end\n";
        case ActionKind::RevealMap:
            return "s:AddPerk('" + std::string(kRevealMapPerk) + "')\nsent('wysłano do gry – sprawdź mapę')\n";
        case ActionKind::SaveGame:
            return "Game.SaveGameViaResting()\nsent('zlecono zapis – sprawdź listę zapisów')\n";
        case ActionKind::Wash:
            return "p.actor:WashDirtAndBlood(1)\nlocal ok = pcall(p.actor.WashItems, p.actor, 1)\n"
                   "sent(ok and 'umyto postać i ubranie' or 'umyto postać, gra odrzuciła mycie ubrania')\n";
        // An item's health holds its quality and its condition (see sp_item_health): only the condition is
        // raised. The game has no Lua call for it, so the item is replaced; the old one goes only after the
        // new one is there.
        case ActionKind::RepairAll:
            return "local bands = { { 0, 1 }, { 0, 1 / 3, 1 }, { 0, 1 / 6, 0.5, 1 }, { 0, 0.1, 0.3, 0.6, 1 } }\n"
                   "local inv, todo, fixed, failed = p.inventory, {}, 0, 0\n"
                   "for _, h in pairs(inv:GetInventoryTable() or {}) do\n"
                   "  local ok, it = pcall(ItemManager.GetItem, h)\n"
                   "  local class = ok and type(it) == 'table' and string.lower(tostring(it.class)) or ''\n"
                   "  local b, hp = bands[KT2Q[class] or 0], ok and type(it) == 'table' and tonumber(it.health) or nil\n"
                   "  if b and hp then\n"
                   "    local top = 1\n"
                   "    for i = 2, #b do if hp <= b[i] + 0.000001 then top = b[i] break end end\n"
                   "    if hp < top - 0.005 then todo[#todo + 1] = { id = it.id or h, class = it.class, top = top, n = tonumber(it.amount) or 1 } end\n"
                   "  end\n"
                   "end\n"
                   "for _, t in ipairs(todo) do\n"
                   "  local ok, new = pcall(function()\n"
                   "    local before = tonumber(inv:GetCountOfClass(t.class))\n"
                   "    inv:CreateItem(t.class, t.top, t.n)\n"
                   "    return before ~= nil and tonumber(inv:GetCountOfClass(t.class)) == before + t.n\n"
                   "  end)\n"
                   "  if ok and new and pcall(inv.DeleteItem, inv, t.id, -1) then fixed = fixed + 1 else failed = failed + 1 end\n"
                   "end\n"
                   "if failed > 0 then fail('naprawiono: ' .. fixed .. ', nie udało się: ' .. failed .. ' – sprawdź ekwipunek')\n"
                   "elseif fixed == 0 then done('nic nie wymaga naprawy')\n"
                   "else done('naprawiono: ' .. fixed .. ' – to, co było założone, załóż ponownie') end\n";
        case ActionKind::StopBleeding:
            return cure(kBleedingBuffs, "for part = 1, 6 do pcall(s.HealBleeding, s, 1, part) end\n");
        case ActionKind::HealInjuries: return cure(kInjuryBuffs, "");
        case ActionKind::CurePoison: return cure(kPoisonBuffs, "");
        case ActionKind::SoberUp: return cure(kDrunkBuffs, "");
        case ActionKind::CureAlcoholism: return cure(kAlcoholismBuffs, "s:SetState('alcoholism', 0)\n");
        case ActionKind::RemoveOvereating: return cure(kOvereatingBuffs, "");
        case ActionKind::CurePlague: return cure(kPlagueBuffs, "");
        case ActionKind::CureAll: {
            std::vector<const char*> all = all_ailment_buffs();
            all.insert(all.end(), kDrunkBuffs.begin(), kDrunkBuffs.end());
            all.insert(all.end(), kAlcoholismBuffs.begin(), kAlcoholismBuffs.end());
            return cure(all, "for part = 1, 6 do pcall(s.HealBleeding, s, 1, part) end\ns:SetState('alcoholism', 0)\n");
        }
        // Sword combat (SP-1, ported from KCD2Trainer-SP lua/runtime/14_combat.lua): every melee-weapon
        // skill raised to the game's own skill cap (RPG.SkillCap, 30 if the game does not expose it).
        case ActionKind::MaxWeaponSkills:
            return "local cap = 30\n"
                   "pcall(function() local c = tonumber(RPG and RPG.SkillCap) if c and c > 0 then cap = c end end)\n"
                   "local names = { 'fencing', 'weapon_sword', 'heavy_weapons', 'weapon_large', 'weapon_unarmed', 'defense' }\n"
                   "local raised, short, known = 0, 0, 0\n"
                   "for _, n in ipairs(names) do\n"
                   "  local ok, before = pcall(s.GetSkillLevel, s, n)\n"
                   "  before = ok and tonumber(before) or nil\n"
                   "  if before then\n"
                   "    known = known + 1\n"
                   "    if before < cap then\n"
                   "      pcall(s.AdvanceToSkillLevel, s, n, cap)\n"
                   "      local okn, now = pcall(s.GetSkillLevel, s, n) now = okn and tonumber(now) or before\n"
                   "      if now >= cap then raised = raised + 1 else short = short + 1 end\n"
                   "    end\n"
                   "  end\n"
                   "end\n"
                   "if known == 0 then fail('gra nie zna umiejętności bojowych')\n"
                   "elseif short > 0 then sent('umiejętności bojowe: podniesiono ' .. raised .. ', bez potwierdzenia ' .. short .. ' – poziom efektywny bywa obniżony stanem postaci')\n"
                   "else done('umiejętności bojowe na ' .. cap .. ' (podniesiono ' .. raised .. ')') end\n";
        // Ranged combat (SP-2, ported from KCD2Trainer-SP lua/runtime/14_combat.lua): marksmanship raised
        // to the game's own skill cap (RPG.SkillCap, 30 if the game does not expose it).
        case ActionKind::MaxMarksmanship:
            return "local cap = 30\n"
                   "pcall(function() local c = tonumber(RPG and RPG.SkillCap) if c and c > 0 then cap = c end end)\n"
                   "local function eff() local ok, v = pcall(s.GetSkillLevel, s, 'marksmanship') return ok and tonumber(v) or nil end\n"
                   "local before = eff()\n"
                   "if before == nil then return fail('gra nie zna umiejętności strzelectwa') end\n"
                   "if before < cap then s:AdvanceToSkillLevel('marksmanship', cap) end\n"
                   "local now = eff() or before\n"
                   "if now >= cap then done('strzelectwo ' .. num(before) .. ' → ' .. num(now))\n"
                   "else sent('strzelectwo ' .. num(before) .. ' → ' .. num(now) .. ' (cel ' .. cap .. '); poziom efektywny bywa obniżony stanem postaci') end\n";
        // Activity skills (SP-5, ported from KCD2Trainer-SP lua/runtime/16_activities.lua activities.max_skill):
        // thievery, alchemy, craftsmanship and survival raised to the game's own skill cap (RPG.SkillCap, 30 if
        // the game does not expose it). Same read-raise-reread rule as MaxWeaponSkills.
        case ActionKind::MaxActivitySkills:
            return "local cap = 30\n"
                   "pcall(function() local c = tonumber(RPG and RPG.SkillCap) if c and c > 0 then cap = c end end)\n"
                   "local names = { 'thievery', 'alchemy', 'craftsmanship', 'survival' }\n"
                   "local raised, short, known = 0, 0, 0\n"
                   "for _, n in ipairs(names) do\n"
                   "  local ok, before = pcall(s.GetSkillLevel, s, n)\n"
                   "  before = ok and tonumber(before) or nil\n"
                   "  if before then\n"
                   "    known = known + 1\n"
                   "    if before < cap then\n"
                   "      pcall(s.AdvanceToSkillLevel, s, n, cap)\n"
                   "      local okn, now = pcall(s.GetSkillLevel, s, n) now = okn and tonumber(now) or before\n"
                   "      if now >= cap then raised = raised + 1 else short = short + 1 end\n"
                   "    end\n"
                   "  end\n"
                   "end\n"
                   "if known == 0 then fail('gra nie zna umiejętności zajęć')\n"
                   "elseif short > 0 then sent('umiejętności zajęć: podniesiono ' .. raised .. ', bez potwierdzenia ' .. short .. ' – poziom efektywny bywa obniżony stanem postaci')\n"
                   "else done('umiejętności zajęć na ' .. cap .. ' (podniesiono ' .. raised .. ')') end\n";
        // SP-6 (ported from KCD2Trainer-SP lua/runtime/12_world.lua world.quick_save). The game's own
        // Game.QuickSave(), distinct from SaveGame's Game.SaveGameViaResting(): it overwrites the quicksave
        // slot instead of creating a rest save. The game offers nothing to read back, so the result is "sent".
        case ActionKind::QuickSave:
            return "assert(Game and Game.QuickSave, 'gra nie udostępnia Game.QuickSave')\n"
                   "Game.QuickSave()\n"
                   "sent('zlecono szybki zapis – sprawdź listę zapisów')\n";
        // Horse (SP-7, ported from KCD2Trainer-SP lua/runtime/13_horse_dog.lua). Every one acts on the
        // player's own mount via horse(); no mount is a clean failure, never a silent no-op.
        case ActionKind::HorseHeal:
            return "local h = horse() if not h then return fail('nie znaleziono wierzchowca gracza') end\n"
                   "local mh = 100\n"
                   "pcall(function() if h.actor and h.actor.GetMaxHealth then local v = h.actor:GetMaxHealth() if tonumber(v) then mh = tonumber(v) end end end)\n"
                   "h.soul:SetState('health', mh)\n"
                   "local ms = 100 local okms, v = pcall(h.soul.GetDerivedStat, h.soul, 'mst') if okms and tonumber(v) then ms = tonumber(v) end\n"
                   "h.soul:SetState('stamina', ms)\n"
                   "local now = tonumber(h.soul:GetState('health')) or 0\n"
                   "if now >= mh - 1 then done('wierzchowiec wyleczony (zdrowie ' .. num(now) .. ')') else sent('wysłano leczenie wierzchowca') end\n";
        // Teleported to the ground three metres in front of the player (ground() from the teleport helpers).
        case ActionKind::HorseSummon:
            return "local h = horse() if not h then return fail('nie znaleziono wierzchowca gracza') end\n"
                   "local pos, dir = p:GetWorldPos(), p:GetWorldDir()\n"
                   "local len = math.sqrt(dir.x * dir.x + dir.y * dir.y) if len < 0.01 then len = 1 end\n"
                   "local x, y = pos.x + dir.x / len * 3, pos.y + dir.y / len * 3\n"
                   "local g = ground(x, y, pos.z + 2.5)\n"
                   "h:SetWorldPos({ x = x, y = y, z = g and g + 0.1 or pos.z })\n"
                   "local n = h:GetWorldPos() local dx, dy = n.x - x, n.y - y\n"
                   "if dx * dx + dy * dy < 4 then done('wierzchowiec przywołany') else fail('gra nie przeniosła wierzchowca') end\n";
        case ActionKind::HorseMount:
            return "local h = horse() if not h then return fail('nie znaleziono wierzchowca gracza') end\n"
                   "assert(p.human and p.human.Mount, 'gra nie udostępnia dosiadania (human:Mount)')\n"
                   "p.human:Mount(h.id)\n"
                   "sent('wysłano dosiadanie wierzchowca')\n";
        case ActionKind::HorseDismount:
            return "assert(p.human and p.human.ForceDismount, 'gra nie udostępnia zsiadania (human:ForceDismount)')\n"
                   "p.human:ForceDismount()\n"
                   "sent('wysłano zsiadanie z wierzchowca')\n";
        case ActionKind::HorseInventory:
            return "local h = horse() if not h then return fail('nie znaleziono wierzchowca gracza') end\n"
                   "assert(p.player and p.player.HorseInspect, 'gra nie udostępnia ekwipunku wierzchowca (player:HorseInspect)')\n"
                   "p.player:HorseInspect(h.id)\n"
                   "sent('otwarto ekwipunek wierzchowca')\n";
        case ActionKind::HorseMaxStats:
            return "local h = horse() if not h then return fail('nie znaleziono wierzchowca gracza') end\n"
                   "local cap = 30 pcall(function() if RPG and tonumber(RPG.StatCap) then cap = tonumber(RPG.StatCap) end end)\n"
                   "local n = 0 for _, st in ipairs({ 'str', 'agi', 'vit', 'cou' }) do if pcall(h.soul.SetStatLevel, h.soul, st, cap) then n = n + 1 end end\n"
                   "if n > 0 then done('podniesiono cechy wierzchowca: ' .. n .. ' (cap ' .. cap .. ')') else fail('gra odrzuciła zmianę cech wierzchowca') end\n";
        // Dog (SP-8, ported from KCD2Trainer-SP lua/runtime/13_horse_dog.lua). Both act through the player's own
        // dog API, so there is no world scan and no ambiguous target. The game offers nothing to read back, so
        // the result is "sent", never a false "done".
        case ActionKind::DogFeed:
            return "assert(p.player and p.player.FeedDog, 'gra nie udostępnia karmienia psa (player:FeedDog)')\n"
                   "p.player:FeedDog()\n"
                   "sent('wysłano karmienie psa')\n";
        case ActionKind::DogCancel:
            return "assert(p.player and p.player.CancelDogObjective, 'gra nie udostępnia odwołania psa (player:CancelDogObjective)')\n"
                   "p.player:CancelDogObjective()\n"
                   "sent('odwołano bieżące polecenie psa')\n";
        // Stolen goods (SP-9, ported from KCD2Trainer-SP lua/runtime/11_items.lua). Both walk only the
        // player's own inventory (inventory:GetInventoryTable) exactly as V1's each_inventory_item, and touch
        // an item only when ItemManager.GetItemOwner proves its owner is not the player (V1 owner_is_player):
        // no world scan, no ambiguous target. STATE-1 honesty: a per-item game refusal is counted and surfaced
        // as a failure, never swallowed.
        case ActionKind::ItemsOwnStolen:
            return "assert(type(ItemManager) == 'table' and ItemManager.GetItemOwner and ItemManager.SetItemOwner, "
                   "'gra nie udostępnia właściciela przedmiotów (ItemManager.GetItemOwner/SetItemOwner)')\n"
                   "assert(p.inventory and p.inventory.GetInventoryTable, 'gra nie udostępnia ekwipunku gracza')\n"
                   "local pid = (p.this and p.this.id) or p.id\n"
                   "local changed, failed = 0, 0\n"
                   "for _, h in pairs(p.inventory:GetInventoryTable() or {}) do\n"
                   "  local okI, it = pcall(ItemManager.GetItem, h)\n"
                   "  local id = (okI and type(it) == 'table' and it.id) or h\n"
                   "  local okO, owner = pcall(ItemManager.GetItemOwner, id)\n"
                   "  if okO and owner ~= nil and tostring(owner) ~= tostring(pid) then\n"
                   "    if pcall(ItemManager.SetItemOwner, id, pid, false) then changed = changed + 1 else failed = failed + 1 end\n"
                   "  end\n"
                   "end\n"
                   "if failed > 0 then fail('oznaczono jako swoje: ' .. changed .. ', nie udało się: ' .. failed)\n"
                   "elseif changed == 0 then done('brak kradzionych rzeczy w ekwipunku')\n"
                   "else done('oznaczono jako swoje: ' .. changed) end\n";
        case ActionKind::ItemsRemoveStolen:
            return "assert(type(ItemManager) == 'table' and ItemManager.GetItemOwner, "
                   "'gra nie udostępnia właściciela przedmiotów (ItemManager.GetItemOwner)')\n"
                   "assert(p.inventory and p.inventory.GetInventoryTable and p.inventory.DeleteItem, "
                   "'gra nie udostępnia ekwipunku gracza')\n"
                   "local pid = (p.this and p.this.id) or p.id\n"
                   "local todo = {}\n"
                   "for _, h in pairs(p.inventory:GetInventoryTable() or {}) do\n"
                   "  local okI, it = pcall(ItemManager.GetItem, h)\n"
                   "  local id = (okI and type(it) == 'table' and it.id) or h\n"
                   "  local okO, owner = pcall(ItemManager.GetItemOwner, id)\n"
                   "  if okO and owner ~= nil and tostring(owner) ~= tostring(pid) then todo[#todo + 1] = id end\n"
                   "end\n"
                   "local removed, failed = 0, 0\n"
                   "for _, id in ipairs(todo) do if pcall(p.inventory.DeleteItem, p.inventory, id, -1) then removed = removed + 1 else failed = failed + 1 end end\n"
                   "if failed > 0 then fail('usunięto kradzione: ' .. removed .. ', nie udało się: ' .. failed)\n"
                   "elseif removed == 0 then done('brak kradzionych rzeczy w ekwipunku')\n"
                   "else done('usunięto kradzione: ' .. removed) end\n";
        // The actor in the crosshair is dealt lethal damage; +1 over its current health so armour does not
        // leave it standing at 1.
        case ActionKind::KillTarget:
            return look_target(50) +
                   "local before = tonumber(best.soul:GetState('health')) or 100\n"
                   "best.soul:DealDamage(0, before + 1, p.id)\n"
                   "local now = tonumber(best.soul:GetState('health'))\n"
                   "if now and now <= 0 then done('cel pokonany: ' .. name)\n"
                   "else sent('zadano obrażenia celowi: ' .. name .. (now and ' (zdrowie ' .. num(now) .. ')' or '')) end\n";
        // Negative damage heals: the game caps it at the target's maximum health and stamina. STATE-1: "done"
        // means a confirming read saw the health actually rise; a target whose health did not move (already
        // full, or the heal had no effect) is only "sent", never a false "wyleczono".
        case ActionKind::HealTarget:
            return look_target(50) +
                   "local before = tonumber(best.soul:GetState('health')) or 0\n"
                   "best.soul:DealDamage(-100, -100, p.id)\n"
                   "local now = tonumber(best.soul:GetState('health'))\n"
                   "if now and now > before then done('wyleczono cel: ' .. name .. ' (zdrowie ' .. num(now) .. ')')\n"
                   "else sent('wysłano leczenie do celu: ' .. name .. (now and ' – zdrowie bez zmiany (' .. num(now) .. ')' or '')) end\n";
        // SP-4 (ported from KCD2Trainer-SP lua/runtime/10_player.lua). Clear the wanted level: the game's own
        // Game.SetWantedLevel. The game offers nothing to read back, so the result is "sent", never "done".
        case ActionKind::ClearWanted:
            return "assert(Game and Game.SetWantedLevel, 'gra nie udostępnia Game.SetWantedLevel')\n"
                   "Game.SetWantedLevel(0)\n"
                   "sent('wyczyszczono list gończy (poziom poszukiwania 0)')\n";
        // Super jump: an upward physics impulse scaled by the player's mass and the force (V1's player.impulse,
        // dir {0,0,1}). force 0 (a key bind with no value) uses the default 8. No read-back, so "sent".
        case ActionKind::SuperJump:
            return "local force = " + num(a.a) + "\nif force < 1 then force = 8 end\n"
                   "local mass = 80\n"
                   "pcall(function() local st = p:GetPhysicalStats() if type(st) == 'table' and tonumber(st.mass) then mass = tonumber(st.mass) end end)\n"
                   "p:AwakePhysics(1)\n"
                   "p:AddImpulse(-1, p:GetWorldPos(), { x = 0, y = 0, z = 1 }, mass * force)\n"
                   "sent('podrzucono postać w górę (siła ' .. num(force) .. ')')\n";
        // SP-4 (ported from KCD2Trainer-SP lua/runtime/10_player.lua player.unlock_all_perks). V1 reads the
        // game's own perk table through the Database global (Database.LoadTable/GetTableInfo/GetTableLine,
        // called without self exactly as KT.db_rows does) and AddPerk's every perk_id the player does not
        // have yet - no perk GUIDs are supplied by the trainer. STATE-1 honesty: a perk is counted as "done"
        // only when a re-read of HasPerk confirms it after AddPerk; one that AddPerk ran on but HasPerk could
        // not confirm is reported as sent, never a false success.
        case ActionKind::UnlockAllPerks:
            return "if type(Database) ~= 'table' or type(Database.LoadTable) ~= 'function' or "
                   "type(Database.GetTableInfo) ~= 'function' or type(Database.GetTableLine) ~= 'function' then "
                   "return fail('gra nie udostępnia bazy perków (Database.LoadTable/GetTableInfo/GetTableLine)') end\n"
                   "if not pcall(Database.LoadTable, 'perk') then return fail('gra nie wczytała tabeli perków') end\n"
                   "local okInfo, info = pcall(Database.GetTableInfo, 'perk')\n"
                   "local total = okInfo and type(info) == 'table' and tonumber(info.LineCount) or 0\n"
                   "if total <= 0 then return fail('tabela perków gry jest pusta lub niedostępna') end\n"
                   "local function truthy(v) return v == true or (tonumber(v) or 0) ~= 0 end\n"
                   "local had, added, sent_only = 0, 0, 0\n"
                   "for i = 0, total - 1 do\n"
                   "  local okLine, row = pcall(Database.GetTableLine, 'perk', i)\n"
                   "  local id = okLine and type(row) == 'table' and row.perk_id or nil\n"
                   "  if type(id) == 'string' and id ~= '' then\n"
                   "    local okHas, has = pcall(s.HasPerk, s, id)\n"
                   "    if okHas and truthy(has) then had = had + 1\n"
                   "    elseif pcall(s.AddPerk, s, id) then\n"
                   "      local okNow, now = pcall(s.HasPerk, s, id)\n"
                   "      if okNow and truthy(now) then added = added + 1 else sent_only = sent_only + 1 end\n"
                   "    end\n"
                   "  end\n"
                   "end\n"
                   "if added == 0 and sent_only == 0 then done('wszystkie atuty już odblokowane (' .. had .. ')')\n"
                   "elseif sent_only == 0 then done('odblokowano atutów: ' .. added .. ' (już miało: ' .. had .. ')')\n"
                   "else sent('wysłano odblokowanie atutów: ' .. (added + sent_only) .. ' (potwierdzono: ' .. added .. ', już miało: ' .. had .. ')') end\n";
        case ActionKind::Fly:
        case ActionKind::Count: break;
    }
    return "fail('ta funkcja jest niedostępna')\n";
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::size_t from = 0;
    for (;;) {
        const auto at = s.find(sep, from);
        out.push_back(s.substr(from, at == std::string::npos ? at : at - from));
        if (at == std::string::npos) return out;
        from = at + 1;
    }
}
std::optional<double> to_number(const std::string& s) {
    double v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (s.empty() || r.ec != std::errc() || r.ptr != s.data() + s.size() || !std::isfinite(v)) return std::nullopt;
    return v;
}
template <std::size_t N>
void levels(const std::string& s, std::array<int, N>& out) {
    const auto parts = split(s, '/');
    for (std::size_t i = 0; i < N && i < parts.size(); ++i)
        if (const auto v = to_number(parts[i])) out[i] = static_cast<int>(*v);
}

}  // namespace

std::string build_sp_action_chunk(const GameAction& a) {
    return std::string(kPrologue) +
           "local function done(t) out('done;' .. t) end\n"
           "local function sent(t) out('sent;' .. t) end\n"
           "local function fail(t) out('fail;' .. t) end\n" +
           (a.kind == ActionKind::TeleportTo || a.kind == ActionKind::TeleportForward || a.kind == ActionKind::TeleportMarker ||
                    a.kind == ActionKind::HorseSummon
                ? kTeleportHelpers
                : "") +
           (a.kind == ActionKind::HorseHeal || a.kind == ActionKind::HorseSummon || a.kind == ActionKind::HorseMount ||
                    a.kind == ActionKind::HorseDismount || a.kind == ActionKind::HorseInventory || a.kind == ActionKind::HorseMaxStats
                ? kHorseHelpers
                : "") +
           "out('started')\n"
           "local ok, err = pcall(function()\n" +
           body(a) +
           "end)\n"
           "if not ok then fail('gra zgłosiła błąd: ' .. tostring(err)) end\n";
}

std::string build_sp_repair_table_chunk(const RepairableItem* first, std::size_t count, bool start) {
    std::string c = start ? "KT2Q = {}\n" : "KT2Q = KT2Q or {}\n";
    c += "for g, q in string.gmatch('";
    for (std::size_t i = 0; i < count; ++i) {
        for (char ch : first[i].id) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || ch == '-') c += ch;
        }
        c += ":" + std::to_string(std::min(std::max(first[i].max_quality, 1), 4)) + ",";
    }
    return c + "', '([%x%-]+):(%d)') do KT2Q[g] = tonumber(q) end\nSystem.SetCVar('kt_out', 'loaded')\n";
}

std::string build_sp_state_chunk() {
    // The map reports its cursor when the player puts a marker on it: that point is the teleport target.
    return std::string(kPrologue) +
           "if KT2MAP == nil and UIAction and UIAction.RegisterElementListener then\n"
           "  KT2MAP = {}\n"
           "  function KT2MAP:OnElement(element, instance, event, args)\n"
           "    if type(args) ~= 'table' or args[0] ~= 'ui_apse_checkpoint_add' then return end\n"
           "    local okx, x = pcall(UIAction.CallFunction, 'ApseMap', instance, 'GetCurrentCursorPosX')\n"
           "    local oky, y = pcall(UIAction.CallFunction, 'ApseMap', instance, 'GetCurrentCursorPosY')\n"
           "    if okx and oky and tonumber(x) and tonumber(y) then KT2MAP.marker = { x = tonumber(x), y = tonumber(y) } end\n"
           "  end\n"
           "  pcall(UIAction.RegisterElementListener, KT2MAP, 'ApseMap', -1, '', 'OnElement')\n"
           "end\n"
           "local r = 'state'\n"
           "local function put(k, f) local ok, v = pcall(f) if ok then v = num(v) if v ~= '' then r = r .. ';' .. k .. '=' .. v end end end\n"
           "local function list(k, names, get)\n"
           "  local t = {}\n"
           "  for i, n in ipairs(names) do\n"
           "    local ok, v = pcall(s[get], s, n)\n"
           "    t[i] = ok and tonumber(v) and tostring(math.floor(tonumber(v))) or ''\n"
           "  end\n"
           "  r = r .. ';' .. k .. '=' .. table.concat(t, '/')\n"
           "end\n"
           "put('h', function() return s:GetState('health') end)\n"
           "put('mh', function() return p.actor:GetMaxHealth() end)\n"
           "put('s', function() return s:GetState('stamina') end)\n"
           "put('ms', function() return s:GetDerivedStat('mst') end)\n"
           "put('e', function() return s:GetState('exhaust') end)\n"
           "put('n', function() return s:GetState('hunger') end)\n"
           "pcall(function()\n"
           "  local w = p:GetWorldPos()\n"
           "  r = r .. ';x=' .. num(w.x) .. ';y=' .. num(w.y) .. ';z=' .. num(w.z)\n"
           "end)\n"
           "put('hour', function() return Calendar.GetWorldHourOfDay() end)\n"
           "put('ratio', function() return Calendar.GetWorldTimeRatio() end)\n"
           "put('rain', function() return EnvironmentModule.GetRainIntensity() end)\n"
           "if KT2MAP and KT2MAP.marker then r = r .. ';mx=' .. num(KT2MAP.marker.x) .. ';my=' .. num(KT2MAP.marker.y) end\n"
           "list('st', " + lua_list(kStats) + ", 'GetStatLevel')\n"
           "list('sk', " + lua_list(kSkills) + ", 'GetSkillLevel')\n"
           "out(r)\n";
}

bool parse_sp_state(const std::string& reply, GameStateSnapshot& out) {
    out = GameStateSnapshot{};
    if (reply != "state" && reply.compare(0, 6, "state;") != 0) return false;
    for (const std::string& part : split(reply, ';')) {
        const auto eq = part.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = part.substr(0, eq), v = part.substr(eq + 1);
        if (k == "st") levels(v, out.stats);
        else if (k == "sk") levels(v, out.skills);
        else if (const auto n = to_number(v)) {
            if (k == "h") out.health = n;
            else if (k == "mh") out.max_health = n;
            else if (k == "s") out.stamina = n;
            else if (k == "ms") out.max_stamina = n;
            else if (k == "e") out.energy = n;
            else if (k == "n") out.nourishment = n;
            else if (k == "x") out.x = n;
            else if (k == "y") out.y = n;
            else if (k == "z") out.z = n;
            else if (k == "hour") out.hour = n;
            else if (k == "ratio") out.ratio = n;
            else if (k == "rain") out.rain = n;
            else if (k == "mx") out.marker_x = n;
            else if (k == "my") out.marker_y = n;
        }
    }
    out.max_energy = 100;
    out.max_nourishment = 100;
    out.known = true;
    return true;
}

ScriptGameActions::ScriptGameActions(IScriptChannel& channel, PlayerFeatures& toggles,
                                                 std::function<bool()> scripts_allowed, std::function<double()> clock,
                                                 std::function<void(const std::string&)> log, ResultFn on_result)
    : channel_(channel), toggles_(toggles), scripts_allowed_(std::move(scripts_allowed)), clock_(std::move(clock)),
      log_(std::move(log)), on_result_(std::move(on_result)) {
    // INDEP-1: no own failure by default; the gate (script channel, the client's guard) decides whether
    // actions can actually run, read at use through the callbacks below.
    state_.available = true;
    state_.supported = ((1ull << kActionKinds) - 1ull) & ~(1ull << static_cast<int>(ActionKind::Fly));
    state_.toggles_supported = (1ull << kPlayerToggles) - 1ull;
}

void ScriptGameActions::set_unavailable(std::string reason) {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.available = reason.empty();
    state_.reason = std::move(reason);
}

void ScriptGameActions::set_runtime_ready(std::function<bool()> ready) { runtime_ready_ = std::move(ready); }
void ScriptGameActions::set_runtime_failed(std::function<bool()> failed) { runtime_failed_ = std::move(failed); }

GameActionsView ScriptGameActions::view() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        last_view_ = clock_();
    }
    return peek();
}

GameActionsView ScriptGameActions::peek() const {
    const PlayerFeaturesView t = toggles_.view();
    const FeatureAvailability g = game_runtime_availability(runtime_ready_, scripts_allowed_, runtime_failed_);
    std::lock_guard<std::mutex> lock(mutex_);
    GameActionsView v = state_;
    v.on = t.on;
    v.toggle_note = t.toggle_note;
    v.value = t.value;
    v.toggle_state = t.state;  // STATE-1: the measured state of each toggle travels with the view
    if (!g.available) {  // the gate is closed: its reason wins over this feature's own state
        v.available = false;
        v.reason = g.reason;
    }
    return v;
}

std::string ScriptGameActions::submit(const GameAction& a) {
    if (std::string why = validate_action(a); !why.empty()) return why;
    std::lock_guard<std::mutex> lock(mutex_);
    if (!state_.available) return state_.reason;
    if (!state_.supports(a.kind)) return "ta funkcja jest niedostępna";
    queue_.push_back({a, clock_()});
    state_.notes[static_cast<std::size_t>(a.kind)] = {ActionOutcome::Queued, "czeka na grę…"};
    return {};
}

void ScriptGameActions::set_toggle(PlayerToggle t, bool on) { toggles_.set_toggle(t, on); }
void ScriptGameActions::set_toggle_value(PlayerToggle t, double value) { toggles_.set_value(t, value); }
void ScriptGameActions::set_repairable_items(std::function<std::vector<RepairableItem>()> source) {
    repairable_ = std::move(source);
}

std::string ScriptGameActions::run(const std::string& chunk) {
    if (!channel_.ensure_out_cvar()) return {};
    channel_.write_out("");
    channel_.exec_lua(chunk, "@KCD2Trainer-V2/game_actions");
    return channel_.read_out();
}

void ScriptGameActions::finish(const GameAction& a, ActionOutcome outcome, std::string text) {
    const ActionNote note{outcome, std::move(text)};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.notes[static_cast<std::size_t>(a.kind)] = note;
    }
    if (log_)
        log_("action(sp): " + std::string(action_id(a.kind)) + " - " +
             (outcome == ActionOutcome::Done ? "done" : outcome == ActionOutcome::Sent ? "sent" : "failed") +
             (note.text.empty() ? "" : ": " + note.text));
    if (on_result_) on_result_(a, note);
}

void ScriptGameActions::on_main_tick(double now) {
    if (in_call_) return;
    struct Guard {
        bool& f;
        explicit Guard(bool& x) : f(x) { f = true; }
        ~Guard() { f = false; }
    } guard(in_call_);

    std::optional<Pending> next;
    bool read = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!state_.available) return;
        if (!queue_.empty()) {
            next = queue_.front();
            queue_.pop_front();  // taken: an action runs at most once
        } else if (now - last_view_ < kSpStateIdleSeconds && now >= next_state_) {
            read = true;
        }
    }
    if (!next && !read) return;
    // No forced script block — if the channel works, try to execute.
    if (next) {
        const GameAction& a = next->action;
        if (now - next->at > kSpActionExpireSeconds)
            return finish(a, ActionOutcome::Failed, "pominięto: gra była zatrzymana albo się wczytywała");
        if (a.kind == ActionKind::RepairAll) {
            const std::vector<RepairableItem> items = repairable_ ? repairable_() : std::vector<RepairableItem>{};
            if (items.empty()) return finish(a, ActionOutcome::Failed, "katalog przedmiotów nie jest jeszcze wczytany");
            constexpr std::size_t kPart = 400;
            for (std::size_t i = 0; i < items.size(); i += kPart)
                if (run(build_sp_repair_table_chunk(&items[i], std::min(kPart, items.size() - i), i == 0)) != "loaded")
                    return finish(a, ActionOutcome::Failed, "gra nie przyjęła listy przedmiotów");
        }
        const std::string reply = run(build_sp_action_chunk(a));
        next_state_ = 0;  // show the new values right away
        if (reply.compare(0, 5, "done;") == 0) return finish(a, ActionOutcome::Done, reply.substr(5));
        if (reply.compare(0, 5, "sent;") == 0) return finish(a, ActionOutcome::Sent, reply.substr(5));
        if (reply.compare(0, 5, "fail;") == 0) return finish(a, ActionOutcome::Failed, reply.substr(5));
        if (reply == "no_player")
            return finish(a, ActionOutcome::Failed, "żadna postać nie jest wczytana – najpierw wczytaj zapis");
        return finish(a, ActionOutcome::Failed,
                      reply == "started" ? "skrypt przerwał pracę – sprawdź stan postaci" : "gra nie wykonała skryptu");
    }
    const std::string reply = run(build_sp_state_chunk());
    next_state_ = now + kSpStateIntervalSeconds;
    GameStateSnapshot s;
    const bool ok = parse_sp_state(reply, s);
    std::lock_guard<std::mutex> lock(mutex_);
    state_.state = s;
    state_.waiting = !ok;
}

}  // namespace kt
