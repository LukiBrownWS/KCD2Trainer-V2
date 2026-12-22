-- kt_host_example.lua - how a KCD:MP game mode hosts the KCD2Trainer-V2 companion (kt_vitals +
-- kt_grant). Copy the marked lines into YOUR game mode (server.toml [gamemode] script); as a mode of
-- its own this file defines no world rules - it is a complete, working example.
--
-- Files next to your game mode script: kt_vitals.lua, kt_grant.lua, kt_settings.lua.

require("kt_vitals")                                   -- (1) once, at the top of your mode

function OnGameModeInit()
  KtVitalsInit(KtVitalsSettings())                     -- (2) in your OnGameModeInit (reads kt_settings.lua)
  -- ... the rest of your own OnGameModeInit ...
end

function OnPlayerConnect(pid)
  KtVitalsOnConnect(pid)                               -- (3) in your OnPlayerConnect (a reused pid drops an old link)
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
