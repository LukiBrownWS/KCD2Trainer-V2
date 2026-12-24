-- kt_settings.lua - the SERVER OPERATOR's settings for the KCD2Trainer-V2 companion (kt_vitals +
-- kt_grant). Edit this file, then /reload the game mode (or restart the server).
-- Every key is optional; a wrong type is reported in the server log and replaced by the default.
return {
  port = 27880,                -- TCP port players' trainers connect to (open/forward TCP if needed)
  bind = "0.0.0.0",            -- "127.0.0.1" = only this machine (tests)
  link_ttl_minutes = 720,      -- a /kt_link expires after this many minutes (0 = until disconnect/relink)
  rate_per_second = 4,         -- HTTP requests per remote address per second (burst below)
  burst = 8,

  grant = {
    enabled = true,            -- true = players' trainers may ask the server for items
    who = "everyone",          -- "everyone" (every player, no admin rights) or "admins" (IsPlayerAdmin only)
    -- true: a trainer linked automatically by the player's IP address (no /kt_link) may add items to
    -- that player's character. Only when exactly ONE connected player comes from that address (checked
    -- again on every grant); the link stays pinned to that player and that address. Known risk: someone
    -- else at the same public address (shared network, CGNAT) could, while that player is the only one
    -- connected from it, add items to that player's character. false (or key missing) = read-only.
    allow_address_link = true,
    max_amount = 100,          -- per request (the server's own limit is 5000 per call)
    per_minute = 10,           -- grant requests per player per minute
    items_per_minute = 500,    -- items per player per minute
    allow_quality = true,      -- players may choose quality I..IV
    allow_health = true,       -- players may choose the condition 0..100
    -- categories = { "Food", "Herb", "CraftingMaterial" },  -- only these GetItemInfo categories
    deny_categories = { "Money" },                        -- never these
    deny_items = {},           -- class GUIDs never given, e.g. { "e0db7ff2-cde0-455f-9af8-ce4f39055196" }
    allow_unverified = false,  -- false: only items the server's catalogue (tables export) knows
    allow_without_uid = false, -- false: players whose game sent no GetPlayerUid (no launcher) are refused
    notify_player = true,      -- chat line to the player after each grant
    audit_log = true,          -- server log line per grant (who, what, how many, confirmed or not)
    cache_minutes = 15,        -- how long a request_id's result is remembered (no double grant; min 5)
  },
}
