-- kt_host_example.lua - how a KCD:MP game mode hosts the KCD2Trainer-V2 companion (kt_vitals +
-- kt_grant). Copy the marked lines into YOUR game mode (server.toml [gamemode] script); this file is
-- only a complete, working example - as a mode of its own it defines no world rules.
--
-- Files next to your game mode script: kt_vitals.lua, kt_grant.lua (require() looks there).

require("kt_vitals")                                   -- (1) once, at the top of your mode

-- (2) the operator's settings. Grants are OFF unless enabled = true.
local KT_SETTINGS = {
  port = 27880,               -- TCP port of the companion (open/forward TCP if players join from outside)
  -- bind = "0.0.0.0",        -- default: every interface
  grant = {
    enabled = false,          -- true = players' trainers may ask for items (see who/limits below)
    who = "admins",           -- "admins" (IsPlayerAdmin) or "everyone"
    max_amount = 100,         -- per request (the server's own limit is 5000 per call)
    per_minute = 10,          -- requests per player per minute
    items_per_minute = 500,   -- items per player per minute
    allow_quality = true,     -- players may choose quality I..IV
    allow_health = true,      -- players may choose the condition 0..100
    -- categories = { "Food", "Herb", "CraftingMaterial" },  -- only these GetItemInfo categories
    deny_categories = { "Money" },                        -- never these
    -- deny_items = { "<class guid>", ... },               -- never these classes
    allow_unverified = false, -- false: only items the server's catalogue (tables export) knows
    allow_without_uid = false,-- false: players whose game sent no GetPlayerUid (no launcher) are refused
  },
}

function OnGameModeInit()
  KtVitalsInit(KT_SETTINGS)                            -- (3) in your OnGameModeInit
  -- ... the rest of your own OnGameModeInit ...
end

function OnPlayerConnect(pid)
  KtVitalsOnConnect(pid)                               -- (4a) in your OnPlayerConnect (a reused pid drops an old link)
  -- ... the rest of your own OnPlayerConnect ...
end

function OnPlayerDisconnect(pid, reason)
  KtVitalsOnDisconnect(pid)                            -- (4) in your OnPlayerDisconnect
  -- ... the rest of your own OnPlayerDisconnect ...
end

function OnGameModeExit()
  KtVitalsExit()                                       -- (5) in your OnGameModeExit (reload/stop)
  -- ... the rest of your own OnGameModeExit ...
end
