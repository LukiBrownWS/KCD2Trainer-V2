-- kt_grant - optional module of the kt_vitals companion: lets a linked player's KCD2Trainer-V2 add
-- items to THAT SAME player's inventory, through the server's own documented API, under rules the
-- SERVER OPERATOR sets. Off unless the operator enables it (KtVitalsInit{ grant = { enabled = true } }).
--
-- Documented KCD:MP server API used (docs.kcd-mp.com, Lua server functions):
--   GivePlayerItem(pid, item, amount, health, quality) - the server's authoritative gift (the /give
--     built-in is the same call); "false when not connected"; up to 5000 of a class per call
--   GetPlayerInventory(pid) - the server's records; "a GivePlayerItem ... shows here at once"
--   GetItemInfo(key) - the catalogue entry {id, name, class, category, display, weight, price}, nil when unknown
--   IsPlayerAdmin(pid), IsPlayerInWorld(pid), GetPlayerName(pid), SendClientMessage, JsonDecode, Log
-- Every one is checked at start; a missing one turns grants off with its name in the reason.
--
-- Protocol (same TCP listener and /kt_link link as kt_vitals):
--   GET  /kt/v1/capabilities              -> what this server allows this player
--   POST /kt/v1/grant  {"v":1,"request_id":"<16-32 hex>","item":"<class GUID>","amount":N,
--                       "quality":1..4|null,"health":0..100|null}
--   -> {"v":1,"ok":bool,"status":"granted"|"refused","code":..,"message":..,"request_id":..,
--       "item":..,"class":..,"name":..,"display":..,"category":..,"amount":..,"quality":..,"health":..,
--       "character":..,"confirmed":bool,"before":N,"after":N,"replayed":bool}
-- request_id makes a grant idempotent: the same id from the same player answers the first result
-- again (replayed=true) and never gives twice - a trainer that lost the reply can safely re-send.

local G = { VERSION = "1.3.0", GRANT_PATH = "/kt/v1/grant", CAPS_PATH = "/kt/v1/capabilities" }

G.REQUIRED_API = { "GivePlayerItem", "GetPlayerInventory", "GetItemInfo", "IsPlayerAdmin", "IsPlayerInWorld",
                   "GetPlayerName", "SendClientMessage", "JsonDecode", "Log" }

G.DEFAULTS = {
  enabled = false,           -- the operator must switch grants on
  who = "admins",            -- "admins" (IsPlayerAdmin) or "everyone"
  max_amount = 100,          -- per request (the server's own cap is 5000 per call)
  per_minute = 10,           -- grant requests per player per minute
  items_per_minute = 500,    -- items per player per minute
  allow_quality = true,      -- let the player choose quality 1..4 (else the class's own)
  allow_health = true,       -- let the player choose the condition 0..100 (else 100, new)
  allow_unverified = false,  -- true: give GUIDs the server catalogue does not know (no tables export)
  categories = nil,          -- nil = every category; or a list, e.g. { "Food", "Herb", "MeleeWeapon" }
  deny_categories = {},      -- e.g. { "Money", "Document" }
  deny_items = {},           -- class GUIDs (lower-case) never given
  notify_player = true,      -- a chat line to the player after each grant
  audit_log = true,          -- a server log line per grant (who, what, how many)
  cache_minutes = 15,        -- how long a request_id's result is kept for replays (at least 5)
  allow_without_uid = false, -- true: also players whose game sent no GetPlayerUid (identity by name only)
  allow_address_link = false, -- true: a link made from the request's address alone may add items (D14)
}

local GUID = "^%x%x%x%x%x%x%x%x%-%x%x%x%x%-%x%x%x%x%-%x%x%x%x%-%x%x%x%x%x%x%x%x%x%x%x%x$"

local function set_of(list)
  local s = {}
  for _, v in ipairs(list or {}) do s[tostring(v):lower()] = true end
  return s
end

local function is_int(v) return type(v) == "number" and v == math.floor(v) and v == v end

-- Merges operator settings over the defaults; unknown keys are reported, not silently ignored.
function G.settings(cfg, log)
  local s = {}
  for k, v in pairs(G.DEFAULTS) do s[k] = v end
  for k, v in pairs(cfg or {}) do
    if G.DEFAULTS[k] == nil and k ~= "categories" then
      if log then log("[kt_grant] unknown setting '" .. tostring(k) .. "' ignored") end
    else
      s[k] = v
    end
  end
  local function num(key, lo, hi)
    local n = type(s[key]) == "number" and s[key] == s[key] and s[key] or nil
    if not n then
      if log then log("[kt_grant] " .. key .. "=" .. tostring(s[key]) .. " is not a number - using " .. tostring(G.DEFAULTS[key])) end
      n = G.DEFAULTS[key]
    end
    return math.max(lo, math.min(math.floor(n), hi))
  end
  for _, key in ipairs({ "enabled", "allow_quality", "allow_health", "allow_unverified", "notify_player", "audit_log",
                         "allow_without_uid", "allow_address_link" }) do
    if s[key] ~= true and s[key] ~= false then
      if log then log("[kt_grant] " .. key .. "=" .. tostring(s[key]) .. " is not true/false - using " .. tostring(G.DEFAULTS[key])) end
      s[key] = G.DEFAULTS[key]
    end
  end
  s.per_minute = num("per_minute", 1, 1000)
  s.items_per_minute = num("items_per_minute", 1, 1000000)
  s.cache_minutes = num("cache_minutes", 5, 24 * 60)
  if s.who ~= "admins" and s.who ~= "everyone" then
    if log then log("[kt_grant] who='" .. tostring(s.who) .. "' is not 'admins' or 'everyone' - using 'admins'") end
    s.who = "admins"
  end
  s.max_amount = num("max_amount", 1, 5000)
  for _, key in ipairs({ "categories", "deny_categories", "deny_items" }) do
    if s[key] ~= nil and type(s[key]) ~= "table" then
      if log then log("[kt_grant] " .. key .. " must be a list like { \"Food\" } - ignoring " .. tostring(s[key])) end
      s[key] = G.DEFAULTS[key]
    end
  end
  s.allow = s.categories and set_of(s.categories) or nil
  s.deny_cat = set_of(s.deny_categories)
  s.deny_item = set_of(s.deny_items)
  return s
end

-- core: the kt_vitals instance (routes, identity, reply); api: the KCD:MP functions (mocks in tests).
-- memory: the request_id table; KtVitalsInit passes a global one so it survives a mode /reload in
-- the same Lua state (a replay after a reload must not give twice). Fresh when omitted.
function G.attach(core, api, cfg, memory)
  local log = api.Log or function() end
  local s = G.settings(cfg, log)
  local missing = {}
  for _, name in ipairs(G.REQUIRED_API) do
    if type(api[name]) ~= "function" then missing[#missing + 1] = name end
  end
  local self = { settings = s, missing = missing, cache = memory or {}, quota = {} }
  if s.allow_unverified and (s.allow or next(s.deny_cat) ~= nil) then
    log("[kt_grant] note: allow_unverified with category rules - items the catalogue does not know have no category "
        .. "and are refused (category_unknown)")
  end

  local function result(status, value)
    value.v = 1
    return status, value
  end
  local function refuse(status, code, message, extra)
    local v = extra or {}
    v.ok, v.status, v.code, v.message = false, "refused", code, message
    return result(status, v)
  end

  -- why grants are off for everyone right now, or nil
  local function disabled_reason()
    if #missing > 0 then return "server_api_missing", "this server lacks " .. table.concat(missing, ", ") end
    if not s.enabled then return "grant_disabled", "the server operator has not enabled item grants" end
  end

  -- A link made from the request's address alone (kt_vitals 2.3.0) shows only that someone at the
  -- player's IP asks - enough to read the player's own values, not to change their character.
  local ADDRESS_ONLY = "address_link_read_only"
  local ADDRESS_ONLY_TEXT = "a link made from your IP address alone is read-only; adding items needs proof that " ..
                            "this trainer is yours, which the server cannot get without a step in the game"
  local AMBIGUOUS_TEXT = "several players now connect from your IP address - the server cannot tell which " ..
                         "character is yours, so it adds nothing"

  -- Why THIS link may not change the character right now, or nil. An address link needs the
  -- operator's allow_address_link, and the address must still belong to exactly one connected
  -- player (checked on every request: someone joining from the same address afterwards makes it
  -- ambiguous again; the core pins the link to this player and this address already).
  local function link_reason(link)
    if not link.by_address then return nil end
    if not s.allow_address_link then return ADDRESS_ONLY, ADDRESS_ONLY_TEXT end
    local n = type(core.players_at) == "function" and core.players_at(link.ip) or nil
    if n ~= 1 then return "ambiguous_address", AMBIGUOUS_TEXT end
  end

  function self.prune(now)
    local ttl = (tonumber(s.cache_minutes) or 15) * 60000
    for k, e in pairs(self.cache) do
      if now - e.at > ttl or now < e.at then self.cache[k] = nil end
    end
    for k, q in pairs(self.quota) do
      local keep = {}
      for _, e in ipairs(q) do if now - e.at <= 60000 and now >= e.at then keep[#keep + 1] = e end end
      self.quota[k] = #keep > 0 and keep or nil
    end
  end

  local function count_of(pid, class)
    local ok, inv = pcall(api.GetPlayerInventory, pid)
    if not ok or type(inv) ~= "table" then return nil end
    local want, n = class:lower(), 0
    for _, e in ipairs(inv) do
      if type(e) == "table" and type(e.class) == "string" and e.class:lower() == want and e.id == nil then
        n = n + (tonumber(e.amount) or 0)
      end
    end
    return n
  end

  function self.capabilities(ctx)
    local code, message = disabled_reason()
    local admin = false
    if type(api.IsPlayerAdmin) == "function" then admin = api.IsPlayerAdmin(ctx.pid) == true end
    local allowed = code == nil and (s.who == "everyone" or admin)
    if code == nil and not allowed then code, message = "not_admin", "only server admins may add items here" end
    if code == nil then code, message = link_reason(ctx.link) end
    local cats
    if s.allow then
      cats = {}
      for c in pairs(s.allow) do cats[#cats + 1] = c end
      table.sort(cats)
    end
    return result(200, {
      companion = "kt_vitals", version = G.VERSION, grant = {
        enabled = code == nil, code = code, message = message, who = s.who, admin = admin,
        link = ctx.link.by_address and "address" or "code",
        max_amount = s.max_amount, per_minute = s.per_minute, items_per_minute = s.items_per_minute,
        quality = s.allow_quality == true, health = s.allow_health == true,
        unverified = s.allow_unverified == true, categories = cats,
      },
    })
  end

  function self.grant(ctx)
    local ok, req = pcall(api.JsonDecode, ctx.body)
    local v1 = ok and type(req) == "table" and req.v == 1
    local rid = v1 and req.request_id or nil
    local rid_ok = type(rid) == "string" and rid:match("^%x+$") ~= nil and #rid >= 16 and #rid <= 32
    local key = rid_ok and (core.identity(ctx.link) .. "|" .. rid:lower()) or nil
    -- A finished request answers with its own outcome FIRST - also when grants were switched off in
    -- the meantime, so a trainer that lost the reply never reads "refused" for an item it was given.
    local cached = key and self.cache[key]
    if cached then
      local v = {}
      for k, x in pairs(cached.value) do v[k] = x end
      v.replayed = true
      return cached.status, v
    end
    local code, message = disabled_reason()
    if code then return refuse(503, code, message) end
    -- not cached: a link refusal is about the link, not this request (an ambiguous address may clear)
    local lcode, lmessage = link_reason(ctx.link)
    if lcode then return refuse(403, lcode, lmessage, { request_id = type(rid) == "string" and rid or nil }) end
    if not v1 then return refuse(400, "bad_request", "not a v1 grant request") end
    if not rid_ok then return refuse(400, "bad_request_id", "request_id must be 16-32 hex characters") end
    local pid = ctx.pid
    local function final(status, value)  -- definitive outcomes are cached for replays
      self.cache[key] = { at = ctx.now, status = status, value = value }
      return status, value
    end
    if (ctx.link.uid == nil or ctx.link.uid == "") and not s.allow_without_uid then
      return final(refuse(403, "no_uid", "join through the KCD:MP launcher (your game sent no player id), or ask the operator to allow it", { request_id = rid }))
    end
    if s.who == "admins" and api.IsPlayerAdmin(pid) ~= true then
      return final(refuse(403, "not_admin", "only server admins may add items here", { request_id = rid }))
    end
    local item = req.item
    if type(item) ~= "string" or not item:match(GUID) then
      return final(refuse(400, "bad_item", "item must be a class GUID", { request_id = rid }))
    end
    local amount, quality, health = req.amount, req.quality, req.health
    if not is_int(amount) or amount < 1 or amount > s.max_amount then
      return final(refuse(400, "bad_amount", "amount must be 1.." .. s.max_amount, { request_id = rid }))
    end
    if quality ~= nil then
      if not s.allow_quality then return final(refuse(400, "quality_not_allowed", "this server does not allow choosing the quality", { request_id = rid })) end
      if not is_int(quality) or quality < 1 or quality > 4 then return final(refuse(400, "bad_quality", "quality must be 1..4", { request_id = rid })) end
    end
    if health ~= nil then
      if not s.allow_health then return final(refuse(400, "health_not_allowed", "this server does not allow choosing the condition", { request_id = rid })) end
      if not is_int(health) or health < 0 or health > 100 then return final(refuse(400, "bad_health", "condition must be 0..100", { request_id = rid })) end
    end
    local info = api.GetItemInfo(item)
    local class, category = item, nil
    if type(info) == "table" and type(info.class) == "string" then
      class, category = info.class, info.category
    elseif not s.allow_unverified then
      return final(refuse(404, "unknown_item", "this server's item catalogue does not know " .. item, { request_id = rid }))
    end
    if s.deny_item[class:lower()] or s.deny_item[item:lower()] then
      return final(refuse(403, "item_denied", "the server operator does not allow this item", { request_id = rid }))
    end
    if not category and (s.allow or next(s.deny_cat) ~= nil) then
      return final(refuse(403, "category_unknown", "the server cannot check this item's category against the operator's rules", { request_id = rid }))
    end
    if category and (s.deny_cat[category:lower()] or (s.allow and not s.allow[category:lower()])) then
      return final(refuse(403, "category_denied", "the server operator does not allow " .. category .. " items", { request_id = rid }))
    end
    -- transient refusals below are NOT cached: the same request may succeed later without a duplicate
    if not api.IsPlayerInWorld(pid) then
      return refuse(409, "not_in_world", "your character is not in the world right now", { request_id = rid })
    end
    local qkey = core.identity(ctx.link)
    local q = self.quota[qkey] or {}
    local reqs, items = 0, 0
    for _, e in ipairs(q) do
      if ctx.now - e.at <= 60000 and ctx.now >= e.at then reqs, items = reqs + 1, items + e.amount end
    end
    if reqs + 1 > s.per_minute or items + amount > s.items_per_minute then
      return refuse(429, "quota", "server limit: " .. s.per_minute .. " grants / " .. s.items_per_minute .. " items per minute", { request_id = rid })
    end
    local before = count_of(pid, class)
    local called, given = pcall(api.GivePlayerItem, pid, class, amount, health, quality)
    if not called then
      -- the outcome of a raising give is unknown: remember it so a retry can never give a second time
      pcall(log, "[kt_grant] GivePlayerItem raised: " .. tostring(given))
      local v = { ok = false, status = "unknown", code = "give_error",
                  message = "the server's GivePlayerItem failed; check your inventory", request_id = rid }
      return final(result(500, v))
    end
    if given == false then
      return refuse(410, "disconnected", "the server says you are not connected", { request_id = rid })
    end
    q[#q + 1] = { at = ctx.now, amount = amount }
    self.quota[qkey] = q
    -- The item is given now. Everything below is protected and the answer is ALWAYS cached, so an
    -- error while building it can never make a retry of this request_id give a second time.
    local built, value = pcall(function()
      local after = count_of(pid, class)
      local confirmed = before ~= nil and after ~= nil and after - before == amount
      local name = type(info) == "table" and info.name or nil
      local display = type(info) == "table" and info.display or nil
      local shown = (display and display ~= "") and display or name or class
      local character = api.GetPlayerName(pid)
      if s.notify_player then
        pcall(api.SendClientMessage, pid, 0xFFD070FF, confirmed and string.format("[kt] added %dx %s", amount, shown)
              or string.format("[kt] ordered %dx %s - NOT confirmed by the server's records", amount, shown))
      end
      if s.audit_log then
        pcall(log, string.format("[kt_grant] %s (pid %s) <- %dx %s %s q=%s h=%s confirmed=%s", tostring(character),
                                 tostring(pid), amount, tostring(name or "?"), class, tostring(quality),
                                 tostring(health), tostring(confirmed)))
      end
      return {
        ok = confirmed, status = confirmed and "granted" or "unconfirmed",
        code = confirmed and "granted" or "granted_unconfirmed",
        message = confirmed and "added and confirmed by the server's inventory records"
                            or "the server ordered the gift but its inventory records do not show it - check your inventory",
        request_id = rid, item = item, class = class, name = name, display = display, category = category,
        weight = type(info) == "table" and tonumber(info.weight) or nil,  -- the catalogue's unit weight
        amount = amount, quality = quality, health = health, character = character, confirmed = confirmed,
        before = before, after = after, replayed = false,
      }
    end)
    if not built then
      pcall(log, "[kt_grant] answer after a successful give failed: " .. tostring(value))
      value = { ok = false, status = "unconfirmed", code = "granted_unconfirmed",
                message = "the give was ordered; the server could not build the full answer - check your inventory",
                request_id = rid, item = item, class = class, category = category, amount = amount,
                quality = quality, health = health, confirmed = false, replayed = false }
    end
    return final(result(200, value))
  end

  core.add_route("GET", G.CAPS_PATH, self.capabilities)
  core.add_route("POST", G.GRANT_PATH, self.grant)
  local base_prune = core.prune
  core.prune = function(now)
    base_prune(now)
    self.prune(now)
  end
  local c, m = disabled_reason()
  log("[kt_grant] " .. G.VERSION .. ": " .. (c and ("grants OFF - " .. m) or
      ("grants ON for " .. s.who .. ", max " .. s.max_amount .. " per request")))
  return self
end

return G
