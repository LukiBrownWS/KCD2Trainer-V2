-- TEST ONLY (scripts/probe_054_api.sh): runs the companion's real KCD:MP calls on a real KcdMp.Server that has NO
-- player connected, and logs what each returns ("[probe] name -> ..."). Unlike live_gamemode.lua nothing is stubbed:
-- GetPlayers, GetPlayerIP, GivePlayerItem, GetPlayerInventory ... are the server's own, so this shows the shapes and
-- refusals the companion's guards (type checks, `false` for a missing player) rely on. It cannot show what a real
-- connected player's GetPlayerIP / inventory looks like - that needs the game client (docs/MP_REAL_TEST_REPORT.md).
-- Never install this on a server people play on.
require("kt_vitals")

local CLASS = "0b10c7fd-5a1b-4a0f-8f0c-5c9d1a9d6e01"  -- a well-formed GUID that is not an item of the game

local function shape(v)
  if type(v) == "table" then
    local n = 0
    for _ in pairs(v) do n = n + 1 end
    return "table(" .. n .. ")"
  end
  return type(v) .. "(" .. tostring(v) .. ")"
end

local function probe(name, fn, ...)
  local ok, a = pcall(fn, ...)
  Log("[probe] " .. name .. " -> " .. (ok and shape(a) or ("ERROR " .. tostring(a))))
end

function OnGameModeInit()
  KtVitalsInit(KtVitalsSettings())
  probe("GetPlayers()", GetPlayers)
  probe("GetPlayerIP(0)", GetPlayerIP, 0)
  probe("IsPlayerConnected(0)", IsPlayerConnected, 0)
  probe("IsPlayerAdmin(0)", IsPlayerAdmin, 0)
  probe("GetPlayerName(0)", GetPlayerName, 0)
  probe("GetPlayerUid(0)", GetPlayerUid, 0)
  probe("GetPlayerInventory(0)", GetPlayerInventory, 0)
  probe("GivePlayerItem(0, class, 1)", GivePlayerItem, 0, CLASS, 1)
  probe("GetItemInfo(class)", GetItemInfo, CLASS)
  probe("GetServerTime()", GetServerTime)
  Log("[probe] done")
end

function OnGameModeExit() KtVitalsExit() end
