#include "engine/player_features.hpp"

#include <charconv>

#include "engine/buffs.hpp"

namespace kt {
namespace {
constexpr double kPeriods[] = {0.1, 0.1, 1.0, 1.0, 1.0, 2.0,  0.05, 0.05, 3.0, 0.05, 0.05,  1.0, 1.0, 1.0, 2.0,  2.0, 2.0, 2.0,  0.1, 0.25,  3.0, 0.5,
                               2.0, 2.0, 2.0, 2.0, 2.0, 0.5,  // visuals (SP-3): hud cvars 2s, always-clean 2s, fov 0.5s
                               0.25, 0.25, 1.0, 1.0, 3.0, 3.0};  // player & stealth (SP-4): bleeding/regen fast, buffs re-added every 3s
static_assert(sizeof(kPeriods) / sizeof(kPeriods[0]) == kPlayerToggles);
// buff.xml: player_immortality_nonpersistent (is_persistent="false": never written into a save)
constexpr const char* kGodBuff = "44e1ccc9-9252-48a9-922d-2ae4523c69a3";
constexpr const char* kNoFallBuff = "4bc0b081-a57e-4e6e-8297-6d9db58b39b2";  // fall_damage: fdm=0, persistent
// perk_steady_hand (KCD2Trainer-SP lua/runtime/14_combat.lua): the game's own aim-steadying status effect
constexpr const char* kSteadyAimBuff = "0f8234c4-2128-48d5-954c-34af7d405617";
// SP-4 stealth buffs (KCD2Trainer-SP lua/runtime/14_combat.lua): the game's own status effects.
constexpr const char* kInvisibleBuff = "07db9dfd-0e0c-4cbe-bf8a-10aaa1add262";    // test_invisible
constexpr const char* kBoostStealthBuff = "67ad3acc-5e8b-4f73-a226-7c093632b4ee"; // boost_stealth
constexpr const char* kLowerVisBuff = "2e9634d8-a7e4-4cdb-a5a5-eba2ca54ce16";     // stealth_lowerVisibilityArea

std::string num(double v) {  // "0.5" whatever the CRT locale says
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed, 4);
    return r.ec == std::errc() ? std::string(buf, r.ptr) : std::string("0");
}

template <class Table>
std::string names(const Table& t) {
    std::string o = "{";
    for (const auto& e : t) o += "'" + std::string(e.id) + "',";
    return o + "}";
}

// Used by the toggles below the first six. KT2F lives in the game's Lua state between passes: the health,
// needs and experience of the last pass, and the original value of every console variable we changed.
const char* kHelpers =
    "KT2F = KT2F or { cv = {} }\n"
    "local F = KT2F\n"
    // false on the first pass after a pause (switched on, a save loaded): nothing to compare with yet
    "local function fresh(k, gap) local t = F[k .. '_t'] F[k .. '_t'] = now return t ~= nil and now >= t and now - t <= gap end\n"
    "local function text(v) return (string.gsub(string.format('%.4f', v), ',', '.')) end\n"
    // soul:IsInCombatDanger() returns 1 in combat, 0 otherwise (0 is truthy in Lua, so test the number)
    "local function in_combat() local ok, v = pcall(s.IsInCombatDanger, s) return ok and tonumber(v) == 1 end\n"
    "local function cvar(n, want)\n"
    "  local v = tonumber(System.GetCVar(n)) assert(v, 'gra nie zna ustawienia ' .. n)\n"
    "  if F.cv[n] == nil then F.cv[n] = v end\n"
    "  if type(want) == 'function' then want = want(F.cv[n]) end\n"
    "  if math.abs(v - want) > 0.001 then System.SetCVar(n, text(want)) end\n"
    "  assert(math.abs(tonumber(System.GetCVar(n)) - want) <= 0.001, 'gra odrzuciła zmianę ' .. n)\n"
    "end\n"
    "local function cvar_back(n)\n"
    "  local v = F.cv[n] if v == nil then return end\n"
    "  System.SetCVar(n, text(v)) assert(math.abs(tonumber(System.GetCVar(n)) - v) <= 0.001)\n"
    "  F.cv[n] = nil\n"
    "end\n"
    // part of the health lost since the last pass comes back (keep = the part that stays lost)
    "local function refund(k, keep)\n"
    "  local live, was, h = fresh(k, 0.5), F[k], get('health')\n"
    "  if live and was and h > 0 and h < was then\n"
    "    s:SetState('health', math.min(mh, h + (was - h) * (1 - keep)))\n"
    "    h = get('health')\n"
    "  end\n"
    "  F[k] = h\n"
    "end\n"
    // calls fn(entity, lost, now) for every living character near the player that has lost health
    "local function hits(k, fn)\n"
    "  local old = fresh(k, 0.5) and F[k] or {}\n"
    "  local seen, me, bad = {}, tostring(p.id), nil\n"
    "  for _, e in pairs(System.GetEntitiesInSphere(p:GetWorldPos(), 40) or {}) do\n"
    "    if type(e) == 'table' and e.soul and e.actor and not e.dog and not e.horse and tostring(e.id) ~= me then\n"
    "      local ok, h = pcall(e.soul.GetState, e.soul, 'health')\n"
    "      h = ok and tonumber(h) or nil\n"
    "      if h and h > 0 then\n"
    "        local key = tostring(e.id)\n"
    "        if old[key] and h < old[key] - 0.001 then\n"
    "          local fine, err = pcall(fn, e, old[key] - h, h)\n"
    "          if not fine then bad = err end\n"
    "          h = tonumber(e.soul:GetState('health')) or h\n"
    "        end\n"
    "        seen[key] = h\n"
    "      end\n"
    "    end\n"
    "  end\n"
    "  F[k] = seen\n"
    "  assert(bad == nil, bad)\n"
    "end\n";

const char* kSmithingCvars[][2] = {{"wh_pl_BlacksmithPerfectStroke", "1"},
                                   {"wh_pl_BlacksmithWorkpieceCannotBreak", "1"},
                                   {"wh_pl_BlacksmithDisableHeatLoss", "1"},
                                   {"wh_pl_BlacksmithQualityLossMultiplier", "0"}};

// What a toggle does on each pass, beyond the first six.
std::string on_body(PlayerToggle t, double value) {
    switch (t) {
        case PlayerToggle::IgnoreHits: return "refund('hp_all', 0)\n";
        case PlayerToggle::DamageTaken: return "refund('hp_part', " + num(1 / value) + ")\n";
        case PlayerToggle::NoFallDamage:
            return "pcall(s.RemoveAllBuffsByGuid, s, '" + std::string(kNoFallBuff) + "')\ns:AddBuff('" + kNoFallBuff + "')\n";
        case PlayerToggle::DamageDealt:
            return "hits('dealt', function(e, lost) e.soul:DealDamage(0, lost * " + num(value - 1) + ", p.id) end)\n";
        case PlayerToggle::OneHitKills:
            return "hits('kill', function(e, _, h) e.soul:DealDamage(0, h + 1, p.id) end)\n";
        case PlayerToggle::NeedsRate:
            return "local live, o = fresh('needs', 3), {}\n"
                   "for _, n in ipairs({ 'hunger', 'exhaust' }) do\n"
                   "  local v, was = get(n), live and F.needs and F.needs[n]\n"
                   "  if was and v < was then s:SetState(n, math.min(100, v + (was - v) * " + num(1 - value) + ")) v = get(n) end\n"
                   "  o[n] = v\n"
                   "end\n"
                   "F.needs = o\n";
        // How much experience a step of progress is worth is the game's business: one point is added and
        // measured, then the rest in the same proportion.
        case PlayerToggle::SkillXp:
            return "local old, seen = fresh('xp', 5) and F.xp or {}, {}\n"
                   "local function grow(list, level, progress, add)\n"
                   "  for _, n in ipairs(list) do\n"
                   "    local function read()\n"
                   "      local a, l = pcall(s[level], s, n)\n"
                   "      local b, g = pcall(s[progress], s, n)\n"
                   "      return a and tonumber(l) or nil, b and tonumber(g) or nil\n"
                   "    end\n"
                   "    local l, g = read()\n"
                   "    if l and g then\n"
                   "      local was = old[n]\n"
                   "      if was and was[1] == l and g > was[2] + 0.000001 then\n"
                   "        local want = (g - was[2]) * " + num(value - 1) + "\n"
                   "        s[add](s, n, 1)\n"
                   "        local l1, g1 = read()\n"
                   "        if l1 == l and g1 and g1 > g then\n"
                   "          local more = math.min(want / (g1 - g) - 1, 5000)\n"
                   "          if more > 0 then s[add](s, n, more) end\n"
                   "        end\n"
                   "        l, g = read()\n"
                   "      end\n"
                   "      seen[n] = { l, g }\n"
                   "    end\n"
                   "  end\n"
                   "end\n"
                   "grow(" + names(kSkills) + ", 'GetSkillLevel', 'GetSkillProgress', 'AddSkillXP')\n"
                   "grow({'strength','agility','vitality','speech'}, 'GetStatLevel', 'GetStatProgress', 'AddStatXP')\n"
                   "assert(next(seen) ~= nil)\n"
                   "F.xp = seen\n";
        case PlayerToggle::ImmuneAilments:
            return "for _, g in ipairs(" + lua_buff_list(all_ailment_buffs()) + ") do s:RemoveAllBuffsByGuid(g) end\n"
                   "for part = 1, 6 do pcall(s.HealBleeding, s, 1, part) end\n";
        // wh_rpg_unlockAll is BELIEVED to be a console COMMAND, not a cvar - a HYPOTHESIS to confirm in game:
        // the game's own debug script runs "wh_rpg_unlockAll 1" (Scripts.pak Quests/Debug/Haste/rpg.xml), and
        // in the real game 2026-12-27 System.GetCVar returned nil for it. SPFIX-2 handles three cases:
        //  (a) a readable, writable cvar: set and verify it (and remember the original so cvar_back restores
        //      it when the toggle goes off);
        //  (b) a readable cvar whose write is rejected (a protected variable): do NOT error - fall through to
        //      the console command and let the next pass's read confirm it;
        //  (c) no readable cvar: issue the console command, which has no read-back.
        // The command (cases b, c) has no confirming read, so it is issued ONCE per enable and again after a
        // save load (a long gap in `now`), not on every pass - fresh() tracks that. No console at all is a
        // reported error, never a silent pretend-success.
        case PlayerToggle::AbilitiesUnlocked:
            return "local n = 'wh_rpg_UnlockAll'\n"
                   "local cur = tonumber(System.GetCVar(n))\n"
                   "if cur ~= nil then\n"
                   "  if F.cv[n] == nil then F.cv[n] = cur end\n"
                   "  if math.abs(cur - 1) > 0.001 then System.SetCVar(n, '1') end\n"
                   "  if math.abs((tonumber(System.GetCVar(n)) or -1) - 1) <= 0.001 then return end\n"
                   "end\n"
                   // The command has no confirming read, so it is issued once per enable (and again after a
                   // save load - a long gap in `now`). The "issued" marker is set ONLY after the command has
                   // actually gone out: if there is no console (the assert throws) or ExecuteCommand itself
                   // throws, F.abilities_t stays untouched, so the next pass re-attempts and reports the error
                   // again instead of a silent pretend-success within the 5 s window.
                   "local t = F.abilities_t\n"
                   "if t ~= nil and now >= t and now - t <= 5 then return end\n"
                   "assert(System.ExecuteCommand, 'gra nie udostępnia konsoli (System.ExecuteCommand)')\n"
                   "System.ExecuteCommand('wh_rpg_unlockAll 1')\n"
                   "F.abilities_t = now\n";
        case PlayerToggle::EasySmithing: {
            std::string c;
            for (const auto& v : kSmithingCvars) c += "cvar('" + std::string(v[0]) + "', " + v[1] + ")\n";
            return c;
        }
        case PlayerToggle::SafeSharpening: return "cvar('wh_pl_SharpeningEffDecMult', 0)\n";
        case PlayerToggle::SharpeningSpeed:
            return "cvar('wh_pl_SharpeningEffIncMult', function(v) return v * " + num(value) + " end)\n";
        // Sword combat (SP-1, ported from KCD2Trainer-SP lua/runtime/14_combat.lua). Only while in combat,
        // so stamina-based training outside combat is left alone.
        case PlayerToggle::CombatStamina:
            return "if in_combat() and get('stamina') < ms then s:SetState('stamina', ms) assert(get('stamina') >= ms - 1) end\n";
        case PlayerToggle::ExhaustEnemies:
            return "if in_combat() then\n"
                   "  for _, e in pairs(System.GetEntitiesInSphere(p:GetWorldPos(), 6) or {}) do\n"
                   "    if type(e) == 'table' and e.soul and e.actor and not e.dog and not e.horse and tostring(e.id) ~= tostring(p.id) then\n"
                   "      local ok, st = pcall(e.soul.GetState, e.soul, 'stamina')\n"
                   "      st = ok and tonumber(st) or nil\n"
                   "      if st and st > 0 then e.soul:DealDamage(st, 0, p.id) end\n"
                   "    end\n"
                   "  end\n"
                   "end\n";
        // Ranged combat (SP-2, ported from KCD2Trainer-SP lua/runtime/14_combat.lua).
        // Steady aim: the game's own perk buff, re-added like the fall buff so a loaded save gets it back.
        case PlayerToggle::SteadyAim:
            return "pcall(s.RemoveAllBuffsByGuid, s, '" + std::string(kSteadyAimBuff) + "')\ns:AddBuff('" + kSteadyAimBuff + "')\n";
        // Infinite ammo: the first pass records the count of every ammo class in the inventory (KT2AMMO is
        // the ammo-class set pushed from the catalogue); later passes top each one back up to that count.
        case PlayerToggle::InfiniteAmmo:
            return "if type(KT2AMMO) ~= 'table' then return end\n"
                   "local inv = p.inventory\n"
                   "if type(inv) ~= 'table' then return end\n"
                   "if F.ammo == nil then\n"
                   "  local snap = {}\n"
                   "  for _, h in pairs(inv:GetInventoryTable() or {}) do\n"
                   "    local ok, it = pcall(ItemManager.GetItem, h)\n"
                   "    if ok and type(it) == 'table' and it.class and KT2AMMO[string.lower(tostring(it.class))] then\n"
                   "      local cls = tostring(it.class)\n"
                   "      if snap[cls] == nil then snap[cls] = { want = tonumber(inv:GetCountOfClass(cls)) or 0, health = tonumber(it.health) or 1 } end\n"
                   "    end\n"
                   "  end\n"
                   "  F.ammo = snap\n"
                   "else\n"
                   "  for cls, info in pairs(F.ammo) do\n"
                   "    local have = tonumber(inv:GetCountOfClass(cls)) or 0\n"
                   "    if have < info.want then inv:CreateItem(cls, info.health, info.want - have) end\n"
                   "  end\n"
                   "end\n";
        // Visuals (SP-3, ported from KCD2Trainer-SP lua/runtime/15_visuals.lua). The HUD elements are the
        // game's own console variables, set to 0 and remembered so cvar_back puts the original value back.
        case PlayerToggle::HideHud: return "cvar('wh_ui_ShowHud', 0)\n";
        case PlayerToggle::HideCompass: return "cvar('wh_ui_showCompass', 0)\n";
        case PlayerToggle::HideStats: return "cvar('wh_ui_ShowStats', 0)\n";
        case PlayerToggle::HideCursorDot: return "cvar('wh_pl_showfirecursor', 0)\n";
        // Washes dirt and blood off the character on a slow interval, like V1's always_clean.
        case PlayerToggle::AlwaysClean: return "p.actor:WashDirtAndBlood(1)\n";
        // Field of view as a factor of the game's own value: captured once (the camera resets it, so it is
        // re-applied each pass) and restored on the way out (System.GetViewCameraFov/SetViewCameraFov, V1).
        // STATE-1: when the game does not answer GetViewCameraFov the toggle must say so (Error), not silently
        // do nothing - the base is required before the factor can be applied.
        case PlayerToggle::Fov:
            return "if F.fov_base == nil then\n"
                   "  local ok, v = pcall(System.GetViewCameraFov)\n"
                   "  if ok and tonumber(v) and tonumber(v) > 0 then F.fov_base = tonumber(v) end\n"
                   "end\n"
                   "assert(F.fov_base, 'gra nie podaje pola widzenia kamery (System.GetViewCameraFov)')\n"
                   "System.SetViewCameraFov(F.fov_base * " + num(value) + ")\n";
        // Player & stealth (SP-4, ported from KCD2Trainer-SP lua/runtime/10_player.lua and 14_combat.lua).
        // No bleeding: all six body parts are stanched each pass (the game gives nothing to read back -> Sent).
        case PlayerToggle::NoBleeding:
            return "for part = 1, 6 do s:HealBleeding(1, part) end\n";
        // Health regeneration: the given percentage of the maximum health comes back per second while below the
        // max. The first pass only sets the clock (dt = 0); later passes add max * value/100 * dt.
        case PlayerToggle::HealthRegen:
            return "local h = get('health')\n"
                   "if h > 0 and h < mh then\n"
                   "  local last = F.regen_t\n"
                   "  local dt = (last and now > last and now - last <= 2) and (now - last) or 0\n"
                   "  s:SetState('health', math.min(mh, h + mh * " + num(value / 100.0) + " * dt))\n"
                   "end\n"
                   "F.regen_t = now\n";
        // Movement speed: the actor's own speed multiplier, re-applied each pass (idempotent); 1 on the way out.
        case PlayerToggle::MoveSpeed:
            return "p.actor:SetSpeedMultiplier(" + num(value) + ")\n";
        // Noclip: collider mode 1 (no collision, no gravity) and fly mode 2 (FlyMode_OnNoCollisions), the values
        // the game's own debug uses; both put back when off. Re-applied each pass so a loaded save keeps it.
        case PlayerToggle::Noclip:
            return "p:SetColliderMode(1)\n"
                   "pcall(function() if p.player and p.player.SetFlyMode then p.player:SetFlyMode(2) end end)\n";
        // Stealth: the game's own status-effect buffs, re-added like the fall buff so a loaded save gets them back.
        case PlayerToggle::StealthInvisible:
            return "pcall(s.RemoveAllBuffsByGuid, s, '" + std::string(kInvisibleBuff) + "')\ns:AddBuff('" + kInvisibleBuff + "')\n";
        case PlayerToggle::StealthBoost:
            return "for _, g in ipairs({'" + std::string(kBoostStealthBuff) + "', '" + kLowerVisBuff +
                   "'}) do pcall(s.RemoveAllBuffsByGuid, s, g) s:AddBuff(g) end\n";
        default: return {};
    }
}

// Puts back what outlives the switch; empty = nothing does.
std::string restore_body(PlayerToggle t) {
    switch (t) {
        case PlayerToggle::NoFallDamage: return "s:RemoveAllBuffsByGuid('" + std::string(kNoFallBuff) + "')\n";
        case PlayerToggle::SteadyAim: return "s:RemoveAllBuffsByGuid('" + std::string(kSteadyAimBuff) + "')\n";
        // Nothing to put back in the game (the ammo already given stays); just forget the snapshot so a
        // later re-enable reads the counts afresh.
        case PlayerToggle::InfiniteAmmo: return "F.ammo = nil\n";
        // SPFIX-2: if wh_rpg_UnlockAll turned out to be a readable cvar we set, put its original value back
        // (F.cv remembers it); if it was a console command there is nothing to re-lock - a hypothesis to
        // confirm in game. Either way forget the "issued this enable" marker so a re-enable issues it afresh.
        case PlayerToggle::AbilitiesUnlocked:
            return "F.abilities_t = nil\n"
                   "if F.cv['wh_rpg_UnlockAll'] ~= nil then cvar_back('wh_rpg_UnlockAll') end\n";
        case PlayerToggle::EasySmithing: {
            std::string c;
            for (const auto& v : kSmithingCvars) c += "cvar_back('" + std::string(v[0]) + "')\n";
            return c;
        }
        case PlayerToggle::SafeSharpening: return "cvar_back('wh_pl_SharpeningEffDecMult')\n";
        case PlayerToggle::SharpeningSpeed: return "cvar_back('wh_pl_SharpeningEffIncMult')\n";
        // Visuals (SP-3): the HUD cvars go back to the value they had, the field of view to its base.
        case PlayerToggle::HideHud: return "cvar_back('wh_ui_ShowHud')\n";
        case PlayerToggle::HideCompass: return "cvar_back('wh_ui_showCompass')\n";
        case PlayerToggle::HideStats: return "cvar_back('wh_ui_ShowStats')\n";
        case PlayerToggle::HideCursorDot: return "cvar_back('wh_pl_showfirecursor')\n";
        case PlayerToggle::Fov:
            return "if F.fov_base then System.SetViewCameraFov(F.fov_base) F.fov_base = nil end\n";
        // SP-4: speed back to normal; noclip's collider/fly mode back on; the stealth buffs removed.
        case PlayerToggle::MoveSpeed:
            return "p.actor:SetSpeedMultiplier(1)\n";
        case PlayerToggle::Noclip:
            return "pcall(function() if p.player and p.player.SetFlyMode then p.player:SetFlyMode(0) end end)\n"
                   "p:SetColliderMode(0)\n";
        case PlayerToggle::StealthInvisible:
            return "s:RemoveAllBuffsByGuid('" + std::string(kInvisibleBuff) + "')\n";
        case PlayerToggle::StealthBoost:
            return "s:RemoveAllBuffsByGuid('" + std::string(kBoostStealthBuff) + "')\ns:RemoveAllBuffsByGuid('" + kLowerVisBuff + "')\n";
        default: return {};
    }
}

// Buffs (through the soul), the actor's speed multiplier and the collider/fly mode all need a character, so
// their put-back must run after the character check, not in the console-variable section that also runs in
// the main menu. Only the genuine console-variable toggles (and the camera fov) restore without a character.
bool restores_cvars(PlayerToggle t) {
    switch (t) {
        case PlayerToggle::NoFallDamage:
        case PlayerToggle::SteadyAim:
        case PlayerToggle::MoveSpeed:
        case PlayerToggle::Noclip:
        case PlayerToggle::StealthInvisible:
        case PlayerToggle::StealthBoost:
            return false;
        default:
            return !restore_body(t).empty();
    }
}

std::string toggle_id(int i) { return player_toggle_id(static_cast<PlayerToggle>(i)); }

std::string piece(const std::string& name, const std::string& body) {
    return "try('" + name + "', function()\n" + body + "end)\n";
}
bool has_error(const std::string& errors, const std::string& name) {
    return errors.find("|" + name + "|") != std::string::npos ||  // the older bare form (and the tests' replies)
           errors.find("|" + name + "=") != std::string::npos;    // |name=reason|
}
// The game's own reason for a failed piece, or "" when none was carried (the bare |name| form).
std::string error_reason(const std::string& errors, const std::string& name) {
    const auto at = errors.find("|" + name + "=");
    if (at == std::string::npos) return {};
    const auto from = at + name.size() + 2;  // past "|name="
    const auto end = errors.find('|', from);
    return errors.substr(from, end == std::string::npos ? std::string::npos : end - from);
}
// B: the soft caveat for a piece that succeeded with a limit, carried as |name:reason| (not a hard error).
std::string soft_note(const std::string& errors, const std::string& name) {
    const auto at = errors.find("|" + name + ":");
    if (at == std::string::npos) return {};
    const auto from = at + name.size() + 2;  // past "|name:"
    const auto end = errors.find('|', from);
    return errors.substr(from, end == std::string::npos ? std::string::npos : end - from);
}
}  // namespace

bool toggle_has_probe(PlayerToggle t) {
    switch (t) {
        // These assert the value they just wrote (health/stamina back at max, the needs at the target, the
        // console variable set to what was asked): a clean pass genuinely confirms the effect -> Active.
        case PlayerToggle::GodMode:
        case PlayerToggle::InfiniteStamina:
        case PlayerToggle::NoHunger:
        case PlayerToggle::NoExhaustion:
        case PlayerToggle::NoAlcoholism:
        case PlayerToggle::EasySmithing:
        case PlayerToggle::SafeSharpening:
        case PlayerToggle::SharpeningSpeed:
        case PlayerToggle::HideHud:
        case PlayerToggle::HideCompass:
        case PlayerToggle::HideStats:
        case PlayerToggle::HideCursorDot:
            return true;
        // Everything else only sends a command the game gives nothing to read back (a buff, a console
        // command, a per-frame refund, topping ammo up): a clean pass is Sent, never Active.
        default:
            return false;
    }
}

bool PlayerPass::any() const {
    for (int i = 0; i < kPlayerToggles; ++i)
        if (toggles[i] || restore[i]) return true;
    return add_god_buff || remove_god_buff;
}

std::string build_player_pass_chunk(const PlayerPass& p) {
    std::string c =
        "local function out(s) System.SetCVar('kt_out', s) end\n"
        "local p, errors = player, '|'\n"
        "local s = type(p) == 'table' and p.soul or nil\n"
        // STATE-1: carry the game's own reason for a failed piece as |name=reason|. The '|' and '=' are
        // stripped from the message; the Lua "chunk:line:" position prefix is removed (twice - assert on a
        // string message adds another one), so only the words remain.
        // A piece that fails carries its reason as |name=reason| (a hard error). A piece that RETURNS a
        // non-empty string succeeded but with a caveat, carried as |name:reason| (a soft note, B): the pass
        // worked - the game just limits what it can reach - so it must not count as a failure or auto-off.
        "local function try(n, f)\n"
        "  local ok, e = pcall(f)\n"
        "  if not ok then\n"
        "    local r = tostring(e):gsub('[|=]', ' '):gsub('^.-:%d+: ', ''):gsub('^.-:%d+: ', '')\n"
        "    errors = errors .. n .. '=' .. r .. '|'\n"
        "  elseif type(e) == 'string' and e ~= '' then\n"
        "    errors = errors .. n .. ':' .. (e:gsub('[|=]', ' ')) .. '|'\n"
        "  end\n"
        "end\n"
        "local function get(n) return assert(tonumber(s:GetState(n))) end\n"
        "local mh, ms = 100, 100\n";
    constexpr int kSimple = static_cast<int>(PlayerToggle::FastTravel) + 1;
    bool helpers = false;
    for (int i = 0; i < kPlayerToggles; ++i) helpers |= p.restore[i] || (i >= kSimple && p.toggles[i]);
    // B: god mode and infinite stamina now keep a per-pass memory (F.god / F.stam) and format values, so they
    // need the helpers (KT2F and text()) even though they are among the first six "simple" toggles.
    helpers = helpers || p.toggles[static_cast<int>(PlayerToggle::GodMode)] || p.toggles[static_cast<int>(PlayerToggle::InfiniteStamina)];
    if (helpers) c += "local now = " + num(p.now) + "\n" + kHelpers;
    // console variables need no character: they come back in the main menu and on a loading screen too
    for (int i = 0; i < kPlayerToggles; ++i)
        if (p.restore[i] && restores_cvars(static_cast<PlayerToggle>(i)))
            c += piece(toggle_id(i) + ".off", restore_body(static_cast<PlayerToggle>(i)));
    c += "if type(p) ~= 'table' or p.id == nil or s == nil then out('no_player;' .. errors) return end\n"
        "pcall(function() local v = tonumber(p.actor:GetMaxHealth()) if v and v > 0 then mh = v end end)\n"
        "pcall(function() local v = tonumber(s:GetDerivedStat('mst')) if v and v > 0 then ms = v end end)\n";
    // a dead character stays dead: health is only raised from above zero
    if (p.remove_god_buff) c += piece("god_buff", "s:RemoveAllBuffsByGuid('" + std::string(kGodBuff) + "')\n");
    if (p.add_god_buff)
        c += piece("god_buff", "pcall(s.RemoveAllBuffsByGuid, s, '" + std::string(kGodBuff) + "')\ns:AddBuff('" +
                                   std::string(kGodBuff) + "')\n");
    const std::string bodies[] = {
        // STATE-1 + B: god mode and infinite stamina read the value back after writing it. The game may cap the
        // achievable max below mh/ms (wounds, overload, fatigue), so a read below mh is NOT automatically a
        // failure: it is an Error (and eventual auto-off) only when the write does nothing AND the value keeps
        // falling pass to pass. When the write held or raised the value but could not reach mh, the feature is
        // working at the game's limit - a soft note (returned string -> Sent), never a false ON and never off.
        // STATE-1 + B + UI-2 audit: god mode reads the value back after writing it. Reaching the max is a clean
        // success (Active). Below the max the wording is honest about evidence: only a write that RAISED the value
        // says "działa w tym limicie" (the limit is real and we are holding it there); a write that changed nothing
        // says neutrally "gra nie podniosła wartości powyżej N – efekt niepotwierdzony". A drop despite the write is
        // a hard error, and that error is STICKY (F.god_broken): it is held every pass - including passes with no
        // drop - until the write raises the value again or the read returns to the max, so bursty damage cannot make
        // the state flicker Error/Sent, and the C++ error counter accumulates to the auto-off instead of resetting.
        "local h = get('health') if h > 0 and h < mh then s:SetState('health', mh) end\n"
        "if h > 0 then\n"
        "  local hn = get('health')\n"
        "  if hn >= mh - 1 then F.god = nil F.god_broken = nil return end\n"
        "  local raised = hn > h + 0.001\n"
        "  local falling = F.god ~= nil and hn < F.god - 0.001\n"
        "  F.god = hn\n"
        "  if raised then F.god_broken = nil return 'gra ogranicza maksimum zdrowia do ' .. text(hn) .. ' – tryb boga działa w tym limicie' end\n"
        "  if falling then F.god_broken = true end\n"
        "  if F.god_broken then error('zdrowie spada mimo ustawiania – tryb boga nie działa (' .. text(hn) .. ')') end\n"
        "  return 'gra nie podniosła zdrowia powyżej ' .. text(hn) .. ' – efekt niepotwierdzony'\n"
        "end\n",
        "local sv = get('stamina') if sv < ms then s:SetState('stamina', ms) end\n"
        "local sn = get('stamina')\n"
        "if sn >= ms - 1 then F.stam = nil F.stam_broken = nil return end\n"
        "local raised = sn > sv + 0.001\n"
        "local falling = F.stam ~= nil and sn < F.stam - 0.001\n"
        "F.stam = sn\n"
        "if raised then F.stam_broken = nil return 'gra ogranicza maksimum wytrzymałości do ' .. text(sn) .. ' – funkcja działa w tym limicie' end\n"
        "if falling then F.stam_broken = true end\n"
        "if F.stam_broken then error('wytrzymałość spada mimo ustawiania (' .. text(sn) .. ')') end\n"
        "return 'gra nie podniosła wytrzymałości powyżej ' .. text(sn) .. ' – efekt niepotwierdzony'\n",
        "s:SetState('hunger', 100) assert(get('hunger') >= 99, 'najedzenie nie wróciło do 100')\n",
        "s:SetState('exhaust', 100) assert(get('exhaust') >= 99, 'energia nie wróciła do 100')\n",
        "s:SetState('alcoholism', 0) assert(get('alcoholism') <= 1, 'poziom alkoholizmu nie spadł do zera')\n",
        "p.player:EnableFastTravel(true)\n"};
    static_assert(kSimple == sizeof(bodies) / sizeof(bodies[0]));
    for (int i = 0; i < kPlayerToggles; ++i) {
        const auto t = static_cast<PlayerToggle>(i);
        if (p.restore[i] && !restores_cvars(t)) c += piece(toggle_id(i) + ".off", restore_body(t));
        if (p.toggles[i]) c += piece(toggle_id(i), i < kSimple ? bodies[i] : on_body(t, p.value[i]));
    }
    c += "out('ok;' .. errors)\n";
    return c;
}

std::string build_ammo_table_chunk(const std::vector<std::string>& ammo_classes) {
    std::string c = "KT2AMMO = {}\n";
    c += "for g in string.gmatch('";
    for (const std::string& id : ammo_classes) {
        for (char ch : id) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || ch == '-') c += ch;
        }
        c += ",";
    }
    return c + "', '([%x%-]+)') do KT2AMMO[g] = true end\nSystem.SetCVar('kt_out', 'loaded')\n";
}

PlayerFeatures::PlayerFeatures(IScriptChannel& channel, std::function<bool()> scripts_allowed,
                               std::function<void(const std::string&)> log)
    : channel_(channel), scripts_allowed_(std::move(scripts_allowed)), log_(std::move(log)) {
    // INDEP-1: no own failure by default. Whether the feature can actually be used is the gate's job
    // (the game's script channel, the client's guard), read at use - not a reason pushed in here.
    state_.available = true;
    for (int i = 0; i < kPlayerToggles; ++i) state_.value[i] = toggle_info(static_cast<PlayerToggle>(i)).preset;
}

void PlayerFeatures::set_unavailable(std::string reason) {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.available = reason.empty();
    state_.reason = std::move(reason);
}

void PlayerFeatures::set_runtime_ready(std::function<bool()> ready) { runtime_ready_ = std::move(ready); }
void PlayerFeatures::set_runtime_failed(std::function<bool()> failed) { runtime_failed_ = std::move(failed); }

FeatureAvailability PlayerFeatures::gate() const {
    return game_runtime_availability(runtime_ready_, scripts_allowed_, runtime_failed_);
}
bool PlayerFeatures::usable() const { return state_.available && gate().available; }

void PlayerFeatures::set_ammo_classes(std::function<std::vector<std::string>()> source) {
    ammo_source_ = std::move(source);
}

void PlayerFeatures::set_ammo_failed(std::function<bool()> failed) { ammo_failed_ = std::move(failed); }

PlayerFeaturesView PlayerFeatures::view() const {
    const FeatureAvailability g = gate();  // off the lock: the callbacks never touch mutex_
    std::lock_guard<std::mutex> lock(mutex_);
    PlayerFeaturesView v = state_;
    if (!g.available) {  // the gate is closed: its reason wins over this feature's own state
        v.available = false;
        v.reason = g.reason;
    }
    return v;
}

void PlayerFeatures::flush_log() {
    std::vector<std::string> lines;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        lines.swap(lines_);
    }
    if (log_)
        for (const auto& l : lines) log_("player: " + l);
}

void PlayerFeatures::set_toggle(PlayerToggle t, bool on) {
    const int i = static_cast<int>(t);
    std::lock_guard<std::mutex> lock(mutex_);
    if (!usable() || state_.on[i] == on) return;
    state_.on[i] = on;
    state_.toggle_note[i].clear();
    // STATE-1: a click only ever asks - it never confirms. On -> Pending (waiting for a read that proves the
    // effect); off -> Inactive. Active comes only from on_main_tick after reading the result back.
    state_.state[i] = on ? FeatureState::Pending : FeatureState::Inactive;
    errors_[i] = 0;
    next_[i] = 0;
    if (on) restore_[i] = false;
    if (t == PlayerToggle::GodMode) {
        buff_next_ = 0;
        buff_errors_ = 0;
        buff_remove_ = false;
    }
    if (!on) switch_off(i);
    lines_.push_back(toggle_id(i) + (on ? " on" : " off"));
}

void PlayerFeatures::switch_off(int i) {
    state_.on[i] = false;
    if (i == 0) {
        buff_remove_ = true;
        buff_next_ = 0;
        buff_errors_ = 0;
    } else if (!restore_body(static_cast<PlayerToggle>(i)).empty()) {
        restore_[i] = true;
        restore_next_[i] = 0;
        restore_errors_[i] = 0;
    }
}

void PlayerFeatures::set_value(PlayerToggle t, double value) {
    std::lock_guard<std::mutex> lock(mutex_);
    const int i = static_cast<int>(t);
    state_.value[i] = clamp_toggle_value(t, value);
    next_[i] = 0;
    // STATE-1: a new value is not yet confirmed - drop a stale Active back to Pending until a read proves it.
    if (state_.on[i] && state_.state[i] == FeatureState::Active) state_.state[i] = FeatureState::Pending;
}

void PlayerFeatures::all_off() {
    std::lock_guard<std::mutex> lock(mutex_);
    // Two separate jobs (INDEP-2):
    // (a) Clear the local toggle and UI state no matter what the availability gate says. set_toggle() is
    //     refused once the gate is closed, so it could not do this: when KCD:MP is detected the gate is
    //     already shut, which used to leave switches and the quick bar showing a false ON.
    // (b) Put the game's own values back only through a working, permitted script channel. That needs the
    //     gate open; when it is shut (the KCD:MP client guard blocked client scripts) we queue nothing -
    //     no client script may run, and the server owns these values now (DECISIONS.md D7, D23).
    const bool restore_in_game = usable();
    for (int i = 0; i < kPlayerToggles; ++i) {
        if (!state_.on[i]) continue;
        state_.on[i] = false;
        state_.toggle_note[i].clear();
        state_.state[i] = FeatureState::Inactive;  // STATE-1: switched off
        errors_[i] = 0;
        next_[i] = 0;
        if (restore_in_game) switch_off(i);  // queue the game-side put-back (god buff for i==0, cvars/buffs otherwise)
        lines_.push_back(toggle_id(i) + " off");
    }
    if (!restore_in_game) {
        restore_.fill(false);  // the gate is closed: drop any pending put-back so nothing tries to run a client script
        buff_remove_ = false;
    }
}

bool PlayerFeatures::at_rest() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!usable()) return true;
    for (int i = 0; i < kPlayerToggles; ++i)
        if (state_.on[i] || restore_[i]) return false;
    return !buff_remove_;
}

void PlayerFeatures::on_main_tick(double now) {
    if (in_call_) return;
    struct Guard {
        bool& f;
        explicit Guard(bool& x) : f(x) { f = true; }
        ~Guard() { f = false; }
    } guard(in_call_);
    flush_log();

    PlayerPass pass;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Own failure or the engine not ready: nothing to do. The KCD:MP guard is handled below (it must
        // still turn running toggles off), so it is deliberately not part of this early return.
        if (!state_.available || (runtime_ready_ && !runtime_ready_())) return;
        for (int i = 0; i < kPlayerToggles; ++i)
            if (state_.on[i] && now >= next_[i]) {
                pass.toggles[i] = true;
                next_[i] = now + kPeriods[i];
            }
        // one watcher is enough: the kill would otherwise be answered with extra damage
        if (state_.on[static_cast<int>(PlayerToggle::OneHitKills)]) pass.toggles[static_cast<int>(PlayerToggle::DamageDealt)] = false;
        pass.value = state_.value;
        pass.now = now;
        for (int i = 0; i < kPlayerToggles; ++i)
            if (restore_[i] && now >= restore_next_[i]) {
                pass.restore[i] = true;
                restore_next_[i] = now + 0.5;
            }
        if ((state_.on[0] || buff_remove_) && now >= buff_next_) {
            pass.add_god_buff = state_.on[0];
            pass.remove_god_buff = !state_.on[0];
            buff_next_ = now + (state_.on[0] ? kGodBuffRefreshSeconds : 0.5);
        }
    }
    if (!pass.any()) return;
    if (!scripts_allowed_()) {  // KCD:MP: the server owns these values (DECISIONS.md D7)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (int i = 0; i < kPlayerToggles; ++i) {
                if (!state_.on[i]) continue;
                state_.on[i] = false;
                state_.state[i] = FeatureState::Unavailable;  // STATE-1: the server owns these values now
                state_.toggle_note[i] = "wyłączono: to sesja KCD:MP – te wartości prowadzi serwer";
                lines_.push_back(toggle_id(i) + " " + state_.toggle_note[i]);
            }
            buff_remove_ = false;
            restore_.fill(false);  // no client script may run any more
        }
        return flush_log();
    }

    // SP-2: push the ammo-class set once, the first time ranged.infinite_ammo actually runs. Empty means
    // the item catalogue is not ready yet; it is retried on the next pass (the toggle no-ops until then).
    const int ammo_i = static_cast<int>(PlayerToggle::InfiniteAmmo);
    if (pass.toggles[ammo_i] && !ammo_loaded_) {
        if (ammo_source_) {
            const std::vector<std::string> classes = ammo_source_();
            if (!classes.empty() && channel_.ensure_out_cvar()) {
                channel_.write_out("");
                channel_.exec_lua(build_ammo_table_chunk(classes), "@KCD2Trainer-V2/ammo");
                if (channel_.read_out() == "loaded") ammo_loaded_ = true;
            }
        }
        if (!ammo_loaded_) {
            // C: the ammo catalogue is not ready. Do not run the top-up this pass and do not let it read as a
            // quiet Sent (which claims it is working): Pending while the catalogue is still loading, Error if it
            // failed to load.
            pass.toggles[ammo_i] = false;
            const bool failed = ammo_failed_ && ammo_failed_();
            std::lock_guard<std::mutex> lock(mutex_);
            if (state_.on[ammo_i]) {
                state_.state[ammo_i] = failed ? FeatureState::Error : FeatureState::Pending;
                state_.toggle_note[ammo_i] = failed ? "nie udało się wczytać katalogu przedmiotów"
                                                    : "czekam na katalog przedmiotów";
            }
        }
    }
    if (!pass.any()) return flush_log();  // nothing left to run (e.g. only infinite-ammo, still waiting)

    std::string reply;
    if (channel_.ensure_out_cvar()) {
        channel_.write_out("");
        channel_.exec_lua(build_player_pass_chunk(pass), "@KCD2Trainer-V2/player_features");
        reply = channel_.read_out();
    }
    const bool ok = reply.compare(0, 4, "ok;|") == 0;
    const bool menu = reply.compare(0, 11, "no_player;|") == 0;  // no character, but the console variables were seen to
    const std::string errors = ok ? reply.substr(3) : menu ? reply.substr(10) : std::string();
    const bool no_player = menu || reply == "no_player";
    const std::string why = no_player ? "żadna postać nie jest wczytana"
                            : ok      ? "gra nie przyjęła zmiany"
                                      : "gra nie odpowiedziała";
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.waiting = no_player;
        if (no_player) {
            buff_remove_ = false;                       // nonpersistent: gone with the character
            if (state_.on[0]) buff_next_ = now + 0.1;   // add it as soon as one is loaded
            // STATE-1: nothing was confirmed - every switched-on toggle is Pending (waiting for a character).
            for (int i = 0; i < kPlayerToggles; ++i)
                if (state_.on[i]) state_.state[i] = FeatureState::Pending;
            for (int i = 0; menu && i < kPlayerToggles; ++i)
                if (pass.restore[i] && restores_cvars(static_cast<PlayerToggle>(i)) && !has_error(errors, toggle_id(i) + ".off"))
                    restore_[i] = false;
        } else {
            for (int i = 0; i < kPlayerToggles; ++i) {
                if (!pass.toggles[i] || !state_.on[i]) continue;
                const auto t = static_cast<PlayerToggle>(i);
                if (ok && !has_error(errors, toggle_id(i))) {
                    // STATE-1: a clean pass. Active only if the toggle actually read its effect back; a toggle
                    // the game gives nothing to confirm with is Sent, never Active.
                    errors_[i] = 0;
                    if (const std::string soft = soft_note(errors, toggle_id(i)); !soft.empty()) {
                        // B: the pass worked but the game limits the achievable max - Sent with the caveat,
                        // never a false Active and never the auto-off path.
                        state_.state[i] = FeatureState::Sent;
                        state_.toggle_note[i] = soft;
                    } else {
                        state_.state[i] = toggle_has_probe(t) ? FeatureState::Active : FeatureState::Sent;
                        state_.toggle_note[i].clear();
                    }
                    continue;
                }
                // STATE-1: the probe failed or the game refused. Error at once, with the game's own reason -
                // the switch no longer keeps showing a false ON across the retry window.
                errors_[i] += 1;
                const std::string reason = error_reason(errors, toggle_id(i));
                state_.state[i] = FeatureState::Error;
                state_.toggle_note[i] = reason.empty() ? why : reason;
                if (errors_[i] < kPlayerFeatureMaxErrors) continue;
                switch_off(i);  // too many refusals: give up and turn it off, keeping the reason
                state_.toggle_note[i] = "wyłączono: " + (reason.empty() ? why : reason);
                lines_.push_back(toggle_id(i) + " " + state_.toggle_note[i]);
            }
            for (int i = 0; i < kPlayerToggles; ++i) {
                if (!pass.restore[i] || !restore_[i]) continue;
                if (ok && !has_error(errors, toggle_id(i) + ".off")) {
                    restore_[i] = false;
                } else if (++restore_errors_[i] >= kPlayerFeatureMaxErrors) {
                    restore_[i] = false;
                    state_.state[i] = FeatureState::Error;  // STATE-1: the put-back failed - keep it visible
                    state_.toggle_note[i] = "NIE udało się przywrócić ustawień gry – uruchom grę ponownie";
                    lines_.push_back(toggle_id(i) + " " + state_.toggle_note[i]);
                }
            }
            const bool buff_ok = ok && !has_error(errors, "god_buff");
            // the switch may have been flipped while the script ran: judge only the current wish
            if (pass.remove_god_buff && buff_remove_) {
                if (buff_ok) {
                    buff_remove_ = false;
                } else if (++buff_errors_ >= kPlayerFeatureMaxErrors) {
                    buff_remove_ = false;
                    state_.state[0] = FeatureState::Error;  // STATE-1
                    state_.toggle_note[0] = "NIE udało się zdjąć nieśmiertelności – wczytaj zapis, żeby zniknęła";
                    lines_.push_back("player.god_mode " + state_.toggle_note[0]);
                }
            } else if (pass.add_god_buff && state_.on[0]) {
                buff_errors_ = buff_ok ? 0 : buff_errors_ + 1;
                // STATE-1: do not wipe a reason the health probe set this pass - the buff being fine does not
                // undo health falling (Error) nor the capped-max caveat (B: a soft-note Sent).
                if (buff_ok && state_.state[0] != FeatureState::Error && state_.state[0] != FeatureState::Sent)
                    state_.toggle_note[0].clear();
                if (buff_errors_ == 3) {
                    // STATE-1: the immortality buff is refused but health top-up still works - degraded, so
                    // Sent (not a clean "działa"), with the game's wording.
                    state_.state[0] = FeatureState::Sent;
                    state_.toggle_note[0] = "gra odrzuciła nieśmiertelność – działa tylko uzupełnianie zdrowia";
                    lines_.push_back("player.god_mode " + state_.toggle_note[0]);
                }
            }
        }
    }
    flush_log();
}

}  // namespace kt
