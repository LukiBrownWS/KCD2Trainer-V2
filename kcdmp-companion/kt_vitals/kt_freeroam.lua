-- kt_freeroam.lua - KCD:MP's stock freeroam mode with the KCD2Trainer-V2 companion (kt_vitals + kt_grant) hosted
-- in it, for a server you run yourself: point `[gamemode] script` at this file. freeroam.lua stays untouched next to
-- it (a server update replaces it without losing anything here); this file only adds the four calls of
-- kt_host_example.lua around the stock mode's own callbacks. Written for KCD:MP 0.54.0 (protocol 138); it uses no
-- API of its own, only the callbacks freeroam.lua already defines.
--
-- Files next to this script (the server's `gamemodes/` folder): freeroam.lua (stock), kt_vitals.lua, kt_grant.lua,
-- kt_settings.lua. The stock mode's client scripts live in gamemodes/freeroam/client, so server.toml needs
-- `[client] scripts = "gamemodes/freeroam/client"` (scripts/prepare_054_test_package.sh writes it).

require("freeroam")   -- the stock mode: defines OnGameModeInit, OnPlayerConnect, OnPlayerDisconnect, ...
require("kt_vitals")

-- What the stock mode (or any mode loaded before this one) already defined; nil when it defines none.
local stock = {
  init = OnGameModeInit,
  connect = OnPlayerConnect,
  disconnect = OnPlayerDisconnect,
  exit = OnGameModeExit,
}

-- The companion's call comes first in each callback, as in kt_host_example.lua; the stock callback's own
-- return value is passed through unchanged.
function OnGameModeInit(...)
  KtVitalsInit(KtVitalsSettings())
  if stock.init then return stock.init(...) end
end

function OnPlayerConnect(pid, ...)
  KtVitalsOnConnect(pid)   -- a reused pid drops an old link
  if stock.connect then return stock.connect(pid, ...) end
end

function OnPlayerDisconnect(pid, reason, ...)
  KtVitalsOnDisconnect(pid)
  if stock.disconnect then return stock.disconnect(pid, reason, ...) end
end

function OnGameModeExit(...)
  KtVitalsExit()
  if stock.exit then return stock.exit(...) end
end
