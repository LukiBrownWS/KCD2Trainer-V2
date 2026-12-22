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
  check(kv.handle(req(CODE), "8.8.8.8", 1000) == 200, "other address not affected")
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

print(string.format("%d checks, %d failures", count, failures))
os.exit(failures == 0 and 0 or 1)
