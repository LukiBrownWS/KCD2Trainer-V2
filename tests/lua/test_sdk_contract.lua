-- Contract between the companion (kcdmp-companion/kt_vitals) and the KCD:MP server API of 0.54.0.
--
-- tests/lua/sdk_api_054.txt is a snapshot of the signatures of exactly the functions and callbacks the
-- companion uses, taken from the official KcdMp.d.lua of 0.54.0 (source, date and SHA256 in its header and in
-- docs/DECISIONS.md D15). Two checks:
--   1. every API name the companion's sources use is in the snapshot - a new call forces a conscious audit
--      (update the snapshot with --regenerate after reading the docs for that function);
--   2. when the official KcdMp.d.lua is at hand (env KT_SDK_DEFS, or the default download folder), every
--      snapshot line equals the signature in it - so a newer SDK that changes a used function fails here.
-- Run:  lua tests/lua/test_sdk_contract.lua                         (from the repository root)
--       lua tests/lua/test_sdk_contract.lua --regenerate <KcdMp.d.lua> <note>   (rewrites the snapshot)
local SNAPSHOT = "tests/lua/sdk_api_054.txt"
local SOURCES = {
  "kcdmp-companion/kt_vitals/kt_vitals.lua",
  "kcdmp-companion/kt_vitals/kt_grant.lua",
  "kcdmp-companion/kt_vitals/kt_settings.lua",
  "kcdmp-companion/kt_vitals/kt_host_example.lua",
}
-- Names the companion defines as game mode callbacks or calls as plain globals (not through `api.`).
local EXTRA = { "OnGameModeInit", "OnGameModeExit", "OnPlayerConnect", "OnPlayerDisconnect",
                "RegisterCommand", "SetTimer", "KillTimer" }

local function read(path)
  local f = io.open(path, "rb")
  if not f then return nil end
  local s = f:read("a")
  f:close()
  return s
end

-- name -> parameter list, from `function Name(params)` lines of a LuaLS definition file
local function signatures(text)
  local out = {}
  for name, params in text:gmatch("\nfunction ([%w_]+)%(([^)]*)%)") do
    out[name] = params:gsub("%s+", " "):gsub("^ ", ""):gsub(" $", "")
  end
  return out
end

local function used_names()
  local set = {}
  for _, n in ipairs(EXTRA) do set[n] = true end
  for _, path in ipairs(SOURCES) do
    local text = read(path)
    assert(text, "cannot read " .. path .. " (run from the repository root)")
    for name in text:gmatch("%f[%w_]api%.([A-Z][%w_]*)") do set[name] = true end
  end
  local list = {}
  for n in pairs(set) do list[#list + 1] = n end
  table.sort(list)
  return list
end

if arg[1] == "--regenerate" then
  local text = assert(read(arg[2]), "cannot read " .. tostring(arg[2]))
  local sig = signatures("\n" .. text)
  local lines = { "# KcdMp.d.lua signatures of the API names used by kcdmp-companion (see test_sdk_contract.lua).",
                  "# " .. (arg[3] or "source: https://docs.kcd-mp.com/KcdMp.d.lua") }
  for _, n in ipairs(used_names()) do
    assert(sig[n], "the SDK definitions have no " .. n)
    lines[#lines + 1] = n .. "(" .. sig[n] .. ")"
  end
  local f = assert(io.open(SNAPSHOT, "wb"))
  f:write(table.concat(lines, "\n"), "\n")
  f:close()
  print("wrote " .. SNAPSHOT .. " with " .. (#lines - 2) .. " signatures")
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

local snap_text = assert(read(SNAPSHOT), "missing " .. SNAPSHOT)
local snap = {}
for line in snap_text:gmatch("[^\r\n]+") do
  if line:sub(1, 1) ~= "#" then
    local name, params = line:match("^([%w_]+)%((.*)%)$")
    check(name ~= nil, "snapshot line is not Name(params): " .. line)
    if name then snap[name] = params end
  end
end

-- 1. everything the companion uses is covered by the audited snapshot
local names = used_names()
check(#names >= 20, "the scan found the companion's API names (" .. #names .. ")")
for _, n in ipairs(names) do
  check(snap[n] ~= nil, "companion uses " .. n .. " but it is not in " .. SNAPSHOT .. " (audit it, then --regenerate)")
end
for n in pairs(snap) do
  local used = false
  for _, u in ipairs(names) do if u == n then used = true end end
  check(used, SNAPSHOT .. " lists " .. n .. " which no companion source uses (stale snapshot)")
end

-- the functions the grant path depends on are part of the contract
for _, n in ipairs({ "GetPlayers", "GetPlayerIP", "GetPlayerInventory", "GivePlayerItem", "GetItemInfo",
                     "IsPlayerAdmin", "GetPlayerUid", "GetPlayerName" }) do
  check(snap[n] ~= nil, "contract has " .. n)
end

-- 2. against the official definitions when present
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
local defs_path, defs = candidates[1], nil
for _, p in ipairs(candidates) do
  defs = read(p)
  if defs then defs_path = p break end
end
if defs then
  local sig = signatures("\n" .. defs)
  for n, params in pairs(snap) do
    check(sig[n] ~= nil, "official KcdMp.d.lua has no " .. n)
    check(sig[n] == params, n .. " changed: snapshot (" .. params .. ") vs official (" .. tostring(sig[n]) .. ")")
  end
  print(("sdk contract: compared %d signatures with %s"):format(count, defs_path))
else
  print("sdk contract: official KcdMp.d.lua not found (" .. defs_path .. ") - snapshot-only check")
end

print(("%d checks, %d failures"):format(count, failures))
os.exit(failures == 0 and 0 or 1)
