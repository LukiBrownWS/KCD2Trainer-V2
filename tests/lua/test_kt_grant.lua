-- Pure-Lua tests of kcdmp-companion/kt_vitals/kt_grant.lua over kt_vitals' router, against a
-- MOCKED KCD:MP API (lua 5.4). These are mock tests, not tests against a real server.
-- Run: lua tests/lua/test_kt_grant.lua   (from the repository root)
package.path = "kcdmp-companion/kt_vitals/?.lua;" .. package.path
local V = require("kt_vitals")
local G = require("kt_grant")

local failures, count = 0, 0
local function check(cond, what)
  count = count + 1
  if not cond then
    failures = failures + 1
    print("  FAIL " .. what)
  end
end

-- minimal JSON (the real server provides JsonEncode/JsonDecode)
local encode
local function enc_str(s) return '"' .. s:gsub('[%c"\\]', function(c) return string.format("\\u%04x", c:byte()) end) .. '"' end
encode = function(v)
  local t = type(v)
  if t == "nil" then return "null" end
  if t == "boolean" or t == "number" then return tostring(v) end
  if t == "string" then return enc_str(v) end
  if #v > 0 then
    local parts = {}
    for _, x in ipairs(v) do parts[#parts + 1] = encode(x) end
    return "[" .. table.concat(parts, ",") .. "]"
  end
  local keys = {}
  for k in pairs(v) do keys[#keys + 1] = k end
  table.sort(keys)
  local parts = {}
  for _, k in ipairs(keys) do parts[#parts + 1] = enc_str(k) .. ":" .. encode(v[k]) end
  return "{" .. table.concat(parts, ",") .. "}"
end
local function decode(s)
  local i = 1
  local function ws() i = s:find("[^ \t\r\n]", i) or #s + 1 end
  local value
  local function str()
    local j = i + 1
    local out = {}
    while true do
      local c = s:sub(j, j)
      if c == "" then error("unterminated") end
      if c == '"' then i = j + 1; return table.concat(out) end
      if c == "\\" then
        local e = s:sub(j + 1, j + 1)
        if e == "u" then out[#out + 1] = string.char(tonumber(s:sub(j + 2, j + 5), 16) % 256); j = j + 6
        else out[#out + 1] = ({ n = "\n", t = "\t", r = "\r" })[e] or e; j = j + 2 end
      else out[#out + 1] = c; j = j + 1 end
    end
  end
  value = function()
    ws()
    local c = s:sub(i, i)
    if c == "{" then
      i = i + 1; local o = {}; ws()
      if s:sub(i, i) == "}" then i = i + 1; return o end
      while true do
        ws(); local k = str(); ws(); assert(s:sub(i, i) == ":"); i = i + 1
        o[k] = value(); ws()
        local d = s:sub(i, i); i = i + 1
        if d == "}" then return o end
        assert(d == ",", "bad object")
      end
    elseif c == "[" then
      i = i + 1; local a = {}; ws()
      if s:sub(i, i) == "]" then i = i + 1; return a end
      while true do
        a[#a + 1] = value(); ws()
        local d = s:sub(i, i); i = i + 1
        if d == "]" then return a end
        assert(d == ",", "bad array")
      end
    elseif c == '"' then return str()
    elseif s:sub(i, i + 3) == "true" then i = i + 4; return true
    elseif s:sub(i, i + 4) == "false" then i = i + 5; return false
    elseif s:sub(i, i + 3) == "null" then i = i + 4; return nil
    else
      local n = s:match("^-?%d+%.?%d*[eE]?[-+]?%d*", i)
      if not n or n == "" then error("bad value at " .. i) end
      i = i + #n
      return tonumber(n)
    end
  end
  local v = value()
  ws()
  if i <= #s then error("trailing") end
  return v
end

local SWORD = "a1b2c3d4-0000-4000-8000-000000000001"
local APPLE = "a1b2c3d4-0000-4000-8000-000000000002"
local COIN = "a1b2c3d4-0000-4000-8000-000000000003"
-- The real KCD2 1.5.6 class of "Jaspis"/"Jasper" (Tables.pak item__dlc.xml: CraftingMaterial
-- bsmt_jaspis, Weight 0.55) - the user's BSP reference case. Mock catalogue values mirror it.
local JASPER = "e0db7ff2-cde0-455f-9af8-ce4f39055196"
local CODE = "01Z0ZABJPX"

local function mock()
  local api = { messages = {}, logs = {}, gives = {}, players = {}, inv = {}, admins = {} }
  api.SendClientMessage = function(pid, _, text) api.messages[#api.messages + 1] = { pid = pid, text = text } end
  api.GetPlayerName = function(pid) return api.players[pid] and api.players[pid].name end
  api.GetPlayerUid = function(pid) return api.players[pid] and api.players[pid].uid or "" end
  api.IsPlayerConnected = function(pid) return api.players[pid] ~= nil end
  api.IsPlayerInWorld = function(pid) return api.players[pid] and api.players[pid].in_world or false end
  api.IsPlayerDead = function() return false end
  api.GetPlayerHealth = function() return 80 end
  api.GetPlayerMaxHealth = function() return 100 end
  api.GetPlayerStamina = function() return 50 end
  api.GetPlayerMaxStamina = function() return 100 end
  api.IsPlayerAdmin = function(pid) return api.admins[pid] == true end
  api.Log = function(line) api.logs[#api.logs + 1] = line end
  api.time = 0
  api.GetServerTime = function() return api.time end
  api.JsonEncode = encode
  api.JsonDecode = decode
  api.catalogue = {
    [SWORD:lower()] = { id = 1, name = "sword_hunting", class = SWORD, category = "MeleeWeapon", display = "Hunting Sword" },
    [APPLE:lower()] = { id = 2, name = "apple", class = APPLE, category = "Food", display = "Apple" },
    [COIN:lower()] = { id = 3, name = "coin", class = COIN, category = "Money", display = "Groschen" },
    [JASPER:lower()] = { id = 4, name = "bsmt_jaspis", class = JASPER, category = "CraftingMaterial", display = "Jasper", weight = 0.55 },
  }
  api.GetItemInfo = function(key) return api.catalogue[tostring(key):lower()] end
  api.GetPlayerInventory = function(pid)
    local out = {}
    for class, n in pairs(api.inv[pid] or {}) do out[#out + 1] = { class = class, amount = n, health = 100 } end
    return out
  end
  api.GivePlayerItem = function(pid, item, amount, health, quality)
    if not api.players[pid] then return false end
    api.gives[#api.gives + 1] = { pid = pid, item = item, amount = amount, health = health, quality = quality }
    -- like the server: "an unknown key is logged and nothing happens" (still returns true)
    if not api.no_records and api.catalogue[tostring(item):lower()] then
      api.inv[pid] = api.inv[pid] or {}
      api.inv[pid][item] = (api.inv[pid][item] or 0) + amount
    end
    return true
  end
  return api
end

local function setup(cfg, who_admin)
  local api = mock()
  api.players[7] = { name = "Henry", uid = "u-henry", in_world = true }
  if who_admin then api.admins[7] = true end
  local core = V.new(api, { rate_per_second = 1000, burst = 1000 })  -- the per-address limiter has its own tests
  local grant = G.attach(core, api, cfg)
  core.link(7, CODE)
  return api, core, grant
end

local function post(core, body, code, now)
  local head = "POST /kt/v1/grant HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\n" ..
               (code ~= false and ("X-KT-Link: " .. (code or CODE) .. "\r\n") or "") .. "\r\n"
  local status, text = core.handle(head, "10.0.0.1", now or 1000, body)
  return status, decode(text)
end
local function get_caps(core, now)
  local status, text = core.handle("GET /kt/v1/capabilities HTTP/1.1\r\nX-KT-Link: " .. CODE .. "\r\n\r\n", "10.0.0.1", now or 1000, "")
  return status, decode(text)
end
local function req(t)
  local r = { v = 1, request_id = "0123456789abcdef", item = SWORD, amount = 1 }
  for k, v in pairs(t or {}) do r[k] = v end
  return encode(r)
end

do -- 1 item, everyone allowed: granted, confirmed by the inventory, matching class, chat + audit line
  local api, core = setup({ enabled = true, who = "everyone" })
  local st, r = post(core, req())
  check(st == 200 and r.ok and r.status == "granted", "single grant ok")
  check(r.code == "granted" and r.confirmed == true and r.before == 0 and r.after == 1, "confirmed by inventory delta")
  check(r.class == SWORD and r.item == SWORD and r.name == "sword_hunting", "server class matches the requested definition")
  check(r.character == "Henry", "bound to the linked character")
  check(#api.gives == 1 and api.gives[1].pid == 7 and api.gives[1].amount == 1, "GivePlayerItem called once for pid 7")
  check(api.messages[#api.messages].text:find("added 1x Hunting Sword", 1, true), "player notified")
  check(api.logs[#api.logs]:find("Henry", 1, true) and api.logs[#api.logs]:find("1x sword_hunting", 1, true), "audit log line")
end

do -- amount, quality and condition are passed through
  local api, core = setup({ enabled = true, who = "everyone" })
  local st, r = post(core, req({ item = APPLE, amount = 25, quality = 3, health = 80, request_id = "1111111111111111" }))
  check(st == 200 and r.amount == 25 and r.quality == 3 and r.health == 80, "amount/quality/health echoed")
  check(api.gives[1].amount == 25 and api.gives[1].quality == 3 and api.gives[1].health == 80, "given with quality/health")
  check(r.after - r.before == 25, "25 confirmed")
end

do -- duplicate request id: replayed, never given twice (also after a reconnect/relink)
  local api, core = setup({ enabled = true, who = "everyone" })
  post(core, req({ request_id = "aaaaaaaaaaaaaaaa" }))
  local st, r = post(core, req({ request_id = "AAAAAAAAAAAAAAAA" }), nil, 2000)
  check(st == 200 and r.replayed == true and #api.gives == 1, "duplicate replayed, not re-given")
  -- reconnect: new pid, same person (uid), same trainer code relinked
  core.unlink(7)
  api.players[7] = nil
  api.players[9] = { name = "Henry", uid = "u-henry", in_world = true }
  core.link(9, CODE)
  st, r = post(core, req({ request_id = "aaaaaaaaaaaaaaaa" }), nil, 3000)
  check(st == 200 and r.replayed == true and #api.gives == 1, "replay survives a reconnect (keyed by uid)")
  st, r = post(core, req({ request_id = "bbbbbbbbbbbbbbbb" }), nil, 4000)
  check(st == 200 and r.replayed == false and #api.gives == 2 and api.gives[2].pid == 9, "new request after reconnect goes to the new pid")
end

do -- invalid id / amount / quality / health / request id / body
  local api, core = setup({ enabled = true, who = "everyone", max_amount = 50 })
  local st, r = post(core, req({ item = "sword", request_id = "1000000000000001" }))
  check(st == 400 and r.code == "bad_item", "non-GUID refused")
  st, r = post(core, req({ item = "ffffffff-ffff-4fff-8fff-ffffffffffff", request_id = "1000000000000002" }))
  check(st == 404 and r.code == "unknown_item", "GUID unknown to the server catalogue refused")
  st, r = post(core, req({ amount = 0, request_id = "1000000000000003" }))
  check(st == 400 and r.code == "bad_amount", "amount 0 refused")
  st, r = post(core, req({ amount = 51, request_id = "1000000000000004" }))
  check(st == 400 and r.code == "bad_amount" and r.message:find("1..50", 1, true), "amount over max refused with the limit")
  st, r = post(core, req({ amount = 1.5, request_id = "1000000000000005" }))
  check(st == 400 and r.code == "bad_amount", "fractional amount refused")
  st, r = post(core, req({ quality = 5, request_id = "1000000000000006" }))
  check(st == 400 and r.code == "bad_quality", "quality 5 refused")
  st, r = post(core, req({ health = 101, request_id = "1000000000000007" }))
  check(st == 400 and r.code == "bad_health", "health 101 refused")
  st, r = post(core, req({ request_id = "short" }))
  check(st == 400 and r.code == "bad_request_id", "short request id refused")
  st, r = post(core, "not json")
  check(st == 400 and r.code == "bad_request", "garbage body refused")
  st, r = post(core, encode({ v = 2, request_id = "1000000000000008", item = SWORD, amount = 1 }))
  check(st == 400 and r.code == "bad_request", "unknown protocol version refused")
  check(#api.gives == 0, "nothing given on any invalid request")
end

do -- not configured / disabled / admins only / not linked / missing API
  local api, core = setup({})  -- grant settings present but enabled defaults to false
  local st, r = post(core, req())
  check(st == 503 and r.code == "grant_disabled", "disabled by default")
  local _, caps = get_caps(core)
  check(caps.grant.enabled == false and caps.grant.code == "grant_disabled", "capabilities say disabled")

  api, core = setup({ enabled = true })  -- who defaults to admins
  st, r = post(core, req())
  check(st == 403 and r.code == "not_admin", "non-admin refused under who=admins")
  _, caps = get_caps(core)
  check(caps.grant.enabled == false and caps.grant.code == "not_admin", "capabilities: not admin")
  api, core = setup({ enabled = true }, true)
  st, r = post(core, req({ request_id = "2000000000000001" }))
  check(st == 200 and r.ok, "admin allowed under who=admins")
  _, caps = get_caps(core)
  check(caps.grant.enabled == true and caps.grant.max_amount == 100 and caps.grant.quality == true, "capabilities: enabled")

  st, r = post(core, req({ request_id = "2000000000000002" }), "WRONGCODE1")
  check(st == 403 and r.error == "not_linked", "unlinked code refused before the grant module")
  st, r = post(core, req({ request_id = "2000000000000003" }), false)
  check(st == 403 and r.error == "not_linked", "missing link header refused")

  api = mock()
  api.GivePlayerItem = nil
  api.players[7] = { name = "Henry", in_world = true }
  core = V.new(api, { rate_per_second = 1000, burst = 1000 })
  G.attach(core, api, { enabled = true, who = "everyone" })
  core.link(7, CODE)
  st, r = post(core, req())
  check(st == 503 and r.code == "server_api_missing" and r.message:find("GivePlayerItem", 1, true), "missing API named")
end

do -- operator item/category policy
  local api, core = setup({ enabled = true, who = "everyone", deny_categories = { "Money" }, categories = { "Food", "Money" } })
  local st, r = post(core, req({ item = COIN, request_id = "3000000000000001" }))
  check(st == 403 and r.code == "category_denied", "denied category")
  st, r = post(core, req({ item = SWORD, request_id = "3000000000000002" }))
  check(st == 403 and r.code == "category_denied", "category outside the allow-list")
  st, r = post(core, req({ item = APPLE, request_id = "3000000000000003" }))
  check(st == 200 and r.ok, "allowed category")
  api, core = setup({ enabled = true, who = "everyone", deny_items = { SWORD:upper() } })
  st, r = post(core, req({ request_id = "3000000000000004" }))
  check(st == 403 and r.code == "item_denied", "denied item (case-insensitive)")
  api, core = setup({ enabled = true, who = "everyone", allow_quality = false, allow_health = false })
  st, r = post(core, req({ quality = 2, request_id = "3000000000000005" }))
  check(st == 400 and r.code == "quality_not_allowed", "quality choice off")
  st, r = post(core, req({ health = 50, request_id = "3000000000000006" }))
  check(st == 400 and r.code == "health_not_allowed", "condition choice off")
end

do -- not in world and disconnect are transient (not cached): the same request id works later
  local api, core = setup({ enabled = true, who = "everyone" })
  api.players[7].in_world = false
  local st, r = post(core, req({ request_id = "4000000000000001" }))
  check(st == 409 and r.code == "not_in_world" and #api.gives == 0, "not in world refused")
  api.players[7].in_world = true
  st, r = post(core, req({ request_id = "4000000000000001" }))
  check(st == 200 and r.ok and r.replayed == false and #api.gives == 1, "same id succeeds once in the world")
  -- the server says not connected at the moment of the give
  local real = api.GivePlayerItem
  api.GivePlayerItem = function() return false end
  st, r = post(core, req({ request_id = "4000000000000002" }))
  check(st == 410 and r.code == "disconnected", "GivePlayerItem false -> disconnected")
  api.GivePlayerItem = real
  st, r = post(core, req({ request_id = "4000000000000002" }))
  check(st == 200 and r.ok, "retry after a disconnect refusal works")
end

do -- quotas per player per minute (requests and items); transient
  local api, core = setup({ enabled = true, who = "everyone", per_minute = 2, items_per_minute = 10 })
  check(post(core, req({ request_id = "5000000000000001" }), nil, 1000) == 200, "q1")
  check(post(core, req({ request_id = "5000000000000002" }), nil, 1100) == 200, "q2")
  local st, r = post(core, req({ request_id = "5000000000000003" }), nil, 1200)
  check(st == 429 and r.code == "quota", "third request in a minute refused")
  st = post(core, req({ request_id = "5000000000000003" }), nil, 62000)
  check(st == 200, "allowed again after a minute (same id, not cached)")
  st, r = post(core, req({ amount = 20, request_id = "5000000000000004" }), nil, 62100)
  check(st == 429 and r.code == "quota", "items-per-minute limit")
end

do -- unconfirmed when the inventory records do not show the gift; unverified items policy
  local api, core = setup({ enabled = true, who = "everyone" })
  api.no_records = true
  local st, r = post(core, req({ request_id = "6000000000000001" }))
  check(st == 200 and r.ok == false and r.status == "unconfirmed" and r.code == "granted_unconfirmed" and r.confirmed == false,
        "unconfirmed is not reported as success (review I-2)")
  check(not api.messages[#api.messages] or not api.messages[#api.messages].text:find("added", 1, true),
        "no 'added' chat line without confirmation")
  api, core = setup({ enabled = true, who = "everyone", allow_unverified = true })
  st, r = post(core, req({ item = "ffffffff-ffff-4fff-8fff-ffffffffffff", request_id = "6000000000000002" }))
  check(st == 200 and r.status == "unconfirmed" and r.class == "ffffffff-ffff-4fff-8fff-ffffffffffff" and r.name == nil,
        "unverified GUID: ordered, honestly unconfirmed (nothing in the records)")
  -- review I-1: category rules cannot be checked for an unknown item -> refused, not skipped
  api, core = setup({ enabled = true, who = "everyone", allow_unverified = true, deny_categories = { "Money" } })
  st, r = post(core, req({ item = "ffffffff-ffff-4fff-8fff-ffffffffffff", request_id = "6000000000000003" }))
  check(st == 403 and r.code == "category_unknown" and #api.gives == 0, "unknown category with category rules refused")
  local warned = false
  for _, l in ipairs(api.logs) do warned = warned or l:find("allow_unverified", 1, true) ~= nil end
  check(warned, "start-up warning for allow_unverified + category rules")
end

do -- cache/quota pruning and settings validation
  local api, core, grant = setup({ enabled = true, who = "everyone", cache_minutes = 5 })
  post(core, req({ request_id = "7000000000000001" }), nil, 1000)
  core.prune(1000 + 5 * 60000 + 1000)
  local st, r = post(core, req({ request_id = "7000000000000001" }), nil, 1000 + 5 * 60000 + 2000)
  check(st == 200 and r.replayed == false, "expired cache entry no longer replays")
  local s = G.settings({ who = "god", max_amount = 99999, bogus = 1 }, function(l) api.logs[#api.logs + 1] = l end)
  check(s.who == "admins" and s.max_amount == 5000, "settings clamped")
  local saw = false
  for _, l in ipairs(api.logs) do saw = saw or l:find("unknown setting 'bogus'", 1, true) ~= nil end
  check(saw, "unknown setting reported")
end

do -- an error AFTER the give still answers and caches it: a retry never gives twice
  local api, core = setup({ enabled = true, who = "everyone" })
  -- per request, GetPlayerName runs once for the link check, then once after the give: fail the latter
  local calls, real_name = 0, api.GetPlayerName
  api.GetPlayerName = function(pid)
    calls = calls + 1
    if calls == 2 then error("boom after the give") end
    return real_name(pid)
  end
  local st, r = post(core, req({ request_id = "8000000000000001" }), nil, 1000)
  check(st == 200 and r.status == "unconfirmed" and #api.gives == 1, "given once, answer honestly unconfirmed after a post-give error")
  st, r = post(core, req({ request_id = "8000000000000001" }), nil, 2000)
  check(st == 200 and r.replayed == true and #api.gives == 1, "replayed, not given twice")
end

do -- review M-1/M-4: settings are type-checked and clamped
  local logs = {}
  local s = G.settings({ cache_minutes = 0, per_minute = "10", items_per_minute = "x", enabled = "false" },
                       function(l) logs[#logs + 1] = l end)
  check(s.cache_minutes == 5, "cache_minutes clamped to at least 5")
  check(s.per_minute == 10 and s.items_per_minute == 500, "numeric settings coerced or defaulted")
  check(s.enabled == false, "enabled must be the boolean true")
  check(#logs >= 2, "bad settings reported")
  local s2 = G.settings({ categories = "Food", deny_categories = "Money", deny_items = 5 }, function(l) logs[#logs + 1] = l end)
  check(s2.allow == nil and next(s2.deny_cat) == nil and next(s2.deny_item) == nil, "non-list category settings fall back (not a crash)")
end

do -- review M-3: an error inside GivePlayerItem is a definitive, cached give_error (never re-run)
  local api, core = setup({ enabled = true, who = "everyone" })
  local calls = 0
  api.GivePlayerItem = function() calls = calls + 1; error("engine hiccup") end
  local st, r = post(core, req({ request_id = "9000000000000001" }), nil, 1000)
  check(st == 500 and r.code == "give_error" and r.status == "unknown", "give error reported")
  st, r = post(core, req({ request_id = "9000000000000001" }), nil, 2000)
  check(calls == 1 and r.replayed == true and r.code == "give_error", "give error replayed, GivePlayerItem not re-run")
end

do -- review M-7: no uid -> refused unless the operator allows name-only identity; connect hook clears links
  local api, core = setup({ enabled = true, who = "everyone" })
  api.players[7].uid = ""
  core.unlink(7); core.link(7, CODE)
  local st, r = post(core, req({ request_id = "a000000000000001" }))
  check(st == 403 and r.code == "no_uid", "player without uid refused by default")
  api, core = setup({ enabled = true, who = "everyone", allow_without_uid = true })
  api.players[7].uid = ""
  core.unlink(7); core.link(7, CODE)
  st = post(core, req({ request_id = "a000000000000002" }))
  check(st == 200, "allowed when the operator opts in")
  core.on_connect(7)
  st = post(core, req({ request_id = "a000000000000003" }))
  check(st == 403, "a (re)connect on the pid clears its link")
end

do -- review M-2: the request_id memory survives a mode reload (re-attach in the same Lua state)
  local shared = {}
  local api = mock()
  api.players[7] = { name = "Henry", uid = "u-henry", in_world = true }
  local core = V.new(api, { rate_per_second = 1000, burst = 1000 })
  G.attach(core, api, { enabled = true, who = "everyone" }, shared)
  core.link(7, CODE)
  post(core, req({ request_id = "b000000000000001" }), nil, 1000)
  local core2 = V.new(api, { rate_per_second = 1000, burst = 1000 })
  G.attach(core2, api, { enabled = true, who = "everyone" }, shared)
  core2.link(7, CODE)
  local st, r = post(core2, req({ request_id = "b000000000000001" }), nil, 2000)
  check(st == 200 and r.replayed == true and #api.gives == 1, "replayed after a reload, not given twice")
end

do -- JASPER x5 (the user's BSP acceptance case), mock API: +5 confirmed by the inventory records
  local api, core = setup({ enabled = true, who = "everyone" })
  api.inv[7] = { [JASPER] = 0 }
  local st, r = post(core, req({ item = JASPER, amount = 5, health = 100, request_id = "c000000000000001" }))
  check(st == 200 and r.ok and r.status == "granted" and r.code == "granted", "jasper x5 granted")
  check(r.class == JASPER and r.name == "bsmt_jaspis" and r.category == "CraftingMaterial", "jasper: server class/name/category")
  check(r.amount == 5 and r.health == 100 and r.quality == nil, "jasper: amount 5, health 100, the class's own quality")
  check(r.before == 0 and r.after == 5 and r.confirmed == true, "jasper: inventory 0 -> 5")
  check(r.weight == 0.55, "jasper: the catalogue's unit weight is reported (0.55 x 5 = 2.75)")
  check(api.gives[1].item == JASPER and api.gives[1].amount == 5 and api.gives[1].health == 100, "jasper: GivePlayerItem(pid, class, 5, 100, nil)")
  check(api.messages[#api.messages].text == "[kt] added 5x Jasper", "jasper: chat line")
  -- a second identical click is a NEW request (new id) and adds 5 more; a resend of the same id does not
  st, r = post(core, req({ item = JASPER, amount = 5, health = 100, request_id = "c000000000000001" }))
  check(r.replayed == true and api.inv[7][JASPER] == 5, "jasper: resend of the same request does not add again")
end

do -- links expire (link_ttl_minutes) and can be revoked (/kt_unlink); codes never reach the log
  local api = mock()
  api.players[7] = { name = "Henry", uid = "u-henry", in_world = true }
  local core = V.new(api, { rate_per_second = 1000, burst = 1000, link_ttl_minutes = 60 })
  G.attach(core, api, { enabled = true, who = "everyone" })
  api.time = 1000
  core.link(7, CODE)
  local st, r = post(core, req({ request_id = "d000000000000001" }), nil, 1000 + 59 * 60000)
  check(st == 200, "link valid before the TTL")
  st, r = post(core, req({ request_id = "d000000000000002" }), nil, 1000 + 61 * 60000)
  check(st == 403 and r.error == "link_expired", "link expired after the TTL")
  st, r = post(core, req({ request_id = "d000000000000003" }), nil, 1000 + 62 * 60000)
  check(st == 403 and r.error == "not_linked", "an expired link is removed")
  core.link(7, CODE)
  core.unlink_command(7)
  st, r = post(core, req({ request_id = "d000000000000004" }))
  check(st == 403 and r.error == "not_linked", "/kt_unlink revokes the link")
  check(api.messages[#api.messages].text:find("unlinked", 1, true), "/kt_unlink answers the player")
  for _, l in ipairs(api.logs) do check(not l:find(CODE, 1, true), "no link code in the server log") end
end

do -- the shipped kt_settings.lua parses; it turns grants ON for every player (user decision
   -- 2026-12-24), while a server without the keys stays safe (module defaults: OFF, admins, read-only
   -- address links)
  package.loaded["kt_settings"] = nil
  local s = require("kt_settings")
  check(type(s) == "table" and s.port == 27880 and type(s.grant) == "table", "kt_settings.lua loads")
  check(s.grant.enabled == true and s.grant.who == "everyone", "shipped: grants on for everyone")
  check(G.DEFAULTS.enabled == false and G.DEFAULTS.who == "admins" and G.DEFAULTS.allow_address_link == false,
        "module defaults (keys missing): grants off, admins only, address links read-only")
  local logs = {}
  local merged = G.settings(s.grant, function(l) logs[#logs + 1] = l end)
  check(#logs == 0, "shipped settings produce no warnings")
  check(merged.max_amount == 100 and merged.cache_minutes == 15, "shipped settings merge cleanly")
  _G.Log = function() end
  check(type(KtVitalsSettings) == "function" and KtVitalsSettings("kt_settings").port == 27880, "KtVitalsSettings reloads the file")
  check(KtVitalsSettings("no_such_settings_file") == nil, "missing settings file -> nil (logged)")
end

do -- confirmation needs an increase of EXACTLY the ordered amount
  local api, core = setup({ enabled = true, who = "everyone" })
  local real = api.GivePlayerItem
  api.GivePlayerItem = function(pid, item, amount, h, q) return real(pid, item, amount + 1, h, q) end
  local st, r = post(core, req({ item = JASPER, amount = 5, request_id = "e000000000000001" }))
  check(st == 200 and r.status == "unconfirmed" and r.after - r.before == 6, "more than ordered is not 'confirmed'")
end

do -- round-2 review: a finished request replays even after the operator switched grants off
  local shared = {}
  local api = mock()
  api.players[7] = { name = "Henry", uid = "u-henry", in_world = true }
  local core = V.new(api, { rate_per_second = 1000, burst = 1000 })
  G.attach(core, api, { enabled = true, who = "everyone" }, shared)
  core.link(7, CODE)
  post(core, req({ request_id = "f000000000000001" }), nil, 1000)
  local core2 = V.new(api, { rate_per_second = 1000, burst = 1000 })
  G.attach(core2, api, { enabled = false }, shared)
  core2.link(7, CODE)
  local st, r = post(core2, req({ request_id = "f000000000000001" }), nil, 2000)
  check(st == 200 and r.ok and r.replayed == true and #api.gives == 1, "replay wins over grant_disabled")
  st, r = post(core2, req({ request_id = "f000000000000002" }), nil, 3000)
  check(st == 503 and r.code == "grant_disabled", "new requests are still refused when disabled")
end

do -- round-2 review: wrong types are reported and replaced, not silently coerced
  local logs = {}
  local function log(l) logs[#logs + 1] = l end
  local s = G.settings({ per_minute = "25" }, log)
  check(s.per_minute == 10 and #logs == 1, "a text number is reported and replaced by the default")
  logs = {}
  local o = V.check_options({ port = "27880", link_ttl_minutes = "abc", rate_per_second = "abc", burst = 0,
                              bogus = 1, bind = 5, grant = "yes" }, log)
  check(o.port == 27880 and o.link_ttl_minutes == 720 and o.rate_per_second == 4 and o.burst == 8, "top-level defaults")
  check(o.bind == "127.0.0.1" and o.grant == nil and o.bogus == nil and #logs >= 7, "every bad top-level key reported")
  logs = {}
  local good = V.check_options({ port = 1234, link_ttl_minutes = 0, grant = {} }, log)
  check(good.port == 1234 and good.link_ttl_minutes == 0 and type(good.grant) == "table" and #logs == 0, "good values kept")
end

do -- round-2 re-review: a settings file that failed to load never opens a port
  local logs, registered = {}, 0
  _G.Log = function(l) logs[#logs + 1] = l end
  _G.RegisterCommand = function() registered = registered + 1; return true end
  local got = KtVitalsInit(KtVitalsSettings("no_such_settings_file"))
  local said = false
  for _, l in ipairs(logs) do said = said or l:find("NOT serving", 1, true) ~= nil end
  check(got == nil and said and registered == 0 and KT_VITALS_LISTENER == nil, "no settings -> not serving")
  _G.RegisterCommand = nil
end

do -- the vitals route and 404 still work with routes attached
  local api, core = setup({ enabled = true, who = "everyone" })
  local st = core.handle("GET /kt/v1/vitals HTTP/1.1\r\nX-KT-Link: " .. CODE .. "\r\n\r\n", "r", 1, "")
  check(st == 200, "vitals still served")
  st = core.handle("GET /kt/v1/grant HTTP/1.1\r\nX-KT-Link: " .. CODE .. "\r\n\r\n", "r", 1, "")
  check(st == 404, "GET on the grant path is 404")
end

-- A link made only from the request's address proves no more than "someone at the player's IP":
-- enough to read the player's own values, never enough to change their character.
do
  local api = mock()
  api.players[7] = { name = "Henry", uid = "u-henry", in_world = true, ip = "10.0.0.1" }
  api.GetPlayers = function() return { 7 } end
  api.GetPlayerIP = function(pid) return api.players[pid] and api.players[pid].ip or "" end
  local core = V.new(api, { rate_per_second = 1000, burst = 1000 })
  G.attach(core, api, { enabled = true, who = "everyone" })
  local st, caps = get_caps(core)
  check(st == 200 and caps.grant.enabled == false and caps.grant.code == "address_link_read_only",
        "capabilities over an address link: grants off, with the reason")
  local s2, r = post(core, req())
  check(s2 == 403 and r.code == "address_link_read_only", "a grant over an address link is refused")
  check(#api.gives == 0, "nothing was given")
end

-- D14 (user decision 2026-12-24): the operator may let address links add items
-- (grant.allow_address_link = true). Every other safeguard stays: one player per address (checked
-- again at the grant), the link pinned to that player and address, the grant policy, and the
-- confirmation from the server's own inventory.
local function address_setup(cfg)
  local api = mock()
  api.players[7] = { name = "Henry", uid = "u-henry", in_world = true, ip = "10.0.0.1" }
  api.players[8] = { name = "Hans", uid = "u-hans", in_world = true, ip = "10.0.0.2" }
  api.order = { 7, 8 }
  api.GetPlayers = function()
    local out = {}
    for _, pid in ipairs(api.order) do if api.players[pid] then out[#out + 1] = pid end end
    return out
  end
  api.GetPlayerIP = function(pid) return api.players[pid] and api.players[pid].ip or "" end
  local core = V.new(api, { rate_per_second = 1000, burst = 1000 })
  local grant = G.attach(core, api, cfg)
  return api, core, grant
end

do -- allowed: an ordinary (non-admin) player's trainer adds an item to THAT player's character
  local api, core = address_setup({ enabled = true, who = "everyone", allow_address_link = true })
  local st, caps = get_caps(core)
  check(st == 200 and caps.grant.enabled == true and caps.grant.code == nil, "address link + allow: grants on")
  check(caps.grant.link == "address", "capabilities say the link is by address")
  check(caps.grant.admin == false, "the player is not an admin")
  local s2, r = post(core, req())
  check(s2 == 200 and r.ok == true and r.status == "granted" and r.confirmed == true, "address grant confirmed")
  check(#api.gives == 1 and api.gives[1].pid == 7, "given to the player at the request's address (pid 7)")
  check(r.character == "Henry" and (api.inv[8] or {})[SWORD] == nil, "Henry got it, Hans did not")
end

do -- the setting is off by default (missing key = read-only)
  local api, core = address_setup({ enabled = true, who = "everyone" })
  local s2, r = post(core, req())
  check(s2 == 403 and r.code == "address_link_read_only" and #api.gives == 0, "default: address link read-only")
end

do -- a wrong type falls back to off
  local api, core, grant = address_setup({ enabled = true, who = "everyone", allow_address_link = "yes" })
  check(grant.settings.allow_address_link == false, "allow_address_link='yes' -> false")
  local s2 = post(core, req())
  check(s2 == 403 and #api.gives == 0, "wrong type: nothing given")
end

do -- a second player appears at the same address after the link: refused, nothing given
  local api, core = address_setup({ enabled = true, who = "everyone", allow_address_link = true })
  local st = get_caps(core)
  check(st == 200, "linked by address first")
  api.players[9] = { name = "Kuno", uid = "u-kuno", in_world = true, ip = "10.0.0.1" }
  api.order = { 7, 8, 9 }
  local st2, caps = get_caps(core)
  check(st2 == 200 and caps.grant.enabled == false and caps.grant.code == "ambiguous_address",
        "capabilities: two players at the address -> grants off with the reason")
  local s3, r = post(core, req({ request_id = "bbbbbbbbbbbbbbbb" }))
  check(s3 == 403 and r.code == "ambiguous_address" and #api.gives == 0, "ambiguous at grant time: refused")
  -- transient: once the other player leaves, the same request may succeed (not cached as refused)
  api.players[9] = nil
  local s4, r4 = post(core, req({ request_id = "bbbbbbbbbbbbbbbb" }), nil, 1500)
  check(s4 == 200 and r4.ok == true and #api.gives == 1 and api.gives[1].pid == 7, "after the other leaves: granted to pid 7")
end

do -- from another address the link does not answer: no grant to Henry from Hans' address
  local api, core = address_setup({ enabled = true, who = "everyone", allow_address_link = true })
  get_caps(core)  -- links CODE to Henry (10.0.0.1)
  local head = "POST /kt/v1/grant HTTP/1.1\r\nX-KT-Link: " .. CODE .. "\r\n\r\n"
  local st = core.handle(head, "10.0.0.2", 1000, req())
  check(st == 403 and #api.gives == 0, "the same code from another address is refused")
end

do -- who = "admins" still applies to address links
  local api, core = address_setup({ enabled = true, who = "admins", allow_address_link = true })
  local s2, r = post(core, req())
  check(s2 == 403 and r.code == "not_admin" and #api.gives == 0, "admins-only server: refused for a player")
end

do -- the shipped kt_settings.lua: grants on, for everyone, over address links
  local cfg = dofile("kcdmp-companion/kt_vitals/kt_settings.lua")
  check(cfg.grant.enabled == true, "shipped: grant.enabled = true")
  check(cfg.grant.who == "everyone", "shipped: who = everyone (no admin needed)")
  check(cfg.grant.allow_address_link == true, "shipped: allow_address_link = true")
  local api, core = address_setup(cfg.grant)
  local s2, r = post(core, req())
  check(s2 == 200 and r.ok == true and api.gives[1] and api.gives[1].pid == 7, "shipped settings: an ordinary player's grant works")
end

print(string.format("%d checks, %d failures", count, failures))
os.exit(failures == 0 and 0 or 1)
