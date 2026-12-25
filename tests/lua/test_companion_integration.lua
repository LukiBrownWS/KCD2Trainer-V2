-- The companion's real files working together (kt_host_example / kt_freeroam -> kt_vitals -> kt_grant, with the
-- shipped kt_settings.lua) in a strict SIMULATED game mode host (kcdmp_sim.lua): no real server, no real player.
-- Run: lua tests/lua/test_companion_integration.lua   (from the repository root)
package.path = "tests/lua/?.lua;" .. package.path
local C, Sim = require("sdk_contract"), require("kcdmp_sim")
local DIR = os.getenv("KT_COMPANION_DIR") or "kcdmp-companion/kt_vitals/"  -- override: mutation checks

local failures, count = 0, 0
local function check(cond, what)
  count = count + 1
  if not cond then
    failures = failures + 1
    print("  FAIL " .. what)
  end
end

local JASPER, COIN, UNKNOWN = "e0db7ff2-cde0-455f-9af8-ce4f39055196", "5ef63059-322e-4e1b-abe8-926e100c770e",
                              "0b10c7fd-5a1b-4a0f-8f0c-5c9d1a9d6e01"
local CODE, IP = "01Z0ZABJPX", "203.0.113.7"
local STOCK = "function OnGameModeInit() Log('stock init') end function OnPlayerConnect(pid) Log('stock connect ' .. pid) end "
              .. "function OnPlayerDisconnect(pid) Log('stock disconnect ' .. pid) end"

local function host(mode, extra)
  local opts = { dir = DIR, stock = mode == "kt_freeroam" and STOCK or nil }
  for k, v in pairs(extra or {}) do opts[k] = v end
  local s = Sim.new(opts)
  s.catalogue[JASPER] = { class = JASPER, name = "bsmt_jaspis", display = "Jasper", category = "CraftingMaterial", weight = 0.55 }
  s.catalogue[COIN] = { class = COIN, name = "money", display = "Groschen", category = "Money", weight = 0 }
  return s
end
local function join(s, pid, name, ip)
  s.players[pid] = { name = name, ip = ip, uid = "uid-" .. name, in_world = true, admin = false, health = 80, stamina = 60, bag = {} }
  s.env.OnPlayerConnect(pid)
end
local function grant(s, id, item, amount)
  return s.http(IP, "POST", "/kt/v1/grant", CODE, ('{"v":1,"request_id":"%s","item":"%s","amount":%d}'):format(id, item, amount))
end
local function has(text, part) return text ~= nil and text:find(part, 1, true) ~= nil end

for _, mode in ipairs({ "kt_host_example", "kt_freeroam" }) do
  local s = host(mode)
  local ok, err = pcall(s.start, mode)
  check(ok, mode .. ": starts: " .. tostring(err))
  check(s.open_ports() == "0.0.0.0:27880", mode .. ": listens where the shipped settings say: " .. s.open_ports())
  check(s.logged("[kt_grant] 1.3.0: grants ON for everyone, max 100 per request"), mode .. ": the shipped policy is on")
  for _, l in ipairs(s.log) do
    check(not (l:find("unknown setting") or l:find("not valid") or l:find("using")), mode .. ": the shipped settings are accepted: " .. l)
  end
  check(s.commands.kt_link and s.commands.kt_unlink, mode .. ": both chat commands are registered")

  join(s, 0, "Henry", IP)
  local st, body = s.http(IP, "GET", "/kt/v1/vitals", CODE)
  check(st == 200 and has(body, '"health":80'), mode .. ": vitals by address: " .. tostring(st) .. " " .. tostring(body))
  st, body = s.http(IP, "GET", "/kt/v1/capabilities", CODE)
  check(st == 200 and has(body, '"enabled":true') and has(body, '"link":"address"'), mode .. ": capabilities: " .. tostring(body))
  st, body = grant(s, "00112233445566778899aabbccddeef0", JASPER, 5)
  check(st == 200 and has(body, '"status":"granted"') and has(body, '"confirmed":true') and has(body, '"after":5'),
        mode .. ": Jasper x5: " .. tostring(st) .. " " .. tostring(body))
  st, body = grant(s, "00112233445566778899aabbccddeef0", JASPER, 5)
  check(has(body, '"replayed":true') and s.players[0].bag[JASPER] == 5, mode .. ": the same request gives once")
  s.now = s.now + 5000
  st, body = grant(s, "00112233445566778899aabbccddeef1", COIN, 1)
  check(has(body, "category_denied") and s.players[0].bag[COIN] == nil, mode .. ": Money is refused: " .. tostring(body))
  st, body = grant(s, "00112233445566778899aabbccddeef2", UNKNOWN, 1)
  check(has(body, "unknown_item") and s.players[0].bag[UNKNOWN] == nil, mode .. ": an unknown GUID is refused: " .. tostring(body))
  s.now = s.now + 5000
  st, body = s.http(IP, "GET", "/kt/v1/inventory", CODE)
  check(st == 200 and has(body, JASPER), mode .. ": the inventory shows the grant")
  st, body = s.http("198.51.100.9", "GET", "/kt/v1/vitals", CODE)
  check(st == 403, mode .. ": the code answers only from the player's address")

  -- the pid goes to somebody else: the old trainer must not see them
  s.env.OnPlayerDisconnect(0, "quit")
  s.players[0] = nil
  join(s, 0, "Hans", "198.51.100.9")
  s.now = s.now + 5000
  st, body = s.http(IP, "GET", "/kt/v1/vitals", CODE)
  check(st == 403 and not has(body, "health"), mode .. ": a reused pid is not the old player: " .. tostring(st))
  if mode == "kt_freeroam" then
    check(s.logged("stock init") and s.logged("stock connect 0") and s.logged("stock disconnect 0"), "freeroam's own callbacks still run")
  end

  s.env.OnGameModeExit()
  check(s.open_ports() == "" and next(s.timers) == nil, mode .. ": exit closes the port and the timer")
  check(pcall(s.env.OnGameModeInit) and s.open_ports() == "0.0.0.0:27880", mode .. ": starts again after an exit (/reload)")
  check(#s.violations == 0, mode .. ": only documented calls: " .. table.concat(s.violations, "; "))
end

-- a server that lacks one of the functions: the game mode itself must still start, and the companion must say so
local GRANT = {}
do
  package.path = DIR .. "?.lua;" .. package.path
  for _, n in ipairs(require("kt_grant").REQUIRED_API) do GRANT[n] = true end
end
local names = {}
for n in pairs((C.parse_snapshot(C.read(C.SNAPSHOT)))) do if not n:match("^On%u") then names[#names + 1] = n end end
table.sort(names)
for _, name in ipairs(names) do
  local s = host("kt_host_example", { without = { [name] = true } })
  local ok, err = pcall(s.start, "kt_host_example")
  check(ok, "without " .. name .. ": OnGameModeInit does not raise: " .. tostring(err))
  if ok then
    local joined, why = pcall(join, s, 0, "Henry", IP)
    check(joined, "without " .. name .. ": OnPlayerConnect does not raise: " .. tostring(why))
    local open = s.open_ports() ~= ""
    if open then
      local st, body = s.http(IP, "GET", "/kt/v1/vitals", CODE)
      check(st ~= nil, "without " .. name .. ": an open port answers")
      st, body = grant(s, "00112233445566778899aabbccddeef3", JASPER, 5)
      check(st ~= nil, "without " .. name .. ": a grant request is answered")
      if GRANT[name] then check(not has(body, '"status":"granted"'), "without " .. name .. ": nothing is granted") end
    end
    if s.commands.kt_link then
      local typed, raised = pcall(s.commands.kt_link, 0, "7KTTEST234")
      check(typed, "without " .. name .. ": /kt_link does not raise: " .. tostring(raised))
    end
    if name ~= "Log" and (GRANT[name] or name == "RegisterCommand" or not open) then
      check(s.logged("lacks " .. name), "without " .. name .. ": the log names it")
    end
    check(pcall(s.env.OnGameModeExit) and s.open_ports() == "", "without " .. name .. ": exit is clean")
  end
  check(#s.violations == 0, "without " .. name .. ": " .. table.concat(s.violations, "; "))
end

print(string.format("%d checks, %d failures", count, failures))
os.exit(failures == 0 and 0 or 1)
