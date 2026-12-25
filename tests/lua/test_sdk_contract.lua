-- Contract between the companion (every .lua file of kcdmp-companion/kt_vitals) and the KCD:MP 0.54.0 server API.
--
-- tests/lua/sdk_api_054.txt is a snapshot of the signatures (argument and return types too) of exactly the functions
-- and callbacks the companion uses, taken from the official KcdMp.d.lua of 0.54.0 (source, date and SHA256 in its
-- header and in docs/DECISIONS.md D15). The sources are parsed (lua_scan.lua), not searched, so a call is seen
-- whether it is `api.X(...)`, a plain global `X(...)`, `pcall(X, ...)` or `api["X"]`. Checked:
--   1. the audit itself rejects unknown functions, wrong argument counts and wrong literal types (fixtures);
--   2. every global and every api.X is documented (or Lua's own, or defined by the companion) and used as documented;
--   3. the README's list of server functions and its installation steps match the code;
--   4. when the official KcdMp.d.lua is at hand, the snapshot equals it - otherwise that part is reported as SKIP.
-- Run:  lua tests/lua/test_sdk_contract.lua                         (from the repository root)
--       lua tests/lua/test_sdk_contract.lua --regenerate <KcdMp.d.lua> <note>   (rewrites the snapshot; a name the
--       official file does not have stops it, so using a function never makes it "documented")
package.path = "tests/lua/?.lua;" .. package.path
local C = require("sdk_contract")
local DIR = "kcdmp-companion/kt_vitals/"
local FILES = { "kt_vitals.lua", "kt_grant.lua", "kt_freeroam.lua", "kt_host_example.lua", "kt_settings.lua" }
local OWN = { "KtVitals", "KT_" }

local sources = {}
for _, f in ipairs(FILES) do
  sources[f] = assert(C.read(DIR .. f), "cannot read " .. DIR .. f .. " (run from the repository root)")
end

if arg[1] == "--regenerate" then
  local sdk = C.parse_definitions(assert(C.read(arg[2]), "cannot read " .. tostring(arg[2])))
  local problems, used = C.audit(sources, sdk, OWN)
  assert(#problems == 0, "the companion does not match the SDK definitions:\n  " .. table.concat(problems, "\n  "))
  local lines = {}
  for n in pairs(used) do lines[#lines + 1] = C.format(n, sdk[n]) end
  table.sort(lines)
  local f = assert(io.open(C.SNAPSHOT, "wb"))
  f:write("# KcdMp.d.lua signatures of the API names used by kcdmp-companion (see test_sdk_contract.lua).\n# ",
          arg[3] or "source: https://docs.kcd-mp.com/KcdMp.d.lua", "\n", table.concat(lines, "\n"), "\n")
  f:close()
  print("wrote " .. C.SNAPSHOT .. " with " .. #lines .. " signatures")
  os.exit(0)
end

local failures, count = 0, 0
local function check(cond, what)
  count = count + 1
  if not cond then
    failures = failures + 1
    print("  FAIL " .. what)
  end
end

local sdk, bad = C.parse_snapshot(assert(C.read(C.SNAPSHOT), "missing " .. C.SNAPSHOT))
check(#bad == 0, "snapshot lines not in the form Name(param: type) -> type: " .. table.concat(bad, " | "))

-- 1. the audit catches what it is there to catch
local function audited(code)
  return table.concat((C.audit({ ["fixture.lua"] = code }, sdk, OWN)), "\n")
end
local function rejects(code, expected)
  local got = audited(code)
  check(got:find(expected, 1, true) ~= nil, "audit must reject `" .. code .. "` with '" .. expected .. "', got: " .. got)
end
local function accepts(code)
  local got = audited(code)
  check(got == "", "audit must accept `" .. code .. "`, got: " .. got)
end
rejects("GetPlayerSecrets(1)", "unknown global GetPlayerSecrets")
rejects("local api = ... api.GetPlayerSecrets(1)", "unknown function api.GetPlayerSecrets")
rejects("local api = ... local f = api.GetPlayerSecrets", "unknown function api.GetPlayerSecrets")
rejects("local api = ... pcall(api.GetPlayerSecrets, 1)", "unknown function api.GetPlayerSecrets")
rejects('local api = ... api["GetPlayerSecrets"](1)', "unknown function api.GetPlayerSecrets")
rejects("local api = { GetPlayerSecrets = GetPlayerSecrets }", "api.GetPlayerSecrets is not a documented")
rejects("local api = { GetPlayerName = GetPlayerUid }", "api.GetPlayerName is not wired to the global GetPlayerName")
rejects("local api = { Log = Log } api.GetPlayerName(1)", "api.GetPlayerName is used but never wired in")
rejects("_G.GetPlayerSecrets(1)", "unknown global _G")
rejects("load('GetPlayerSecrets()')()", "unknown global load")
rejects("function OnPlayerTeleport() end", "defines the undocumented global OnPlayerTeleport")
rejects("function GetPlayerName() end", "overwrites the server's GetPlayerName")
rejects("KtVitalsStart()", "KtVitalsStart is not defined by any companion source")
rejects("GetPlayerName()", "GetPlayerName needs at least 1 argument(s), given 0")
rejects("GetPlayers(1)", "GetPlayers takes 0 argument(s), given 1")
rejects("GetPlayerName('Henry')", "GetPlayerName: argument 1 (pid) is string, documented number")
rejects("pcall(SendClientMessage, 1, 'red', 'x')", "SendClientMessage: argument 2 (color) is string, documented number")
rejects("GivePlayerItem(1, nil, 5)", "GivePlayerItem: argument 2 (item) is nil, documented string|number")
rejects("SetTimer('tick', 50)", "SetTimer: argument 1 (fn) is string, documented function")
accepts("GivePlayerItem(1, 'x', 5, nil, 3) GivePlayerItem(1, 'x') Log('a', 1, {}) SetTimer(function() end, 50, true)")
accepts("-- GetPlayerSecrets()\nlocal s = 'GetPlayerSecrets()' local GetPlayerSecrets = 1 Log(s, GetPlayerSecrets)")
accepts("local function f(...) return GetPlayerName(...) end f(1)")

-- 2. the companion's own files
local problems, used, scans = C.audit(sources, sdk, OWN)
for _, p in ipairs(problems) do check(false, p) end
check(#problems == 0, "the companion uses the KCD:MP API as documented")
local n_used = 0
for n in pairs(used) do
  n_used = n_used + 1
  check(sdk[n] ~= nil, n .. " is in the snapshot")
end
check(n_used >= 20, "the scan found the companion's API names (" .. n_used .. ")")
for n in pairs(sdk) do check(used[n], C.SNAPSHOT .. " lists " .. n .. " which no companion source uses (stale snapshot)") end
for _, n in ipairs({ "GetPlayers", "GetPlayerIP", "GetPlayerInventory", "GivePlayerItem", "GetItemInfo", "IsPlayerAdmin",
                     "GetPlayerUid", "GetPlayerName" }) do
  check(sdk[n] ~= nil, "contract has " .. n .. " (the grant path depends on it)")
end
-- `api[name]` hides the name from the audit: only the start checks do it, each over its module's REQUIRED_API
for path, r in pairs(scans) do
  local n = 0
  for _, d in ipairs(r.dynamic) do if d.base == "api" then n = n + 1 end end
  check(n == ((path == "kt_grant.lua" or path == "kt_vitals.lua") and 1 or 0), path .. ": " .. n .. " dynamic api[...] lookups")
end
package.path = DIR .. "?.lua;" .. package.path
for _, m in ipairs({ "kt_vitals", "kt_grant" }) do
  for _, n in ipairs(require(m).REQUIRED_API) do check(sdk[n] ~= nil, m .. " requires the documented " .. n) end
end

-- 3. what the operator is told: README and the host example
local readme = assert(C.read(DIR .. "README.md"))
local V, Gr = require("kt_vitals"), require("kt_grant")
check(readme:find("# kt_vitals " .. V.VERSION:match("^%d+%.%d+") .. " + kt_grant " .. Gr.VERSION:match("^%d+%.%d+"), 1, true),
      "README title names the versions of the code")
for v in readme:gmatch("%[kt_grant%] (%d+%.%d+%.%d+)") do check(v == Gr.VERSION, "README quotes kt_grant " .. v) end
local list = readme:match("Wykorzystane API serwera.-\n(.-)\n%- ") or ""
local documented = {}
for n in list:gmatch("`([%w_]+)") do
  documented[n] = true
  check(used[n], "README lists " .. n .. " which the companion does not use")
end
for n in pairs(used) do
  if not n:match("^On%u") then check(documented[n], "README's list of server functions lacks " .. n) end
end
local steps, example = 0, scans["kt_host_example.lua"]
local install = readme:match("5 oznaczonych linii.-\n(.-)\n4%. ") or ""
for call in install:gmatch("%- `([%w_]+)%(") do
  steps = steps + 1
  local found = false
  for _, c in ipairs(example.calls) do found = found or c.path == call end
  check(found, "installation step " .. call .. " is in kt_host_example.lua")
end
check(steps == 5, "README's installation has the five lines (" .. steps .. ")")
for i = 1, 5 do check(sources["kt_host_example.lua"]:find("-- (" .. i .. ")", 1, true), "kt_host_example.lua marks line " .. i) end
local pack = assert(C.read("scripts/package_companion.sh"))
for _, f in ipairs(FILES) do
  check(readme:find("`" .. f .. "`", 1, true), "README describes " .. f)
  check(select(2, pack:gsub(f:gsub("%.", "%%."), "")) >= 2, "the operator's package has " .. f .. " and its checksum")
end

-- 4. against the official definitions when present
local candidates = {}
if os.getenv("KT_SDK_DEFS") then candidates[#candidates + 1] = os.getenv("KT_SDK_DEFS") end
local function add_home(home)
  if home and home ~= "" then
    candidates[#candidates + 1] = home:gsub("\\", "/") .. "/Downloads/kcdmp-054-docs/KcdMp.d.lua"
  end
end
add_home(os.getenv("USERPROFILE"))
if os.getenv("USERNAME") then add_home("C:/Users/" .. os.getenv("USERNAME")) end
add_home(os.getenv("HOME"))
local localapp = os.getenv("LOCALAPPDATA") -- the MSYS shell of test.sh has no USERPROFILE
if localapp then add_home((localapp:gsub("\\", "/"):gsub("/AppData/Local/?$", ""))) end
local defs, defs_path
for _, p in ipairs(candidates) do
  defs, defs_path = C.read(p), p
  if defs then break end
end
if defs then
  local official, n = C.parse_definitions(defs), 0
  for name, sig in pairs(sdk) do
    n = n + 1
    local now = official[name] and C.format(name, official[name]) or "(not in the file)"
    check(now == C.format(name, sig), name .. " changed: snapshot " .. C.format(name, sig) .. " vs official " .. now)
  end
  print(("sdk contract: %d signatures equal to %s"):format(n, defs_path))
else
  print("[SKIP] sdk contract: official KcdMp.d.lua not found (KT_SDK_DEFS) - the snapshot was not compared with it")
end

print(("%d checks, %d failures"):format(count, failures))
os.exit(failures == 0 and 0 or 1)
