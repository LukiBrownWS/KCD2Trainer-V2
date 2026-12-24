-- TEST ONLY (scripts/live_companion.sh): hosts the real kt_vitals + kt_grant on a real KcdMp.Server with
-- ONE VIRTUAL PLAYER, so the whole transport (WinHTTP -> .NET listener -> companion -> answer) can be run
-- without a game client. The server's process, Lua, sockets, JSON and timers are real; the player and its
-- inventory records are stand-ins. Never install this on a server people play on.
require("kt_vitals")

local PID, NAME, CODE = 0, "KtTester", "7KTTEST234"
local SWALLOWED = "ffffffff-0000-4000-8000-00000000dead"  -- "given" but never recorded: must not count as success
local bag, commands = {}, {}

function IsPlayerConnected(pid) return pid == PID end
function IsPlayerInWorld(pid) return pid == PID end
function IsPlayerDead() return false end
function IsPlayerAdmin() return false end
function GetPlayerName() return NAME end
function GetPlayerUid() return "kt-virtual-player" end
function GetPlayerHealth() return 90 end
function GetPlayerMaxHealth() return 100 end
function GetPlayerStamina() return 70 end
function GetPlayerMaxStamina() return 100 end
function SendClientMessage(_, _, text) Log("[live] to player: " .. text) end
function GetPlayerInventory()
  local copy = {}
  for class, amount in pairs(bag) do copy[#copy + 1] = { class = class, amount = amount, health = 100, quality = 0 } end
  return copy
end
function GivePlayerItem(_, class, amount)
  if class:lower() ~= SWALLOWED then bag[class] = (bag[class] or 0) + amount end
  return true
end
function RegisterCommand(name, handler)
  commands[name] = handler
  return true
end

-- live_mode.lua (written by scripts/live_companion.sh): "code" = the player types /kt_link (older
-- trainers); "address" = NO chat command - the virtual player connects from 127.0.0.1, where the
-- test's trainer also asks from, so the companion links them by address (D14).
local okm, mode = pcall(require, "live_mode")
mode = okm and mode or "code"
function GetPlayers() return { PID } end
function GetPlayerIP(pid)
  if mode == "address" and pid == PID then return "127.0.0.1" end
  return ""
end

function OnGameModeInit()
  KtVitalsInit(KtVitalsSettings())
  if mode == "address" then
    Log("[live] virtual player linked: by address only, no /kt_link, not an admin")
  else
    commands.kt_link(PID, CODE)  -- what the player types in chat
    Log("[live] virtual player linked")
  end
end

function OnGameModeExit() KtVitalsExit() end
