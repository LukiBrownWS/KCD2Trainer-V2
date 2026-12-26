-- Pure-Lua tests of kcdmp-companion/kt_vitals against a mocked KCD:MP API (lua 5.4).
-- Run: lua tests/lua/test_kt_vitals.lua   (from the repository root)
package.path = "kcdmp-companion/kt_vitals/?.lua;" .. package.path
local M = require("kt_vitals")

local failures, count = 0, 0
local function check(cond, what)
  count = count + 1
  if not cond then
    failures = failures + 1
    print("  FAIL " .. what)
  end
end

-- tiny JSON encoder for flat tables (the real server provides JsonEncode)
local function encode(t)
  local keys = {}
  for k in pairs(t) do keys[#keys + 1] = k end
  table.sort(keys)
  local parts = {}
  for _, k in ipairs(keys) do
    local v = t[k]
    local s = type(v) == "string" and ('"' .. v .. '"') or tostring(v)
    parts[#parts + 1] = '"' .. k .. '":' .. s
  end
  return "{" .. table.concat(parts, ",") .. "}"
end

local function mock()
  local api = { messages = {}, players = {} }
  api.SendClientMessage = function(pid, _, text) api.messages[#api.messages + 1] = { pid = pid, text = text } end
  api.GetPlayerName = function(pid) return api.players[pid] and api.players[pid].name end
  api.GetPlayerUid = function(pid) return api.players[pid] and api.players[pid].uid or "" end
  api.IsPlayerConnected = function(pid) return api.players[pid] ~= nil end
  api.IsPlayerInWorld = function(pid) return api.players[pid] and api.players[pid].in_world or false end
  api.IsPlayerDead = function(pid) return api.players[pid] and api.players[pid].dead or false end
  api.GetPlayerHealth = function(pid) return api.players[pid].health end
  api.GetPlayerMaxHealth = function() return 100 end
  api.GetPlayerStamina = function(pid) return api.players[pid].stamina end
  api.GetPlayerMaxStamina = function() return 100 end
  api.JsonEncode = encode
  api.Log = function() end
  return api
end

local CODE = "01Z0ZABJPX"
local function req(code, path)
  return "GET " .. (path or "/kt/v1/vitals") .. " HTTP/1.1\r\nHost: x\r\n" ..
         (code and ("X-KT-Link: " .. code .. "\r\n") or "") .. "\r\n"
end

do -- linked player in world gets own vitals
  local api = mock()
  api.players[3] = { name = "Henry", in_world = true, health = 73.5, stamina = 40 }
  local kv = M.new(api)
  check(kv.link(3, "  " .. CODE .. " "), "link accepts a valid code with spaces")
  local status, body = kv.handle(req(CODE), "1.2.3.4", 0)
  check(status == 200, "linked request is 200")
  check(body:find('"health":73.5', 1, true), "health in body")
  check(body:find('"stamina":40', 1, true), "stamina in body")
  check(body:find('"inWorld":true', 1, true), "inWorld true")
  check(body:find('"v":1', 1, true), "protocol version")
end

do -- header name is case-insensitive
  local api = mock()
  api.players[1] = { name = "A", in_world = true, health = 1, stamina = 2 }
  local kv = M.new(api)
  kv.link(1, CODE)
  local status = kv.handle("GET /kt/v1/vitals HTTP/1.1\r\nx-kt-link: " .. CODE .. "\r\n\r\n", "r", 0)
  check(status == 200, "lower-case header accepted")
end

do -- unknown code / no header / bad codes
  local api = mock()
  api.players[1] = { name = "A", in_world = true, health = 1, stamina = 2 }
  local kv = M.new(api)
  check(kv.handle(req(CODE), "r", 0) == 403, "unlinked code is 403")
  check(kv.handle(req(nil), "r", 0) == 403, "missing header is 403")
  check(not kv.link(1, "short"), "short code refused")
  check(not kv.link(1, "01Z0ZABJPI"), "non-Crockford char refused")
  check(not kv.link(1, "01z0zabjpx"), "lower-case refused")
  check(api.messages[#api.messages].text:find("usage"), "usage message sent")
end

do -- other routes
  local api = mock()
  local kv = M.new(api)
  check(kv.handle(req(CODE, "/"), "r", 0) == 404, "other path is 404")
  check(kv.handle("POST /kt/v1/vitals HTTP/1.1\r\n\r\n", "r", 0) == 404, "POST is 404")
  check(kv.handle("garbage\r\n\r\n", "r", 0) == 400, "garbage is 400")
end

do -- not in world: no vitals numbers
  local api = mock()
  api.players[2] = { name = "B", in_world = false, health = 5, stamina = 5 }
  local kv = M.new(api)
  kv.link(2, CODE)
  local status, body = kv.handle(req(CODE), "r", 0)
  check(status == 200 and body:find('"inWorld":false', 1, true), "not in world reported")
  check(not body:find("health", 1, true), "no health while not in world")
end

do -- disconnect and pid reuse end the link
  local api = mock()
  api.players[4] = { name = "C", in_world = true, health = 1, stamina = 1 }
  local kv = M.new(api)
  kv.link(4, CODE)
  kv.unlink(4)
  check(kv.handle(req(CODE), "r", 0) == 403, "unlinked after disconnect")
  kv.link(4, CODE)
  api.players[4] = { name = "Someone else", in_world = true, health = 1, stamina = 1 }  -- pid reused
  check(kv.handle(req(CODE), "r", 0) == 403, "pid reuse by another name refused")
  api.players[4] = nil
  check(kv.handle(req(CODE), "r", 0) == 403, "disconnected pid refused")
end

do -- a code linked to one player cannot be taken by another; relink replaces own code
  local api = mock()
  api.players[1] = { name = "A", in_world = true, health = 10, stamina = 1 }
  api.players[2] = { name = "B", in_world = true, health = 20, stamina = 1 }
  local kv = M.new(api)
  kv.link(1, CODE)
  check(not kv.link(2, CODE), "second player cannot take a linked code")
  local _, body = kv.handle(req(CODE), "r", 0)
  check(body:find('"health":10', 1, true), "code still reads player 1 only")
  check(kv.link(1, "ABCDEFGHJK"), "relink with new code")
  check(kv.handle(req(CODE), "r", 0) == 403, "old code dropped on relink")
end

do -- rate limit per remote address
  local api = mock()
  api.players[1] = { name = "A", in_world = true, health = 1, stamina = 1 }
  local kv = M.new(api, { rate_per_second = 4, burst = 8 })
  kv.link(1, CODE)
  local limited = 0
  for _ = 1, 20 do if kv.handle(req(CODE), "9.9.9.9", 1000) == 429 then limited = limited + 1 end end
  check(limited == 12, "burst of 8 then 429 (got " .. limited .. " limited)")
  -- (403, not 429: the link answers only the address it was first used from)
  check(kv.handle(req(CODE), "8.8.8.8", 1000) ~= 429, "other address not rate-limited")
  check(kv.handle(req(CODE), "9.9.9.9", 1500) == 200, "tokens refill over time")
end

do -- review M1: same name on a recycled pid but a different uid is refused
  local api = mock()
  api.players[5] = { name = "Same", uid = "aaaa", in_world = true, health = 1, stamina = 1 }
  local kv = M.new(api)
  kv.link(5, CODE)
  api.players[5] = { name = "Same", uid = "bbbb", in_world = true, health = 9, stamina = 9 }
  check(kv.handle(req(CODE), "r", 0) == 403, "same name, different uid refused")
end

do -- review M2: a reconnecting player (new pid, stale link) may take over their own code
  local api = mock()
  api.players[1] = { name = "A", uid = "u1", in_world = true, health = 5, stamina = 5 }
  local kv = M.new(api)
  kv.link(1, CODE)
  api.players[1] = nil                                   -- disconnected, unlink never wired
  api.players[7] = { name = "A", uid = "u1", in_world = true, health = 6, stamina = 6 }
  check(kv.link(7, CODE), "takeover of a stale link allowed")
  local _, body = kv.handle(req(CODE), "r", 0)
  check(body:find('"health":6', 1, true), "reads the new pid")
end

do -- review M3: idle rate-limit buckets are pruned
  local api = mock()
  local kv = M.new(api)
  for i = 1, 50 do kv.handle(req(nil), "10.0." .. i, 0) end
  check(kv.bucket_count() == 50, "50 buckets tracked")
  kv.prune(61000)
  check(kv.bucket_count() == 0, "idle buckets pruned after 60 s")
end

do -- review I1: an encoder failure yields a 500 response, never a Lua error
  local api = mock()
  api.players[1] = { name = "A", in_world = true, health = 1, stamina = 1 }
  api.JsonEncode = function() return nil, "boom" end
  local kv = M.new(api)
  kv.link(1, CODE)
  local ok, status, body = pcall(kv.handle, req(CODE), "r", 0)
  check(ok and status == 500 and type(body) == "string", "500 with a body on encoder failure")
end

do -- http_response framing
  local r = M.http_response(403, "{}")
  check(r:find("^HTTP/1%.1 403 Forbidden\r\n"), "status line")
  check(r:find("Content%-Length: 2\r\n\r\n{}$"), "content length and body")
end

do -- GET /kt/v1/inventory: the linked player's own records, compact rows
  local function deep(v)
    if type(v) == "table" then
      local parts = {}
      if #v > 0 or next(v) == nil then
        for _, x in ipairs(v) do parts[#parts + 1] = deep(x) end
        return "[" .. table.concat(parts, ",") .. "]"
      end
      local keys = {}
      for k in pairs(v) do keys[#keys + 1] = k end
      table.sort(keys)
      for _, k in ipairs(keys) do parts[#parts + 1] = '"' .. k .. '":' .. deep(v[k]) end
      return "{" .. table.concat(parts, ",") .. "}"
    end
    return type(v) == "string" and ('"' .. v .. '"') or tostring(v)
  end
  local function setup(inv)
    local api = mock()
    api.JsonEncode = deep
    api.players[4] = { name = "Henry", in_world = true, health = 1, stamina = 1 }
    api.players[5] = { name = "Other", in_world = true, health = 1, stamina = 1 }
    api.GetPlayerInventory = function(pid) api.asked = pid return inv end
    local kv = M.new(api)
    kv.link(4, CODE)
    return api, kv
  end
  local G = "e0db7ff2-cde0-455f-9af8-ce4f39055196"
  local INV = "/kt/v1/inventory"

  local api, kv = setup({ { class = G, amount = 5, health = 99.6, quality = 2, worn = true }, { class = G, amount = 2 } })
  local status, body = kv.handle(req(CODE, INV), "r", 0)
  check(status == 200, "inventory is 200")
  check(api.asked == 4, "only the linked pid is read")
  check(body:find('["' .. G .. '",5,99,2,1]', 1, true), "row: class, amount, condition, quality, worn")
  check(body:find('["' .. G .. '",2,-1,0,0]', 1, true), "unknown condition is -1, unknown quality 0")
  check(body:find('"total":2', 1, true), "total")
  check(kv.handle(req("ABCDEFGHJK", INV), "r", 0) == 403, "inventory needs a link")
  check(kv.handle((req(CODE, INV):gsub("GET", "POST")), "r", 0) == 404, "inventory is GET only")
  check(api.messages[1].text:find("inventory", 1, true), "the link message names the inventory")

  api.players[4].in_world = false
  status, body = kv.handle(req(CODE, INV), "r", 0)
  check(status == 200 and body:find('"inWorld":false', 1, true) and not body:find("items", 1, true), "no list outside the world")

  -- a tagged item's own name: control characters dropped, an overlong one left out
  api, kv = setup({ { class = G, amount = 1, id = 7, name = "Gold\nring" }, { class = G, amount = 1, id = 8, name = ("x"):rep(500) } })
  _, body = kv.handle(req(CODE, INV), "r", 0)
  check(body:find('1,-1,0,0,"Goldring"]', 1, true), "tagged name sent without control characters")
  check(not body:find("xxx", 1, true), "overlong name not sent")

  -- bounded: the answer always fits the trainer's 64 KiB limit and the socket buffer
  local many = {}
  for i = 1, 5000 do many[i] = { class = G, amount = 5000, health = 100, quality = 4, worn = true, name = '"\\"' .. i } end
  api, kv = setup(many)
  _, body = kv.handle(req(CODE, INV), "r", 0)
  check(#body < 60000, "bounded answer (" .. #body .. " bytes)")
  check(body:find('"total":5000', 1, true), "the real total is told")

  -- malformed records are skipped, a failing API is reported
  api, kv = setup({ "x", { amount = 1 }, { class = G, amount = 0 / 0 }, { class = G, amount = 1 } })
  status, body = kv.handle(req(CODE, INV), "r", 0)
  check(status == 200 and body:find('"total":1', 1, true), "malformed records skipped")
  api.GetPlayerInventory = function() error("boom") end
  status = kv.handle(req(CODE, INV), "r", 0)
  check(status == 500, "a raising API is a 500")
  api.GetPlayerInventory = nil
  status, body = kv.handle(req(CODE, INV), "r", 0)  -- the address the link was first used from
  check(status == 503 and body:find("server_api_missing", 1, true), "a server without the API says so")
end

-- a port that is taken: .NET's error says nothing by itself, the log line has to name the port
do
  local lines = {}
  local V = package.loaded.kt_vitals or require("kt_vitals")
  luanet = { load_assembly = function() end,
             import_type = function(name)
               if name == "System.Net.Sockets.TcpListener" then
                 return function() return { Start = function() error("A .NET exception occurred in user-code", 0) end } end
               end
               return { Parse = function(a) return a end }
             end }
  local listener, why = V.serve({}, { Log = function(t) lines[#lines + 1] = t end }, { port = 27880 })
  check(listener == nil, "no listener when the port cannot be opened")
  check(why and why:find("0.0.0.0:27880", 1, true) and why:find("already in use", 1, true), "the reason names the address and the likely cause")
  luanet = nil
end

-- Automatic link by address: no /kt_link. The request's peer address is matched against
-- GetPlayerIP of every connected player; only exactly one match links, and only once per pid.
local function auto_mock()
  local api = mock()
  api.GetPlayers = function()
    local out = {}
    for pid in pairs(api.players) do out[#out + 1] = pid end
    table.sort(out)
    return out
  end
  api.GetPlayerIP = function(pid) return api.players[pid] and api.players[pid].ip or "" end
  return api
end
local CODE2 = "1234567890"

do -- the one player at the request's address is linked without a chat command
  local api = auto_mock()
  api.players[4] = { name = "Henry", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  api.players[5] = { name = "Hans", ip = "10.0.0.9", in_world = true, health = 90, stamina = 90 }
  local kv = M.new(api)
  local status, body = kv.handle(req(CODE), "10.0.0.5", 0)
  check(status == 200 and body:find('"health":50', 1, true), "auto link answers with the matching player's own vitals")
  check(#api.messages == 0, "auto link sends no chat message and needs none")
  status, body = kv.handle(req(CODE), "10.0.0.5", 1)
  check(status == 200 and body:find('"health":50', 1, true), "the code stays linked to that player")
  status, body = kv.handle(req(CODE), "::ffff:10.0.0.5", 2)
  check(status == 200, "an IPv4-mapped IPv6 peer is the same address")
end

do -- nobody at the address: refused with its own reason, no link made
  local api = auto_mock()
  api.players[4] = { name = "Henry", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api)
  local status, body = kv.handle(req(CODE), "10.0.0.77", 0)
  check(status == 403 and body:find("no_player_at_address", 1, true), "no player at the address is refused")
  status = kv.handle(req(CODE), "10.0.0.5", 1)
  check(status == 200, "the code was not bound by the refused request")
end

do -- KCD:MP 0.54.0 (probe_054_api.sh, real server): GetPlayerIP answers nil, not "" as documented, for a pid that is
   -- not connected; a player whose address the server cannot give must never match anybody, not even an empty peer
  local api = auto_mock()
  api.players[4] = { name = "Henry", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  api.players[5] = { name = "Hans", in_world = true, health = 90, stamina = 90 }
  api.GetPlayerIP = function(pid) return api.players[pid] and api.players[pid].ip or nil end
  local kv = M.new(api)
  local status, body = kv.handle(req(CODE), "", 0)
  check(status == 403 and body:find("no_player_at_address", 1, true), "an empty peer address matches nobody, even a player without an address")
  status, body = kv.handle(req(CODE), "10.0.0.77", 1)
  check(status == 403 and body:find("no_player_at_address", 1, true), "a nil address is not an address any peer has")
  check(kv.handle(req(CODE), "10.0.0.5", 2) == 200, "the player with a known address is still linked")
  check(kv.players_at("10.0.0.5") == 1 and kv.players_at("10.0.0.77") == 0, "players_at counts only players with that address")
end

do -- two players behind one address: ambiguous, nobody is linked
  local api = auto_mock()
  api.players[4] = { name = "Henry", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  api.players[6] = { name = "Theresa", ip = "10.0.0.5", in_world = true, health = 70, stamina = 20 }
  local kv = M.new(api)
  local status, body = kv.handle(req(CODE), "10.0.0.5", 0)
  check(status == 403 and body:find("ambiguous_address", 1, true), "two players at one address are refused")
  check(kv.handle(req(CODE), "10.0.0.5", 1) == 403, "still refused: no guess between the two")
end

do -- first trainer wins: a second code from the same address cannot take the player over
  local api = auto_mock()
  api.players[4] = { name = "Henry", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api)
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 200, "first code links")
  local status, body = kv.handle(req(CODE2), "10.0.0.5", 1)
  check(status == 403 and body:find("linked_elsewhere", 1, true), "a second code for a linked player is refused")
  check(kv.handle(req(CODE), "10.0.0.5", 2) == 200, "the first link is untouched")
end

-- ITEM-1: the Item Giver (or trainer) restarts BEFORE the TTL and now reuses the SAME code it saved in
-- %LOCALAPPDATA% (link_store). The companion still holds that code's active link, so the second run is
-- served (200), while any foreign code is refused (403). This is the acceptance criterion for ITEM-1.
do
  local api = auto_mock()
  api.players[4] = { name = "Henry", uid = "u-h", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api, { link_ttl_minutes = 12 * 60 })
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 200, "ITEM-1: first run links with the saved code")
  local status, body = kv.handle(req(CODE), "10.0.0.5", 60000)  -- a restart reusing the same code, within TTL
  check(status == 200 and body:find('"health":50', 1, true), "ITEM-1: the reused code is served again (200) before the TTL")
  status, body = kv.handle(req(CODE2), "10.0.0.5", 60001)
  check(status == 403 and body:find("linked_elsewhere", 1, true), "ITEM-1: a foreign code is still refused (403)")
  check(kv.handle(req(CODE), "10.0.0.5", 60002) == 200, "ITEM-1: the reused link is untouched by the foreign code")
end

-- A-01: the Item Giver restarted (new code) after the first link's time ran out. The old link is no
-- longer active, so it must not block the new code as linked_elsewhere; while active it still wins.
do
  local CODE3 = "ABCDEFGHJK"
  local api = auto_mock()
  api.players[4] = { name = "Henry", uid = "u-h", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api, { link_ttl_minutes = 1 })
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 200, "A-01: first trainer linked")
  local status, body = kv.handle(req(CODE2), "10.0.0.5", 30000)
  check(status == 403 and body:find("linked_elsewhere", 1, true), "A-01: within the TTL the first active link still wins")
  status, body = kv.handle(req(CODE2), "10.0.0.5", 120000)
  check(status == 200 and body:find('"health":50', 1, true), "A-01: after the TTL the restarted trainer's new code links")
  status, body = kv.handle(req(CODE), "10.0.0.5", 121000)
  check(status == 403 and body:find("linked_elsewhere", 1, true), "A-01: the old code cannot take the player back from the new active link")
  check(kv.handle(req(CODE2), "10.0.0.5", 122000) == 200, "A-01: the new link is untouched")
  status, body = kv.handle(req(CODE3), "10.0.0.5", 123000)
  check(status == 403 and body:find("linked_elsewhere", 1, true), "A-01: a third code cannot take over the new active link")
end

do -- A-01: server time went backwards (the existing expiry rule treats that as expired)
  local api = auto_mock()
  api.players[4] = { name = "Henry", uid = "u-h", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api, { link_ttl_minutes = 1 })
  check(kv.handle(req(CODE), "10.0.0.5", 500000) == 200, "A-01: linked")
  check(kv.handle(req(CODE2), "10.0.0.5", 1000) == 200, "A-01: clock went back: the old link is expired, the new code links")
end

do -- A-01: an expired /kt_link link does not block the player's new automatic code either
  local api = auto_mock()
  api.players[4] = { name = "Henry", uid = "u-h", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  api.GetServerTime = function() return 0 end
  local kv = M.new(api, { link_ttl_minutes = 1 })
  check(kv.link(4, CODE), "A-01: /kt_link")
  check(kv.handle(req(CODE), "10.0.0.5", 1000) == 200, "A-01: the /kt_link code answers")
  local status, body = kv.handle(req(CODE2), "10.0.0.5", 2000)
  check(status == 403 and body:find("linked_elsewhere", 1, true), "A-01: a live /kt_link link still wins")
  check(kv.handle(req(CODE2), "10.0.0.5", 120000) == 200, "A-01: after its TTL the new automatic code links")
  check(kv.handle(req(CODE), "10.0.0.5", 121000) == 403, "A-01: the expired /kt_link code is not revived")
end

do -- A-01: link_ttl 0 = no expiry: a restarted trainer links after a disconnect and reconnect
  local api = auto_mock()
  api.players[4] = { name = "Henry", uid = "u-h", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api, { link_ttl_minutes = 0 })
  local day = 86400000
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 200, "A-01: linked, no TTL")
  local status, body = kv.handle(req(CODE2), "10.0.0.5", 10 * day)
  check(status == 403 and body:find("linked_elsewhere", 1, true), "A-01: no TTL: the first link stays active")
  api.players[4] = nil
  kv.unlink(4)  -- KtVitalsOnDisconnect
  api.players[4] = { name = "Henry", uid = "u-h", ip = "10.0.0.5", in_world = true, health = 60, stamina = 20 }
  kv.on_connect(4)
  status, body = kv.handle(req(CODE2), "10.0.0.5", 10 * day + 1)
  check(status == 200 and body:find('"health":60', 1, true), "A-01: after a reconnect the new code links")
  status, body = kv.handle(req(CODE), "10.0.0.5", 10 * day + 2)
  check(status == 403 and body:find("linked_elsewhere", 1, true), "A-01: the pre-reconnect code does not take it back")
end

do -- A-01: an expired link of the pid's previous holder neither blocks nor serves its new holder
  local api = auto_mock()
  api.players[4] = { name = "Henry", uid = "u-h", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api, { link_ttl_minutes = 1 })
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 200, "A-01: Henry linked")
  -- worst case: Hans gets pid 4 and the game mode never called on_connect
  api.players[4] = { name = "Hans", uid = "u-x", ip = "10.0.0.5", in_world = true, health = 99, stamina = 99 }
  local status, body = kv.handle(req(CODE), "10.0.0.5", 120000)
  check(status == 403 and not body:find('"health"', 1, true), "A-01: Henry's old code does not reach Hans")
  status, body = kv.handle(req(CODE2), "10.0.0.5", 121000)
  check(status == 200 and body:find('"health":99', 1, true), "A-01: Hans's own new code links")
  status, body = kv.handle(req(CODE), "10.0.0.5", 122000)
  check(status == 403 and not body:find('"health"', 1, true), "A-01: Henry's code still does not reach Hans")
end

do -- a known code used from another address does not reach the player
  local api = auto_mock()
  api.players[4] = { name = "Henry", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api)
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 200, "linked from the player's address")
  local status, body = kv.handle(req(CODE), "10.0.0.66", 1)
  check(status == 403 and body:find("not_linked", 1, true), "the same code from another address is refused")
end

do -- the player leaves and someone else gets the pid: the old link is gone, the new one is the newcomer's own
  local api = auto_mock()
  api.players[4] = { name = "Henry", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api)
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 200, "linked")
  api.players[4] = { name = "Ulrich", ip = "10.0.0.8", in_world = true, health = 10, stamina = 10 }
  check(kv.handle(req(CODE), "10.0.0.5", 1) == 403, "the old trainer does not reach the pid's new holder")
  local status, body = kv.handle(req(CODE2), "10.0.0.8", 2)
  check(status == 200 and body:find('"health":10', 1, true), "the new holder's own trainer links")
end

do -- an automatic link past its time is checked afresh, not refused
  local api = auto_mock()
  api.players[4] = { name = "Henry", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api, { link_ttl_minutes = 1 })
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 200, "linked")
  check(kv.handle(req(CODE), "10.0.0.5", 120000) == 200, "expired automatic link is renewed from the address")
  api.players[4].ip = "10.0.0.6"
  local status, body = kv.handle(req(CODE), "10.0.0.5", 400000)
  check(status == 403 and body:find("no_player_at_address", 1, true), "a player who moved address is not reached from the old one")
end

do -- a code bound once belongs to that player for good: after they leave, another player at the address is not reached
  local api = auto_mock()
  api.players[4] = { name = "Henry", uid = "u-h", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api)
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 200, "Henry's trainer linked")
  api.players[4] = nil
  kv.unlink(4)
  api.players[5] = { name = "Hans", uid = "u-x", ip = "10.0.0.5", in_world = true, health = 99, stamina = 99 }
  local status, body = kv.handle(req(CODE), "10.0.0.5", 1)
  check(status == 403 and not body:find('"health"', 1, true), "Henry's old code is not re-bound to Hans")
  check(kv.handle(req(CODE2), "10.0.0.5", 2) == 200, "Hans's own trainer links")
end

do -- the same after the link's time runs out
  local api = auto_mock()
  api.players[4] = { name = "Henry", uid = "u-h", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api, { link_ttl_minutes = 1 })
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 200, "linked")
  api.players[4] = { name = "Hans", uid = "u-x", ip = "10.0.0.5", in_world = true, health = 99, stamina = 99 }
  local status, body = kv.handle(req(CODE), "10.0.0.5", 120000)
  check(status == 403 and not body:find('"health"', 1, true), "an expired code is not renewed for someone else")
end

do -- /kt_link cannot strip an automatic link's address pin
  local api = auto_mock()
  api.players[4] = { name = "Henry", uid = "u-h", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api)
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 200, "linked by address")
  check(not kv.link(4, CODE), "/kt_link with an address-bound code is refused")
  check(kv.handle(req(CODE), "10.0.0.66", 1) == 403, "still answers only its own address")
  api.players[6] = { name = "Ulrich", uid = "u-u", ip = "10.0.0.7", in_world = true, health = 1, stamina = 1 }
  api.players[4] = nil
  kv.unlink(4)
  check(not kv.link(6, CODE), "a code once bound to Henry cannot be typed in by someone else")
end

do -- a /kt_link code answers only the address it was first used from (it travels over plain HTTP)
  local api = mock()
  api.players[1] = { name = "A", uid = "u-a", in_world = true, health = 5, stamina = 5 }
  local kv = M.new(api)
  kv.link(1, CODE)
  check(kv.handle(req(CODE), "10.0.0.1", 0) == 200, "first use pins the address")
  local status, body = kv.handle(req(CODE), "10.0.0.2", 1)
  check(status == 403 and not body:find('"health"', 1, true), "a captured code from another address is refused")
  check(kv.handle(req(CODE), "10.0.0.1", 2) == 200, "the pinned address still works")
  kv.link(1, CODE)  -- typed again: a fresh link, pinned again on its first use
  check(kv.handle(req(CODE), "10.0.0.3", 3) == 200, "relinking starts a new pin")
end

do -- the "bound for good" memory survives a /reload of the mode (KtVitalsInit makes a new instance)
  local saved = KT_VITALS_BOUND
  KT_VITALS_BOUND = { [CODE] = "Henry\0u-h" }
  local api = auto_mock()
  api.players[5] = { name = "Hans", uid = "u-x", ip = "10.0.0.5", in_world = true, health = 9, stamina = 9 }
  local kv = M.new(api, { bound = KT_VITALS_BOUND })
  check(kv.handle(req(CODE), "10.0.0.5", 0) == 403, "a code bound before the reload is not re-bound to someone else")
  KT_VITALS_BOUND = saved
end

do -- a malformed code is never bound
  local api = auto_mock()
  api.players[4] = { name = "Henry", ip = "10.0.0.5", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api)
  check(kv.handle(req("short"), "10.0.0.5", 0) == 403, "a malformed code is refused")
  check(kv.handle(req(nil), "10.0.0.5", 0) == 403, "no code is refused")
end

do -- a server without GetPlayerIP/GetPlayers: no automatic link, refused as before
  local api = mock()
  api.players[4] = { name = "Henry", in_world = true, health = 50, stamina = 20 }
  local kv = M.new(api)
  local status, body = kv.handle(req(CODE), "10.0.0.5", 0)
  check(status == 403 and body:find("not_linked", 1, true), "no address API: not linked")
end

-- Found on a real KcdMp.Server (live_companion.sh address, 2026-12-24): NLua's tostring() of a .NET
-- IPAddress gives "127.0.0.1: 1752773402" (value, then the object's hash) - the address must still compare.
do
  check(M.normalize_address("127.0.0.1: 1752773402") == "127.0.0.1", "NLua tostring suffix stripped")
  check(M.normalize_address("::ffff:10.0.0.5: 42") == "10.0.0.5", "NLua suffix on an IPv4-mapped address")
  check(M.normalize_address("::1") == "::1", "IPv6 loopback kept")
  check(M.normalize_address("fe80::1:2") == "fe80::1:2", "IPv6 without the NLua suffix kept")
  check(M.normalize_address(" 10.0.0.1 ") == "10.0.0.1", "trimmed")
end

print(string.format("%d checks, %d failures", count, failures))
os.exit(failures == 0 and 0 or 1)
