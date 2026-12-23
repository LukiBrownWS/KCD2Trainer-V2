-- Runs the exact ESP scanner Lua against a MOCKED game API (not the game).
local dir = arg[1]
local fails, n = 0, 0
local function check(c, w) n = n + 1 if not c then fails = fails + 1 print("  FAIL " .. w) end end
local cvar, scans, world, wall = "", 0, {}, false
ent_terrain, ent_static = 1, 2
local function at(e, x, y, z) e.id = e.id or x * 1000 + y e.GetWorldPos = function() return { x = x, y = y, z = z or 0 } end e.GetName = function() return e.name or "ent" end return e end
System = { SetCVar = function(k, v) if k == "kt_out" then cvar = v end end,
  GetEntitiesInSphere = function() scans = scans + 1 return world end,
  GetViewCameraPos = function() return { x = 1, y = 2, z = 3 } end, GetViewCameraDir = function() return { x = 0, y = 1, z = 0 } end, GetViewCameraFov = function() return 1.05 end }
Physics = { RayWorldIntersection = function(_, _, _, what) assert(what == 3) return wall and 1 or 0 end }
ItemManager = { GetItem = function(id) if id == "wuid" then return { class = "aaaa-1" } end end }
local function soul(h, over) local s = { GetState = function() return h end, IsInCombatDanger = function() return 0 end, IsLegalToLoot = function() return 1 end } for k, v in pairs(over or {}) do s[k] = v end return s end
local function load_file(name, now)
  local f = assert(io.open(dir .. "/" .. name, "rb")) local code = f:read("a") f:close()
  if now then code = code:gsub("frame%(77%.000", "frame(" .. now) end
  cvar = "" assert(load(code, name))() return cvar
end
player = at({ id = "me", soul = soul(100), actor = {} }, 0, 0)
world = { player,
  at({ class = "NPC", name = "Kuno;|~x", human = {}, actor = { IsDead = function() return false end }, soul = soul(50, { IsInCombatDanger = function() return 1 end }) }, 5, 0),
  at({ class = "NPC", name = "trup", human = {}, actor = { IsDead = function() return true end }, soul = soul(0, { IsLegalToLoot = function() return 0 end }) }, 6, 0),
  at({ class = "Animal", name = "wolf_01", actor = {}, soul = soul(10) }, 7, 0),
  at({ class = "Animal", name = "hare", actor = {}, soul = soul(10) }, 8, 0),
  at({ class = "Horse", horse = {}, actor = {}, soul = soul(10) }, 9, 0),
  at({ class = "Stash", bLocked = false, bOpened = 1, UsesStealUiPrompt = function() return true end, HasPlayerVisibleItems = function() return false end }, 10, 0),
  at({ class = "Stash", bLocked = true, UsesStealUiPrompt = function() return false end, HasPlayerVisibleItems = function() return true end }, 11, 0),
  at({ class = "AnimDoor", bLocked = false }, 12, 0),
  at({ class = "PickableArea", GuidItemPicked = "bbbb-2" }, 13, 0),
  at({ class = "PickableItem", item = { GetId = function() return "wuid" end, CanSteal = function() return true end, CanUse = function() return false end } }, 14, 0),
  at({ class = "PickableArea", GuidItemPicked = "far" }, 60, 0),  -- beyond the loot range
  at({ class = "BasicEntity" }, 1, 1), 5 }
check(load_file("esp_frame.lua") == "no_setup", "asks for the setup: " .. cvar)
check(load_file("esp_setup.lua") == "ready", "setup: " .. cvar)
local function sweep(now) -- every part of one list
  local rows, parts = {}, 0
  repeat
    local r = load_file("esp_frame.lua", now) parts = parts + 1
    local marks, body = r:match("^esp|1%.00;2%.00;3%.00;0%.00000;1%.00000;0%.00000;1%.05000|(%d%d)|(.*)|%.$")
    if not marks then check(false, "bad part: " .. r) return rows, parts end
    check((marks:sub(1, 1) == "1") == (parts == 1), "first mark")
    for row in body:gmatch("[^~]+") do rows[#rows + 1] = row end
  until marks:sub(2, 2) == "1" or parts > 30
  return rows, parts
end
local rows, parts = sweep(1)
check(parts > 1 and #rows == 10, "ten entities in several parts: " .. #rows .. "/" .. parts)
local want = { "p;5.00;0.00;0.00;f;Kuno   x", "b;6.00;0.00;0.00;s;trup", "w;7.00;0.00;0.00;;wolf_01", "a;8.00;0.00;0.00;;hare", "h;9.00;0.00;0.00;;ent",
  "c;10.00;0.00;0.00;seo;ent", "l;11.00;0.00;0.00;;ent", "d;12.00;0.00;0.00;;ent", "g;13.00;0.00;0.00;;bbbb-2", "i;14.00;0.00;0.00;su;aaaa-1" }
for i, w in ipairs(want) do check(rows[i] == w, "row " .. i .. ": " .. tostring(rows[i])) end
check(scans == 1, "one look around per list") sweep(1.5) check(scans == 1, "not again within a second") sweep(2.1) check(scans == 2, "again after a second")
wall = true rows = sweep(2.2) check(rows[1]:find(";fn;", 1, true) and not rows[7]:find("n;", 1, true), "wall flag for characters only: " .. rows[1])
world[2].GetWorldPos = function() error("gone") end rows = sweep(2.3) check(#rows == 9, "an entity that vanished is skipped")
for i = 1, 400 do world[#world + 1] = at({ class = "PickableArea", GuidItemPicked = "h" }, 1, i / 100) end
rows = sweep(9) check(#rows == 160, "the nearest 160: " .. #rows)
player = nil check(load_file("esp_frame.lua", 10) == "no_player", "no player: " .. cvar)
print(string.format("%d checks, %d failures", n, fails)) os.exit(fails == 0 and 0 or 1)
