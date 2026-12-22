-- Runs the exact Lua the trainer sends in Single Player against a MOCKED game API (not the game).
-- Usage: lua tests/lua/test_sp_grant.lua <dir with sp_grant.lua and sp_count.lua>
local dir = arg[1]
local fails, n = 0, 0
local function check(c, what) n = n + 1 if not c then fails = fails + 1 print("  FAIL " .. what) end end
local JASPER = "e0db7ff2-cde0-455f-9af8-ce4f39055196"
local cvar, items, created
System = { SetCVar = function(_, v) cvar = v end }
ItemManager = { GetItem = function(h) return items[h] end }
local function world(create)
  items = { a = { class = JASPER:upper(), amount = 2 }, b = { class = "other", amount = 9 } }
  created = nil
  player = { id = 1, inventory = {
    GetInventoryTable = function() local t = {} for k in pairs(items) do t[#t + 1] = k end return t end,
    CreateItem = create or function(_, id, health, amount)
      created = { id = id, health = health, amount = amount }
      items.c = { class = id, amount = amount }
      return true
    end } }
end
local function run(f) cvar = "" dofile(dir .. "/" .. f) return cvar end

world()
check(run("sp_count.lua") == "count,2", "count is case-insensitive and by class")
check(run("sp_grant.lua") == "created,2,ok", "create reply")
check(created.id == JASPER and created.health == 1 and created.amount == 5, "CreateItem(class, 1.0, 5)")
check(run("sp_count.lua") == "count,7", "2 -> 7")
world(function() return false end)
check(run("sp_grant.lua") == "created,2,false", "false reported")
world(function() error("boom") end)
check(run("sp_grant.lua") == "created,2,error", "error reported")
player = nil
check(run("sp_grant.lua") == "no_player", "no player")
print(string.format("%d checks, %d failures", n, fails))
os.exit(fails == 0 and 0 or 1)
