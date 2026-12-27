-- Runs the exact player-features Lua against a MOCKED game API (not the game).
local fails, n = 0, 0
local function check(c, w) n = n + 1 if not c then fails = fails + 1 print("  FAIL " .. w) end end
local cvar, st, buffs, travel
System = { SetCVar = function(_, v) cvar = v end }
local function world(over)
  st = { health = 20, stamina = 5, hunger = 10, exhaust = 10, alcoholism = 50 } buffs = 0
  local soul = { GetState = function(_, k) return st[k] end, SetState = function(_, k, v) st[k] = v end,
    GetDerivedStat = function() return 150 end, HealBleeding = function() end,
    AddBuff = function() buffs = buffs + 1 end, RemoveAllBuffsByGuid = function() buffs = 0 end }
  for k, v in pairs(over or {}) do soul[k] = v end
  travel = 0 player = { id = "p1", soul = soul, player = { EnableFastTravel = function() travel = travel + 1 end }, actor = { GetMaxHealth = function() return 120 end } }
end
local function run() cvar = "" dofile(arg[1] .. "/player_pass.lua") return cvar end
world()
check(run() == "ok;|", "clean reply: " .. cvar)
check(st.health == 120 and st.stamina == 150 and st.hunger == 100 and st.exhaust == 100 and st.alcoholism == 0, "states")
check(travel == 1, "fast travel") check(buffs == 1, "one buff") run() check(buffs == 1, "buff does not stack")
world({ SetState = function() end })
-- STATE-1: a failed piece is reported as |name=reason| (the game's own words carried back)
check(run():find("|player.no_hunger=", 1, true) and cvar:find("|player.no_exhaustion=", 1, true), "unchanged values are errors: " .. cvar)
world() st.health = 0
run() check(st.health == 0, "a dead character stays dead")
world({ AddBuff = function() error("x") end })
check(run():find("|god_buff=", 1, true) and st.hunger == 100, "one failure does not stop the rest: " .. cvar)
player = nil check(run() == "no_player;|", "no player")
print(string.format("%d checks, %d failures", n, fails)) os.exit(fails == 0 and 0 or 1)
