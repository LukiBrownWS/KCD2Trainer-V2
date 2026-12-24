-- Pure-Lua test of kcdmp-companion/kt_vitals/kt_freeroam.lua (the stock freeroam mode + the companion's four calls)
-- against STAND-INS for freeroam.lua and kt_vitals.lua: what is checked is the wiring (order, arguments, return
-- values, a stock mode without some callbacks), not the real mode. The real mode loading on a real
-- KcdMp.Server 0.54.0 is checked by scripts/prepare_054_test_package.sh.
-- Run: lua tests/lua/test_kt_freeroam.lua   (from the repository root)
local failures, count = 0, 0
local function check(cond, what)
  count = count + 1
  if not cond then
    failures = failures + 1
    print("  FAIL " .. what)
  end
end

local WRAPPER = os.getenv("KT_FREEROAM_WRAPPER") or "kcdmp-companion/kt_vitals/kt_freeroam.lua"  -- override: mutation checks

-- A fresh Lua environment per case: `defines` is the list of stock callbacks the stand-in freeroam defines.
local function load_wrapper(defines)
  local calls = {}
  local env = { Log = function() end }
  setmetatable(env, { __index = _G })
  env.package = { loaded = {}, preload = {} }
  env.require = function(name)
    if env.package.loaded[name] then return env.package.loaded[name] end
    local loader = env.package.preload[name]
    if not loader then error("module '" .. name .. "' not found") end
    local result = loader() or true
    env.package.loaded[name] = result
    return result
  end
  env.package.preload["freeroam"] = function()
    calls[#calls + 1] = "require freeroam"
    if defines.init then env.OnGameModeInit = function(...) calls[#calls + 1] = "stock init"; return "init-result" end end
    if defines.connect then
      env.OnPlayerConnect = function(pid, ...) calls[#calls + 1] = "stock connect " .. pid; return "connect-result" end
    end
    if defines.disconnect then
      env.OnPlayerDisconnect = function(pid, reason) calls[#calls + 1] = "stock disconnect " .. pid .. " " .. tostring(reason) end
    end
    if defines.exit then env.OnGameModeExit = function() calls[#calls + 1] = "stock exit" end end
  end
  env.package.preload["kt_vitals"] = function()
    calls[#calls + 1] = "require kt_vitals"
    env.KtVitalsSettings = function() calls[#calls + 1] = "settings"; return { port = 1 } end
    env.KtVitalsInit = function(s) calls[#calls + 1] = "companion init " .. tostring(s.port) end
    env.KtVitalsOnConnect = function(pid) calls[#calls + 1] = "companion connect " .. pid end
    env.KtVitalsOnDisconnect = function(pid) calls[#calls + 1] = "companion disconnect " .. pid end
    env.KtVitalsExit = function() calls[#calls + 1] = "companion exit" end
  end
  local chunk, err = loadfile(WRAPPER, "t", env)
  assert(chunk, err)
  chunk()
  return env, calls
end

local function joined(calls) return table.concat(calls, " | ") end

-- the stock mode is loaded first, then the companion library
do
  local _, calls = load_wrapper({ init = true, connect = true, disconnect = true })
  check(joined(calls) == "require freeroam | require kt_vitals", "stock mode first, then kt_vitals: " .. joined(calls))
end

-- companion first, stock callback second, stock return value passed through (all four callbacks)
do
  local env, calls = load_wrapper({ init = true, connect = true, disconnect = true, exit = true })
  calls[#calls + 1] = "--"
  local r = env.OnGameModeInit()
  check(r == "init-result", "OnGameModeInit returns the stock result")
  check(env.OnPlayerConnect(4, "extra") == "connect-result", "OnPlayerConnect returns the stock result")
  env.OnPlayerDisconnect(4, "quit")
  env.OnGameModeExit()
  local expected = "-- | settings | companion init 1 | stock init | companion connect 4 | stock connect 4 | "
    .. "companion disconnect 4 | stock disconnect 4 quit | companion exit | stock exit"
  local seen = joined(calls):gsub("^require freeroam | require kt_vitals | ", "")
  check(seen == expected, "call order: " .. seen)
end

-- a stock mode that defines no OnGameModeExit (freeroam 0.54.0 does not): the companion still stops cleanly
do
  local env, calls = load_wrapper({ init = true, connect = true, disconnect = true })
  calls[#calls + 1] = "--"
  local ok, err = pcall(env.OnGameModeExit)
  check(ok, "OnGameModeExit without a stock callback does not fail: " .. tostring(err))
  check(joined(calls):find("companion exit", 1, true) ~= nil, "companion exit still runs")
  check(joined(calls):find("stock exit", 1, true) == nil, "no stock exit invented")
end

-- a stock mode with no connect/disconnect/init at all: nothing fails, the companion calls still happen
do
  local env, calls = load_wrapper({})
  calls[#calls + 1] = "--"
  env.OnGameModeInit()
  check(env.OnPlayerConnect(9) == nil, "no stock connect: no result")
  env.OnPlayerDisconnect(9, "kick")
  check(joined(calls):find("companion connect 9", 1, true) ~= nil, "companion connect ran")
  check(joined(calls):find("companion disconnect 9", 1, true) ~= nil, "companion disconnect ran")
end

-- the file does not define anything beyond the four callbacks (no stray globals into the mode's namespace)
do
  local env = load_wrapper({ init = true, connect = true, disconnect = true, exit = true })
  local allowed = { Log = true, package = true, require = true, OnGameModeInit = true, OnPlayerConnect = true,
                    OnPlayerDisconnect = true, OnGameModeExit = true, KtVitalsSettings = true, KtVitalsInit = true,
                    KtVitalsOnConnect = true, KtVitalsOnDisconnect = true, KtVitalsExit = true }
  for k in pairs(env) do check(allowed[k], "unexpected global defined: " .. tostring(k)) end
end

print(string.format("%d checks, %d failures", count, failures))
os.exit(failures == 0 and 0 or 1)
