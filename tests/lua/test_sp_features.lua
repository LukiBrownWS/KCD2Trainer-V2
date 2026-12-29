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

world() -- SPFIX-2: wh_rpg_unlockAll is believed to be a console COMMAND, not a cvar (a HYPOTHESIS to confirm
        -- in game). With no readable cvar the command is issued through System.ExecuteCommand ONCE per enable
        -- (and again after a save load / long gap), not on every pass.
local cmd, calls = nil, 0
System.ExecuteCommand = function(c) cmd = c calls = calls + 1 end
cv.wh_rpg_UnlockAll = nil
check(run("progress.unlock_abilities", 1) == ok, "unlock abilities does not error: " .. cv.kt_out)
check(cmd == "wh_rpg_unlockAll 1", "the game's own console command is issued: " .. tostring(cmd))
run("progress.unlock_abilities", 1.5) run("progress.unlock_abilities", 2.0)
check(calls == 1, "the command is issued once across several passes, not every pass: " .. calls)
run("progress.unlock_abilities", 20)  -- a long gap (a save load) re-issues it
check(calls == 2, "a long gap (a loaded save) re-issues the command: " .. calls)
check(run("progress.unlock_abilities.off", 25) == ok, "switching off is a local no-op without a cvar: " .. cv.kt_out)
run("progress.unlock_abilities", 30)
check(calls == 3, "after switching off, re-enabling issues the command again: " .. calls)
System.ExecuteCommand = nil  -- no console at all: an honest, reported error, not a silent pretend-success
check(run("progress.unlock_abilities", 40):find("|progress.unlock_abilities=", 1, true), "no console is a reported error: " .. cv.kt_out)
-- a failed command leaves NO "issued" marker, so a pass 1 s later reports the error again, never a silent
-- pretend-success inside the 5 s window (the marker is set only after the command has actually gone out)
world()
cv.wh_rpg_UnlockAll = nil
System.ExecuteCommand = nil
check(run("progress.unlock_abilities", 1):find("|progress.unlock_abilities=", 1, true), "no console: the first pass errors: " .. cv.kt_out)
check(run("progress.unlock_abilities", 2):find("|progress.unlock_abilities=", 1, true), "no console: a pass 1 s later still errors, not a silent success: " .. cv.kt_out)
-- when wh_rpg_UnlockAll IS a readable, writable cvar, the toggle sets and verifies it, and switching off puts it back
world()
cv.wh_rpg_UnlockAll = 0
System.ExecuteCommand = function() error("should use the cvar path") end
check(run("progress.unlock_abilities", 1) == ok and cv.wh_rpg_UnlockAll == 1, "a readable cvar is set: " .. cv.kt_out)
check(run("progress.unlock_abilities.off", 5) == ok and cv.wh_rpg_UnlockAll == 0, "switching off restores the cvar: " .. cv.kt_out)
-- a readable cvar that rejects the write (a protected variable) falls back to the command, without erroring
world()
cv.wh_rpg_UnlockAll = 0
System.SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end  -- writes to other cvars are ignored
System.ExecuteCommand = function(c) cmd = c end
cmd = nil
check(run("progress.unlock_abilities", 1) == ok, "a protected cvar does not error: " .. cv.kt_out)
check(cmd == "wh_rpg_unlockAll 1", "a rejected write falls back to the command: " .. tostring(cmd))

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

world() -- SP-5 activities: thievery, alchemy, craftsmanship and survival raised to the game's skill cap
xp = { thievery = { 2, 0 }, alchemy = { 30, 0 }, craftsmanship = { 0, 0 }, survival = { 10, 0 } }
check(run("max_activity_skills"):sub(1, 5) == "done;", "activity skills: " .. cv.kt_out)
check(xp.thievery[1] == 30 and xp.alchemy[1] == 30 and xp.craftsmanship[1] == 30 and xp.survival[1] == 30, "raised to cap")
xp = {} check(run("max_activity_skills"):sub(1, 5) == "fail;", "no activity skills known is a failure: " .. cv.kt_out)

world() -- SP-6: quick save calls the game's own Game.QuickSave and reports sent (no read-back)
local qs = 0
Game = { QuickSave = function() qs = qs + 1 end }
check(run("quick_save"):sub(1, 5) == "sent;", "quick save sent: " .. cv.kt_out)
check(qs == 1, "Game.QuickSave called once: " .. tostring(qs))
Game = {} -- the game without QuickSave: a clean failure, not a crash
check(run("quick_save"):sub(1, 5) == "fail;", "quick save without Game.QuickSave fails cleanly: " .. cv.kt_out)
Game = nil

world() -- SP-7 horse: every action acts on the player's own mount (GetHorseId -> System.GetEntity)
local hpos = { x = 9, y = 9, z = 0 }
local hstats = {}
local horse  -- declared first so the mock closures capture it as an upvalue, not a (nil) global
horse = { id = "horse1", hp = 40,
  soul = { GetState = function(_, k) return k == 'health' and horse.hp or 100 end,
    SetState = function(_, k, v) if k == 'health' then horse.hp = v elseif k == 'stamina' then horse.st = v end end,
    GetDerivedStat = function() return 120 end,
    SetStatLevel = function(_, s, v) hstats[s] = v return true end },
  actor = { GetMaxHealth = function() return 100 end },
  GetWorldPos = function() return hpos end, SetWorldPos = function(_, p) hpos = p end }
player.player.GetHorseId = function() return "horse1" end
player.GetWorldDir = function() return { x = 1, y = 0, z = 0 } end
player.human = { Mount = function(_, id) horse.mounted = id end, ForceDismount = function() horse.dismounted = true end }
player.player.HorseInspect = function(_, id) horse.inspected = id end
System.GetEntity = function(id) if id == "horse1" then return horse end return nil end
check(run("horse_heal"):sub(1, 5) == "done;", "horse heal: " .. cv.kt_out)
check(horse.hp == 100 and horse.st == 120, "mount health and stamina refilled: " .. horse.hp .. "/" .. tostring(horse.st))
check(run("horse_summon"):sub(1, 5) == "done;", "horse summon: " .. cv.kt_out)
check(math.abs(hpos.x - 3) < 0.001 and math.abs(hpos.y) < 0.001, "mount moved in front of the player: " .. hpos.x .. "/" .. hpos.y)
check(run("horse_mount"):sub(1, 5) == "sent;" and horse.mounted == "horse1", "mount: " .. cv.kt_out)
check(run("horse_dismount"):sub(1, 5) == "sent;" and horse.dismounted, "dismount: " .. cv.kt_out)
check(run("horse_inventory"):sub(1, 5) == "sent;" and horse.inspected == "horse1", "inventory: " .. cv.kt_out)
check(run("horse_max_stats"):sub(1, 5) == "done;", "horse max stats: " .. cv.kt_out)
check(hstats.str == 30 and hstats.agi == 30 and hstats.vit == 30 and hstats.cou == 30, "mount stats raised to cap")
player.player.GetHorseId = function() return nil end -- no mount: a clean failure, never a silent no-op
check(run("horse_heal"):sub(1, 5) == "fail;", "no mount is a clean failure: " .. cv.kt_out)

world() -- SP-8 dog: both actions go through the player's own dog API (no world scan, no target ambiguity)
local fed, cancelled = 0, 0
player.player.FeedDog = function() fed = fed + 1 end
player.player.CancelDogObjective = function() cancelled = cancelled + 1 end
check(run("dog_feed"):sub(1, 5) == "sent;" and fed == 1, "dog feed: " .. cv.kt_out)
check(run("dog_cancel"):sub(1, 5) == "sent;" and cancelled == 1, "dog cancel: " .. cv.kt_out)
-- the game not offering the call is a reported failure, never a silent no-op
player.player.FeedDog = nil
local rfeed = run("dog_feed")
check(rfeed:sub(1, 5) == "fail;" and rfeed:find("karmienia psa", 1, true), "dog feed without the game call is a clean failure: " .. rfeed)

world() -- SP-9 stolen goods: only items in the player's own inventory whose owner is not the player are touched
local inv9 = {}
local function put9(id, owner) inv9[id] = { id = id, owner = owner } end
put9(1, "me") put9(2, "someone") put9(3, "me") put9(4, "thief")
ItemManager = { GetItem = function(h) return inv9[h] end,
  GetItemOwner = function(id) return inv9[id] and inv9[id].owner end,
  SetItemOwner = function(id, owner) if inv9[id] then inv9[id].owner = owner return true end return false end }
player.inventory = { GetInventoryTable = function() local t = {} for k in pairs(inv9) do t[#t + 1] = k end return t end,
  DeleteItem = function(_, id) inv9[id] = nil end }
check(run("own_stolen"):sub(1, 5) == "done;", "own stolen: " .. cv.kt_out)
check(inv9[2].owner == "me" and inv9[4].owner == "me", "stolen items are now owned by the player")
check(inv9[1].owner == "me" and inv9[3].owner == "me", "already-owned items are left alone")
check(run("own_stolen"):find("brak kradzionych", 1, true), "nothing left to claim is reported, not a false done: " .. cv.kt_out)
put9(5, "me") put9(6, "guard") put9(7, "merchant")
check(run("remove_stolen"):sub(1, 5) == "done;", "remove stolen: " .. cv.kt_out)
check(inv9[6] == nil and inv9[7] == nil, "stolen items removed from the inventory")
check(inv9[5] ~= nil and inv9[1] ~= nil, "owned items are kept")
check(run("remove_stolen"):find("brak kradzionych", 1, true), "nothing left to remove: " .. cv.kt_out)
-- STATE-1: a per-item game refusal (the call errors) is surfaced as a failure, never swallowed
put9(8, "bandit")
ItemManager.SetItemOwner = function() error("refused") end
check(run("own_stolen"):sub(1, 5) == "fail;", "a refused SetItemOwner is a failure: " .. cv.kt_out)
-- the game not exposing the owner API is a clean failure, not a crash
ItemManager = {}
check(run("own_stolen"):sub(1, 5) == "fail;" and cv.kt_out:find("właściciela przedmiotów", 1, true), "no owner API is a clean failure: " .. cv.kt_out)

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

world() -- SP-4: no bleeding stanches all six body parts each pass
do
  local healed = 0
  player.soul.HealBleeding = function(_, _, _) healed = healed + 1 end
  check(run("player.no_bleeding") == ok, "no bleeding reply: " .. cv.kt_out)
  check(healed == 6, "all six body parts stanched: " .. healed)
end

world() -- SP-4: move speed sets the multiplier while on and restores 1 when off
do
  local mult = 1
  player.actor.SetSpeedMultiplier = function(_, v) mult = v end
  check(run("player.speed") == ok, "speed reply: " .. cv.kt_out)
  check(math.abs(mult - 1.5) < 1e-6, "speed multiplier set to the preset: " .. mult)
  check(run("player.speed.off") == ok, "speed off reply: " .. cv.kt_out)
  check(mult == 1, "speed restored to 1: " .. mult)
end

world() -- SP-4: noclip turns collisions and gravity off (collider 1, fly 2) and back on when off
do
  local collider, fly = 0, 0
  player.SetColliderMode = function(_, m) collider = m end
  player.player.SetFlyMode = function(_, m) fly = m end
  check(run("player.noclip") == ok, "noclip reply: " .. cv.kt_out)
  check(collider == 1 and fly == 2, "collider off, fly on: " .. collider .. "/" .. fly)
  check(run("player.noclip.off") == ok, "noclip off reply: " .. cv.kt_out)
  check(collider == 0 and fly == 0, "collider and fly restored: " .. collider .. "/" .. fly)
end

world() -- SP-4: regen restores a share of the max health per second, only while below the max
do
  st.health = 50
  check(run("player.regen", 1) == ok, "regen first pass: " .. cv.kt_out)
  check(st.health == 50, "the first pass only sets the clock: " .. st.health)
  run("player.regen", 2)  -- 1 s later: + 100 * 5% * 1 s = 5
  check(math.abs(st.health - 55) < 1e-6, "regen adds 5%/s of the max health: " .. st.health)
  st.health = 100 run("player.regen", 3)
  check(st.health == 100, "a full character is left at the max: " .. st.health)
end

world() -- SP-4: the invisibility buff is added while on and removed when off
do
  local inv = "07db9dfd-0e0c-4cbe-bf8a-10aaa1add262"
  run("stealth.invisible", 1) run("stealth.invisible", 4) check(buffs[inv] == 1, "one invisibility buff: " .. buffs[inv])
  run("stealth.invisible.off", 5) check(buffs[inv] == 0, "invisibility buff gone")
end

world() -- SP-4: stealth boost adds both of its buffs and removes both when off
do
  local b1, b2 = "67ad3acc-5e8b-4f73-a226-7c093632b4ee", "2e9634d8-a7e4-4cdb-a5a5-eba2ca54ce16"
  run("stealth.boost", 1) check(buffs[b1] == 1 and buffs[b2] == 1, "both boost buffs: " .. buffs[b1] .. "/" .. buffs[b2])
  run("stealth.boost.off", 5) check(buffs[b1] == 0 and buffs[b2] == 0, "boost buffs gone")
end

world() -- SP-4: clear wanted calls the game's own setter
do
  local wanted = 5
  Game = { SetWantedLevel = function(v) wanted = v end }
  check(run("clear_wanted"):sub(1, 5) == "sent;", "clear wanted reply: " .. cv.kt_out)
  check(wanted == 0, "wanted level cleared: " .. wanted)
  Game = nil
end

world() -- SP-4: super jump wakes physics and adds an upward impulse scaled by mass and the default force
do
  local awoke, impulse = false, nil
  player.GetPhysicalStats = function() return { mass = 80 } end
  player.AwakePhysics = function() awoke = true end
  player.AddImpulse = function(_, _, _, dir, mag) impulse = { dir = dir, mag = mag } end
  check(run("super_jump"):sub(1, 5) == "sent;", "super jump reply: " .. cv.kt_out)
  check(awoke, "physics awoken")
  check(impulse and impulse.dir.z == 1 and math.abs(impulse.mag - 80 * 8) < 1e-6,
    "an upward impulse scaled by mass * default force 8: " .. tostring(impulse and impulse.mag))
end

world() -- SP-4: unlock all perks reads the game's own perk table (Database) and AddPerk's each missing one
do
  local owned = { ["perk-a"] = true }  -- the player already has perk-a
  local rows = { { perk_id = "perk-a" }, { perk_id = "perk-b" }, { perk_id = "perk-c" } }
  Database = {
    LoadTable = function(name) return name == "perk" end,
    GetTableInfo = function(name) return name == "perk" and { LineCount = #rows } or nil end,
    GetTableLine = function(name, i) return name == "perk" and rows[i + 1] or nil end,
  }
  player.soul.HasPerk = function(_, id) return owned[id] and 1 or 0 end
  player.soul.AddPerk = function(_, id) owned[id] = true end
  local reply = run("unlock_all_perks")
  check(reply:sub(1, 5) == "done;", "unlock perks confirmed reply: " .. cv.kt_out)
  check(owned["perk-b"] and owned["perk-c"], "the two missing perks were added")
  check(reply:find("odblokowano atutów: 2", 1, true) and reply:find("już miało: 1", 1, true),
    "reports 2 added and 1 already had: " .. cv.kt_out)
  local reply2 = run("unlock_all_perks")  -- a second run, with every perk owned
  check(reply2:find("wszystkie atuty już odblokowane", 1, true), "second run: all already unlocked: " .. cv.kt_out)
  Database = nil
end

world() -- SP-4: unlock all perks fails cleanly when the game exposes no perk database
do
  Database = nil
  player.soul.HasPerk = function() return 0 end
  player.soul.AddPerk = function() end
  check(run("unlock_all_perks"):sub(1, 5) == "fail;", "no Database -> fail: " .. cv.kt_out)
end

-- SPFIX-2: GetStatLevel/GetSkillLevel is the EFFECTIVE level, which the character's state can hold below the
-- base that AdvanceTo* sets. GetStatLevelRelative/GetSkillLevelRelative are I_Soul reflection methods used by
-- quest graphs, NOT confirmed Lua level getters, so the trainer no longer uses them. For set_stat, set_skill,
-- raise_all, max_weapon_skills and max_marksmanship the rule reads only the plain level: a read at or above the
-- target is done; a read that did not reach the target (even if it grew) is Sent, with the before/after and a
-- note that the effective level is sometimes lowered by the character's state; a thrown call or an unknown name
-- is a failure. The mocks below carry NO Relative function at all.
do
  local reached, present
  local function lvl() if not present then return nil end return reached and 30 or 5 end
  local function mkworld()
    player = { id = "me", soul = {
      GetState = function() return 100 end, GetDerivedStat = function() return 150 end,
      GetSkillLevel = lvl, GetStatLevel = lvl,
      AdvanceToStatLevel = function() end, AdvanceToSkillLevel = function() end },
      actor = { GetMaxHealth = function() return 100 end } }
    System = { SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end, GetCVar = function() return nil end }
    cv = { kt_out = "" } RPG = { SkillCap = 30 }
  end
  for _, nm in ipairs({ "set_stat", "set_skill", "raise_all", "max_weapon_skills", "max_marksmanship" }) do
    present, reached = true, true mkworld()
    check(run(nm):sub(1, 5) == "done;", nm .. " with a read that reaches the target is done: " .. cv.kt_out)
    present, reached = true, false mkworld()
    local r = run(nm)
    check(r:sub(1, 5) == "sent;", nm .. " with a lowered read is Sent, not a false done/fail: " .. r)
    present, reached = false, false mkworld()
    check(run(nm):sub(1, 5) == "fail;", nm .. " on an unknown attribute is a failure: " .. cv.kt_out)
  end
  present, reached = true, false mkworld()
  local r = run("set_stat")
  check(r:find("strength", 1, true) and r:find("\xE2\x86\x92", 1, true), "the result names the attribute and the change: " .. r)
  check(r:find("stanem postaci", 1, true), "the Sent result explains the state penalty: " .. r)
end

-- A (SPFIX-1 regression): a target BELOW the current read is refused, not a false "done: 40 -> 40", and
-- AdvanceTo* is not called (the game only ever raises a level). The dumped set_stat targets level 30.
do
  local advanced = false
  player = { id = "me", soul = {
    GetState = function() return 100 end, GetDerivedStat = function() return 150 end,
    GetStatLevel = function() return 40 end, GetSkillLevel = function() return nil end,
    AdvanceToStatLevel = function() advanced = true end, AdvanceToSkillLevel = function() advanced = true end },
    actor = { GetMaxHealth = function() return 100 end } }
  System = { SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end, GetCVar = function() return nil end }
  cv = { kt_out = "" } RPG = { SkillCap = 30 }
  local r = run("set_stat")
  check(r:sub(1, 5) == "fail;", "a target below the read is a fail, not a false done: " .. r)
  check(r:find("tylko podnosi", 1, true), "it says the game only raises the level: " .. r)
  check(not advanced, "AdvanceTo* is not called for a target below the read: advanced=" .. tostring(advanced))
end

-- SPFIX-2: one attribute held below the target must NOT be counted as raised (the old else branch did, turning
-- the whole batch into a false "done"). raise_all / max_weapon_skills with one stuck attribute are Sent, never done.
do
  local base = { strength = 5, agility = 5, vitality = 5, speech = 5, prestige = 5 }
  local stuck = "strength"
  local function lvl(_, k) return base[k] end  -- effective == base, no penalty; the stuck one just never advances
  player = { id = "me", soul = {
    GetState = function() return 100 end, GetDerivedStat = function() return 150 end,
    GetStatLevel = lvl, GetSkillLevel = function() return nil end,
    AdvanceToStatLevel = function(_, k, v) if k ~= stuck then base[k] = v end end,
    AdvanceToSkillLevel = function() end },
    actor = { GetMaxHealth = function() return 100 end } }
  System = { SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end, GetCVar = function() return nil end }
  cv = { kt_out = "" } RPG = { SkillCap = 30 }
  local r = run("raise_all")
  check(r:sub(1, 5) == "sent;", "one stuck attribute makes raise-all Sent, not a false done: " .. r)
  check(r:find("bez potwierdzenia", 1, true), "it reports the unconfirmed one: " .. r)
  check(base.agility == 30, "the reachable attributes were still raised: " .. base.agility)
end
do
  local base = { fencing = 5, weapon_sword = 5, heavy_weapons = 5, weapon_large = 5, weapon_unarmed = 5, defense = 5 }
  local stuck = "fencing"
  local function lvl(_, k) return base[k] end
  player = { id = "me", soul = {
    GetState = function() return 100 end, GetDerivedStat = function() return 150 end,
    GetSkillLevel = lvl, GetStatLevel = function() return nil end,
    AdvanceToSkillLevel = function(_, k, v) if k ~= stuck then base[k] = v end end,
    AdvanceToStatLevel = function() end },
    actor = { GetMaxHealth = function() return 100 end } }
  System = { SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end, GetCVar = function() return nil end }
  cv = { kt_out = "" } RPG = { SkillCap = 30 }
  local r = run("max_weapon_skills")
  check(r:sub(1, 5) == "sent;", "one stuck combat skill makes max-weapon-skills Sent, not a false done: " .. r)
end

-- B: god mode and infinite stamina treat a max the game caps below the declared one (wounds, overload,
-- fatigue) as working - a SOFT note carried as |name:reason| (Sent), the toggle staying on - and a value that
-- keeps falling despite the write as a hard error |name=reason|.
do
  local cap, hp = 80, 50
  player = { id = "me", soul = {
    GetState = function(_, k) if k == 'health' then return hp else return 100 end end,
    SetState = function(_, k, v) if k == 'health' then hp = math.min(v, cap) end end,
    GetDerivedStat = function() return 100 end },
    actor = { GetMaxHealth = function() return 100 end } }
  System = { SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end, GetCVar = function() return nil end }
  cv = { kt_out = "" } KT2F = nil
  local r = run("player.god_mode", 1)
  check(r:find("|player.god_mode:", 1, true) and not r:find("|player.god_mode=", 1, true),
    "a capped health max is a soft note (Sent), not an error: " .. r)
  check(r:find("ogranicza maksimum", 1, true), "the soft note explains the limit: " .. r)
end
do  -- the write does nothing and health keeps falling: a real error (which the C++ side auto-offs after 20)
  local hp = 50
  player = { id = "me", soul = {
    GetState = function(_, k) if k == 'health' then return hp else return 100 end end,
    SetState = function() end, GetDerivedStat = function() return 100 end },
    actor = { GetMaxHealth = function() return 100 end } }
  System = { SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end, GetCVar = function() return nil end }
  cv = { kt_out = "" } KT2F = nil
  local r1 = run("player.god_mode", 1)
  check(not r1:find("|player.god_mode=", 1, true), "the first pass alone is not an error: " .. r1)
  hp = 40
  local r2 = run("player.god_mode", 2)
  check(r2:find("|player.god_mode=", 1, true), "falling health despite the write is an error: " .. r2)
end
do  -- infinite stamina: the game caps the max below the derived one -> soft note (Sent), not an error
  local cap, sp = 60, 30
  player = { id = "me", soul = {
    GetState = function(_, k) if k == 'stamina' then return sp else return 100 end end,
    SetState = function(_, k, v) if k == 'stamina' then sp = math.min(v, cap) end end,
    GetDerivedStat = function() return 100 end },
    actor = { GetMaxHealth = function() return 100 end } }
  System = { SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end, GetCVar = function() return nil end }
  cv = { kt_out = "" } KT2F = nil
  local r = run("player.inf_stamina", 1)
  check(r:find("|player.inf_stamina:", 1, true) and not r:find("|player.inf_stamina=", 1, true),
    "a capped stamina max is a soft note (Sent), not an error: " .. r)
end

-- UI-2 audit (SP-4 task): the write is ignored and health drops every 5th pass. Once the first drop is seen
-- the error is STICKY - held every pass, including the four passes between drops - so the state does not flicker
-- Error/Sent and the C++ error counter accumulates. Before the fix those no-drop passes returned a soft note
-- that reset the counter. A write that never raises the value is always "efekt niepotwierdzony", never the
-- unproven "działa w tym limicie".
do
  local hp = 90
  player = { id = "me", soul = {
    GetState = function(_, k) if k == 'health' then return hp else return 100 end end,
    SetState = function() end,  -- the game ignores every write
    GetDerivedStat = function() return 100 end },
    actor = { GetMaxHealth = function() return 100 end } }
  System = { SetCVar = function(k, v) if k == "kt_out" then cv[k] = v end end, GetCVar = function() return nil end }
  cv = { kt_out = "" } KT2F = nil
  -- the neutral wording before any drop is "efekt niepotwierdzony", never the unproven "działa w tym limicie"
  local first = run("player.god_mode", 1)
  check(first:find("efekt niepotwierdzony", 1, true) and not first:find("działa w tym limicie", 1, true),
    "an ignored write that never rose is unconfirmed, not a claimed limit: " .. first)
  local errors = 0
  for pass = 2, 20 do
    if pass % 5 == 0 then hp = hp - 5 end  -- a drop every fifth pass
    if run("player.god_mode", pass):find("|player.god_mode=", 1, true) then errors = errors + 1 end
  end
  -- the first drop is pass 5; from there every pass (passes 6-9 have no drop) errors while broken
  check(errors >= 15, "a drop holds the error across the passes without a drop: " .. errors)
end

print(string.format("%d checks, %d failures", n, fails)) os.exit(fails == 0 and 0 or 1)
