-- Runs the exact Lua of the damage, survival, progress and crafting features against a MOCKED game API (not the game).
local dir = arg[1]
local fails, n = 0, 0
local function check(c, w) n = n + 1 if not c then fails = fails + 1 print("  FAIL " .. w) end end
local cv, st, near, buffs, removed, xp, combat
local function guid_map() return setmetatable({}, { __index = function() return 0 end }) end
local function actor(id, health, over)
  local a = { id = id, h = health, actor = {} }
  a.soul = { GetState = function(_, k) if k == 'stamina' then return a.stamina or a.h end return a.h end,
    DealDamage = function(_, stamina, dmg) a.h = math.max(0, a.h - dmg) a.dealt = (a.dealt or 0) + dmg a.stam = (a.stam or 0) + stamina end }
  for k, v in pairs(over or {}) do a[k] = v end
  return a
end
local function world()
  cv = { kt_out = "", wh_rpg_UnlockAll = 0, wh_pl_BlacksmithPerfectStroke = 0, wh_pl_BlacksmithWorkpieceCannotBreak = 0,
    wh_pl_BlacksmithDisableHeatLoss = 0, wh_pl_BlacksmithQualityLossMultiplier = 1, wh_pl_SharpeningEffDecMult = 1.5, wh_pl_SharpeningEffIncMult = 0.4 }
  st = { health = 80, stamina = 50, hunger = 60, exhaust = 70, alcoholism = 50 }
  near, buffs, removed, KT2F, KT2Q, combat = {}, guid_map(), guid_map(), nil, nil, false
  xp = { weapon_sword = { 5, 0.10 }, strength = { 7, 0.50 } }
  RPG = { SkillCap = 30 }
  local function level(_, k) return xp[k] and xp[k][1] end
  local function progress(_, k) return xp[k] and xp[k][2] end
  local function add(_, k, v) xp[k][2] = xp[k][2] + v / 200 if xp[k][2] >= 1 then xp[k] = { xp[k][1] + 1, xp[k][2] - 1 } end end
  local soul = { GetState = function(_, k) return st[k] end, SetState = function(_, k, v) st[k] = v end, HealBleeding = function() end,
    GetDerivedStat = function() return 150 end,
    AddBuff = function(_, g) buffs[g] = buffs[g] + 1 end, RemoveAllBuffsByGuid = function(_, g) buffs[g] = 0 removed[g] = removed[g] + 1 end,
    GetSkillLevel = level, GetStatLevel = level, GetSkillProgress = progress, GetStatProgress = progress, AddSkillXP = add, AddStatXP = add,
    AdvanceToSkillLevel = function(_, k, v) xp[k] = { v, 0 } end, AdvanceToStatLevel = function(_, k, v) xp[k] = { v, 0 } end,
    IsInCombatDanger = function() return combat and 1 or 0 end }
  player = { id = "me", soul = soul, player = {}, GetWorldPos = function() return { x = 0, y = 0, z = 0 } end,
    actor = { GetMaxHealth = function() return 100 end, WashDirtAndBlood = function() end, WashItems = function() end } }
  System = { SetCVar = function(k, v) if k == "kt_out" then cv[k] = v elseif cv[k] then cv[k] = tonumber(v) end end,
    GetCVar = function(k) return cv[k] end, GetEntitiesInSphere = function() return near end }
end
local function run(name, at)
  local f = assert(io.open(dir .. "/sp_" .. name .. ".lua", "rb")) local code = f:read("a") f:close()
  if at then code = code:gsub("local now = 77%.0000", "local now = " .. at) end
  cv.kt_out = "" assert(load(code, name))() return cv.kt_out
end
local ok = "ok;|"

world() -- damage taken: half of a hit comes back, a pause does not count as a hit
check(run("damage.taken", 10) == ok, "damage.taken: " .. cv.kt_out)
st.health = 40 run("damage.taken", 10.05) check(st.health == 60, "half refunded: " .. st.health)
st.health = 20 run("damage.taken", 20) check(st.health == 20, "after a pause nothing is refunded")
st.health = 0 run("damage.taken", 20.05) check(st.health == 0, "the dead stay dead")
world() run("damage.ignore_hits", 1) st.health = 30 run("damage.ignore_hits", 1.05) check(st.health == 80, "ignored hit")

world() -- the game's own values come back even in the main menu, where there is no character
run("crafting.easy_smithing", 5) check(cv.wh_pl_BlacksmithPerfectStroke == 1, "smithing on")
player = nil
check(run("crafting.easy_smithing.off", 6) == "no_player;|", "off without a character: " .. cv.kt_out)
check(cv.wh_pl_BlacksmithPerfectStroke == 0 and cv.wh_pl_BlacksmithQualityLossMultiplier == 1, "values are back")

world() -- damage dealt x2, one-hit kill; dog, horse and the player are left alone
near = { actor("npc", 100), actor("dog", 100, { dog = {} }), actor("me", 100), { id = "rock" }, actor("horse", 50, { horse = {} }) }
check(run("damage.multiplier", 1) == ok, "multiplier: " .. cv.kt_out)
near[1].h, near[2].h, near[3].h = 70, 70, 70 run("damage.multiplier", 1.05)
check(near[1].h == 40 and near[2].h == 70 and near[3].h == 70, "doubled: " .. near[1].h)
run("damage.multiplier", 1.1) check(near[1].h == 40, "our own damage is not multiplied again")
run("damage.one_hit_kill", 2) near[1].h = 39 run("damage.one_hit_kill", 2.05) check(near[1].h == 0, "one hit kills")
near[4] = actor("bad", 100) near[4].soul.DealDamage = function() error("x") end
run("damage.one_hit_kill", 2.1) near[4].h = 90
check(run("damage.one_hit_kill", 2.15):find("|damage.one_hit_kill=", 1, true), "a refused DealDamage is an error: " .. cv.kt_out)

world() -- needs at half speed
run("player.needs_rate", 1) st.hunger, st.exhaust = 50, 80 run("player.needs_rate", 2)
check(st.hunger == 55 and st.exhaust == 80, "half the hunger, sleeping still restores: " .. st.hunger)

world() -- experience x2, whatever unit progress is in; no feedback from what was added
check(run("progress.skill_xp", 1) == ok, "xp: " .. cv.kt_out)
xp.weapon_sword[2] = 0.15 run("progress.skill_xp", 2)
check(math.abs(xp.weapon_sword[2] - 0.20) < 1e-6 and xp.strength[2] == 0.50, "doubled experience: " .. xp.weapon_sword[2])
run("progress.skill_xp", 3) check(math.abs(xp.weapon_sword[2] - 0.20) < 1e-6, "added experience is not doubled again")
player.soul.GetSkillLevel, player.soul.GetStatLevel = nil, nil
check(run("progress.skill_xp", 4):find("|progress.skill_xp=", 1, true), "missing API is an error: " .. cv.kt_out)

world() -- console variables (crafting): set, kept, put back
for _, id in ipairs({ "crafting.easy_smithing", "crafting.safe_sharpening", "crafting.sharpening_speed" }) do
  check(run(id, 1) == ok, id .. ": " .. cv.kt_out)
end
check(cv.wh_pl_BlacksmithPerfectStroke == 1 and cv.wh_pl_BlacksmithQualityLossMultiplier == 0, "set")
check(cv.wh_pl_SharpeningEffDecMult == 0 and math.abs(cv.wh_pl_SharpeningEffIncMult - 1.2) < 1e-6, "sharpening x3")
run("crafting.sharpening_speed", 3) check(math.abs(cv.wh_pl_SharpeningEffIncMult - 1.2) < 1e-6, "not multiplied again")
for _, id in ipairs({ "crafting.easy_smithing", "crafting.safe_sharpening", "crafting.sharpening_speed" }) do
  check(run(id .. ".off", 5) == ok, id .. " off: " .. cv.kt_out)
end
check(cv.wh_pl_BlacksmithQualityLossMultiplier == 1 and cv.wh_pl_SharpeningEffDecMult == 1.5
  and math.abs(cv.wh_pl_SharpeningEffIncMult - 0.4) < 1e-6, "originals are back")
System.SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end
check(run("crafting.easy_smithing", 9):find("|crafting.easy_smithing=", 1, true), "a protected variable is an error: " .. cv.kt_out)

world() -- SPFIX-1: unlock abilities is a console COMMAND (wh_rpg_unlockAll 1), not a cvar; GetCVar returns
        -- nil for it, so the toggle must issue the command through System.ExecuteCommand and not error out.
local cmd
System.ExecuteCommand = function(c) cmd = c end
cv.wh_rpg_UnlockAll = nil
check(run("progress.unlock_abilities", 1) == ok, "unlock abilities does not error: " .. cv.kt_out)
check(cmd == "wh_rpg_unlockAll 1", "the game's own console command is issued: " .. tostring(cmd))
check(run("progress.unlock_abilities.off", 5) == ok, "switching off is a local no-op: " .. cv.kt_out)
System.ExecuteCommand = nil  -- no console at all: an honest, reported error, not a silent pretend-success
check(run("progress.unlock_abilities", 6):find("|progress.unlock_abilities=", 1, true), "no console is a reported error: " .. cv.kt_out)
-- when wh_rpg_UnlockAll IS a readable, writable cvar, the toggle sets and verifies it
cv.wh_rpg_UnlockAll = 0
System.ExecuteCommand = function() error("should use the cvar path") end
check(run("progress.unlock_abilities", 7) == ok and cv.wh_rpg_UnlockAll == 1, "a readable cvar is set: " .. cv.kt_out)

world() -- effects
local fall = "4bc0b081-a57e-4e6e-8297-6d9db58b39b2"
run("player.no_fall_damage", 1) run("player.no_fall_damage", 4) check(buffs[fall] == 1, "one fall buff")
run("player.no_fall_damage.off", 5) check(buffs[fall] == 0, "fall buff gone")
run("player.immune_ailments", 6) check(removed["0c903899-fcc9-4cf2-9ee3-1130ac08b0fc"] > 0 and removed["690ed604-ebe9-448a-b87c-b9d1df82a527"] == 0, "ailments, not drunkenness")
for _, id in ipairs({ "wash", "stop_bleeding", "heal_injuries", "cure_poison", "sober_up", "cure_alcoholism", "remove_overeating", "cure_plague", "cure_all" }) do
  check(run(id):sub(1, 5) == "sent;", id .. ": " .. cv.kt_out)
end
check(st.alcoholism == 0, "alcoholism") player.soul.RemoveAllBuffsByGuid = nil
check(run("cure_plague"):sub(1, 5) == "fail;", "refused cure: " .. cv.kt_out)

world() -- repair keeps the quality, skips what is not in the table, deletes only after the new item is there
local A, B = "aaaaaaaa-0000-4000-8000-000000000001", "bbbbbbbb-0000-4000-8000-000000000002"
local items, nextid, refuse = {}, 10, false
local function put(class, health, amount) items[nextid] = { id = nextid, class = class, health = health, amount = amount or 1 } nextid = nextid + 1 end
put(A:upper(), 0.35) put(A, 0.6) put(B, 0.2) put("cccccccc-0000-4000-8000-000000000003", 0.1)
ItemManager = { GetItem = function(h) return items[h] end }
player.inventory = { GetInventoryTable = function() local t = {} for k in pairs(items) do t[#t + 1] = k end return t end,
  GetCountOfClass = function(_, c) local k = 0 for _, i in pairs(items) do if i.class:lower() == c:lower() then k = k + i.amount end end return k end,
  CreateItem = function(_, c, h, m) if not refuse then put(c, h, m) end end, DeleteItem = function(_, id) items[id] = nil end }
check(run("repair_table") == "loaded" and KT2Q[A] == 4 and KT2Q[B] == 1, "table: " .. cv.kt_out)
refuse = true check(run("repair_all"):sub(1, 5) == "fail;" and items[10] and items[12], "nothing is lost when the game refuses: " .. cv.kt_out)
refuse = false check(run("repair_all"):sub(1, 5) == "done;", "repair: " .. cv.kt_out)
local h = {} for _, i in pairs(items) do h[#h + 1] = i.class:sub(1, 1):lower() .. string.format("%.2f", i.health) end table.sort(h)
check(table.concat(h, " ") == "a0.60 a0.60 b1.00 c0.10", "after the repair: " .. table.concat(h, " "))
check(run("repair_all"):find("nic nie wymaga", 1, true), "second repair: " .. cv.kt_out)

world() -- SP-1 sword: stamina is topped to the derived max only while in combat
st.stamina = 50 combat = false run("sword.combat_stamina") check(st.stamina == 50, "stamina untouched out of combat: " .. st.stamina)
combat = true check(run("sword.combat_stamina") == ok, "combat stamina reply: " .. cv.kt_out)
check(st.stamina == 150, "stamina topped to the derived max in combat: " .. st.stamina)

world() -- SP-1 sword: nearby enemies lose stamina only in combat; dogs, horses and the player are spared
near = { actor("foe1", 100), actor("foe2", 80), actor("dog", 100, { dog = {} }), actor("me", 100), { id = "rock" }, actor("horse", 90, { horse = {} }) }
combat = false run("sword.exhaust_enemies") check((near[1].stam or 0) == 0, "no drain out of combat")
combat = true check(run("sword.exhaust_enemies") == ok, "exhaust reply: " .. cv.kt_out)
check(near[1].stam == 100 and near[2].stam == 80, "enemy stamina drained: " .. tostring(near[1].stam) .. "/" .. tostring(near[2].stam))
check((near[3].stam or 0) == 0 and (near[4].stam or 0) == 0 and (near[6].stam or 0) == 0, "dog, player and horse spared")

world() -- SP-1 sword: every melee-weapon skill below the cap raised to it; a skill already at the cap stays
xp = { fencing = { 2, 0 }, weapon_sword = { 5, 0 }, heavy_weapons = { 1, 0 }, weapon_large = { 0, 0 }, weapon_unarmed = { 3, 0 }, defense = { 30, 0 } }
check(run("max_weapon_skills"):sub(1, 5) == "done;", "max weapon skills: " .. cv.kt_out)
check(xp.fencing[1] == 30 and xp.weapon_sword[1] == 30 and xp.weapon_large[1] == 30 and xp.defense[1] == 30, "raised to cap")
xp = {} check(run("max_weapon_skills"):sub(1, 5) == "fail;", "no combat skills known is a failure: " .. cv.kt_out)

world() -- SP-2 ranged: the steady-aim perk buff is added while on and removed when off
local steady = "0f8234c4-2128-48d5-954c-34af7d405617"
run("ranged.steady_aim", 1) run("ranged.steady_aim", 4) check(buffs[steady] == 1, "one steady-aim buff")
run("ranged.steady_aim.off", 5) check(buffs[steady] == 0, "steady-aim buff gone")

world() -- SP-2 ranged: infinite ammo tops each tracked ammo class back to the count it had when switched on
local ammoA, other = "11111111-0000-4000-8000-000000000001", "22222222-0000-4000-8000-000000000002"
local inv = { [1] = { class = ammoA:upper(), health = 1, amount = 20 }, [2] = { class = other, health = 1, amount = 1 } }
KT2AMMO = { [ammoA] = true }  -- the ammo-class set, keyed by the lowercased guid
ItemManager = { GetItem = function(h) return inv[h] end }
player.inventory = {
  GetInventoryTable = function() local t = {} for k in pairs(inv) do t[#t + 1] = k end return t end,
  GetCountOfClass = function(_, c) local k = 0 for _, i in pairs(inv) do if i.class:lower() == c:lower() then k = k + i.amount end end return k end,
  CreateItem = function(_, c, h, m) for _, i in pairs(inv) do if i.class:lower() == c:lower() then i.amount = i.amount + m return end end end }
check(run("ranged.infinite_ammo", 1) == ok, "ammo snapshot pass: " .. cv.kt_out)
inv[1].amount = 5 check(run("ranged.infinite_ammo", 1.5) == ok, "ammo top-up pass: " .. cv.kt_out)
check(inv[1].amount == 20, "ammo topped back to 20: " .. inv[1].amount)
check(inv[2].amount == 1, "a non-ammo item is left alone: " .. inv[2].amount)
run("ranged.infinite_ammo.off", 2) -- forgets the snapshot
inv[1].amount = 7 run("ranged.infinite_ammo", 2.5) inv[1].amount = 3 run("ranged.infinite_ammo", 3)
check(inv[1].amount == 7, "a re-enable snapshots the new baseline: " .. inv[1].amount)
KT2AMMO = nil check(run("ranged.infinite_ammo", 4) == ok, "no ammo table yet is a quiet no-op, not an error: " .. cv.kt_out)

world() -- SP-2 ranged: marksmanship raised to the game's skill cap; an unknown skill is a failure
xp = { marksmanship = { 5, 0 } }
check(run("max_marksmanship"):sub(1, 5) == "done;", "marksmanship: " .. cv.kt_out)
check(xp.marksmanship[1] == 30, "raised to cap: " .. xp.marksmanship[1])
xp = {} check(run("max_marksmanship"):sub(1, 5) == "fail;", "an unknown skill is a failure: " .. cv.kt_out)

world() -- SP-2 damage: the actor in the crosshair is killed, an off-axis actor and the player are spared
System.GetViewCameraPos = function() return { x = 0, y = 0, z = 1.6 } end
System.GetViewCameraDir = function() return { x = 1, y = 0, z = 0 } end
local function target(id, h, px, py, pz)
  local e = actor(id, h) e.GetWorldPos = function() return { x = px, y = py, z = pz } end e.GetName = function() return id end return e
end
near = { target("wrog", 100, 10, 0, 0.4), target("obok", 100, 0, 10, 0.4) }
check(run("kill_target"):sub(1, 5) == "done;", "kill target: " .. cv.kt_out)
check(near[1].h == 0 and near[2].h == 100, "the aimed target dies, the off-axis one is spared: " .. near[1].h .. "/" .. near[2].h)
check(run("kill_target"):sub(1, 5) == "fail;", "no living actor in the cone is a failure: " .. cv.kt_out)

world() -- SP-2 damage: the actor in the crosshair is fully healed; no target is a failure
System.GetViewCameraPos = function() return { x = 0, y = 0, z = 1.6 } end
System.GetViewCameraDir = function() return { x = 1, y = 0, z = 0 } end
near = { (function() local e = actor("ranny", 20) e.GetWorldPos = function() return { x = 10, y = 0, z = 0.4 } end e.GetName = function() return "ranny" end return e end)() }
check(run("heal_target"):sub(1, 5) == "done;", "heal target: " .. cv.kt_out)
check(near[1].h == 120, "the target is healed: " .. near[1].h)
near = {} check(run("heal_target"):sub(1, 5) == "fail;", "no target is a failure: " .. cv.kt_out)
-- STATE-1: a heal that does not raise the target's health (already full / no effect) is "sent", not a false "done"
local full = actor("pelny", 100) full.GetWorldPos = function() return { x = 10, y = 0, z = 0.4 } end
full.GetName = function() return "pelny" end full.soul.DealDamage = function() end
near = { full }
local rheal = run("heal_target")
check(rheal:sub(1, 5) == "sent;", "a heal with no change in health is sent, not done: " .. rheal)

world() -- SP-3 visuals: the HUD console variables are set to 0 and put back to what they were
cv.wh_ui_ShowHud, cv.wh_ui_showCompass, cv.wh_ui_ShowStats, cv.wh_pl_showfirecursor = 1, 1, 1, 1
for _, id in ipairs({ "visuals.hide_hud", "visuals.hide_compass", "visuals.hide_stats", "visuals.hide_cursor_dot" }) do
  check(run(id) == ok, id .. ": " .. cv.kt_out)
end
check(cv.wh_ui_ShowHud == 0 and cv.wh_ui_showCompass == 0 and cv.wh_ui_ShowStats == 0 and cv.wh_pl_showfirecursor == 0, "hud cvars off")
for _, id in ipairs({ "visuals.hide_hud", "visuals.hide_compass", "visuals.hide_stats", "visuals.hide_cursor_dot" }) do
  check(run(id .. ".off") == ok, id .. " off: " .. cv.kt_out)
end
check(cv.wh_ui_ShowHud == 1 and cv.wh_ui_showCompass == 1 and cv.wh_ui_ShowStats == 1 and cv.wh_pl_showfirecursor == 1, "hud cvars restored")

world() -- SP-3 visuals: always-clean washes the character once per pass
local washed = 0
player.actor.WashDirtAndBlood = function() washed = washed + 1 end
check(run("visuals.always_clean") == ok, "always clean: " .. cv.kt_out)
check(washed == 1, "character washed once per pass: " .. washed)

world() -- SP-3 visuals: field of view captured once and re-applied as a factor, restored when off
local applied
System.GetViewCameraFov = function() return 60 end
System.SetViewCameraFov = function(v) applied = v end
check(run("visuals.fov") == ok, "fov reply: " .. cv.kt_out)
check(math.abs(applied - 75) < 1e-6, "fov 60 * 1.25 = 75: " .. tostring(applied))
System.GetViewCameraFov = function() return 999 end -- the base is captured once, not re-read
run("visuals.fov") check(math.abs(applied - 75) < 1e-6, "base not re-read: " .. tostring(applied))
run("visuals.fov.off") check(math.abs(applied - 60) < 1e-6, "fov restored to the base: " .. tostring(applied))
-- STATE-1: when the game does not answer GetViewCameraFov the toggle reports an error instead of doing nothing
System.GetViewCameraFov = function() error("brak kamery") end
local rfov = run("visuals.fov")
check(rfov:find("visuals.fov=", 1, true) and rfov:find("pola widzenia", 1, true), "fov without a camera is a reported error: " .. rfov)

-- SPFIX-1: set an attribute with a state penalty. GetStatLevel is the EFFECTIVE level, held below the base
-- that AdvanceToStatLevel sets; GetStatLevelRelative reads the base. A penalty is not a failure; a base that
-- truly does not move is; without the base-reading function the honest result is Sent, never a false Failed.
do
  local base
  local function soul(opts)
    opts = opts or {}
    local s = {
      GetState = function() return 100 end,
      GetStatLevel = function(_, k) local b = base[k] return b and math.max(0, b - 1.0037) or nil end,
      GetSkillLevel = function(_, k) local b = base[k] return b and math.max(0, b - 1.0037) or nil end,
      GetStatLevelRelative = function(_, k) return base[k] end,
      GetSkillLevelRelative = function(_, k) return base[k] end,
      AdvanceToStatLevel = opts.stuck and function() end or function(_, k, v) base[k] = v end,
      AdvanceToSkillLevel = function(_, k, v) base[k] = v end,
    }
    if opts.no_rel then s.GetStatLevelRelative = nil s.GetSkillLevelRelative = nil end
    return s
  end
  local function mk(opts)
    base = { strength = (opts and opts.start) or 20 }
    player = { id = "me", soul = soul(opts), actor = { GetMaxHealth = function() return 100 end } }
    System = { SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end, GetCVar = function() return nil end }
    cv = { kt_out = "" }
  end
  mk()  -- base 20, target 30, effective held ~1 below the base
  local r = run("set_stat")
  check(r:sub(1, 5) == "done;", "set_stat with a state penalty is not a failure: " .. r)
  check(base.strength == 30, "the base reached the target: " .. tostring(base.strength))
  check(r:find("strength", 1, true) and r:find("\xE2\x86\x92", 1, true), "the result names the attribute and the change: " .. r)
  mk({ start = 5, stuck = true })  -- the base truly does not move
  r = run("set_stat")
  check(r:sub(1, 5) == "fail;" and r:find("strength", 1, true), "a level that truly does not change is a failure: " .. r)
  check(r:find("by\xC5\x82o", 1, true) and r:find("jest", 1, true), "the failure shows before and after: " .. r)
  mk({ no_rel = true })  -- the game has no GetStatLevelRelative
  r = run("set_stat")
  check(r:sub(1, 5) == "sent;", "without a base reading the result is Sent, not Failed: " .. r)
end

-- SPFIX-1: one attribute held below the target must not fail the whole raise-all.
do
  local base = {}
  local stuck = "strength"
  local function rel(_, k) return base[k] or 10 end
  player = { id = "me", soul = {
    GetState = function() return 100 end,
    GetStatLevel = function(_, k) return math.max(0, (base[k] or 10) - 1.0037) end,
    GetSkillLevel = function(_, k) return math.max(0, (base[k] or 10) - 1.0037) end,
    GetStatLevelRelative = rel, GetSkillLevelRelative = rel,
    AdvanceToStatLevel = function(_, k, v) if k ~= stuck then base[k] = v end end,
    AdvanceToSkillLevel = function(_, k, v) base[k] = v end,
  }, actor = { GetMaxHealth = function() return 100 end } }
  System = { SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end, GetCVar = function() return nil end }
  cv = { kt_out = "" }
  local r = run("raise_all")
  check(r:sub(1, 5) ~= "fail;", "one stuck attribute does not fail the whole raise-all: " .. r)
  check(r:sub(1, 5) == "sent;" and r:find("bez zmiany", 1, true), "it reports the one left behind without failing: " .. r)
end

print(string.format("%d checks, %d failures", n, fails)) os.exit(fails == 0 and 0 or 1)
