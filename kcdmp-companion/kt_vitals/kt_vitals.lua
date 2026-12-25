-- kt_vitals - KCD2Trainer-V2's server-side companion for KCD:MP.
--
-- Lets one player's own KCD2Trainer-V2 read that same player's server-authoritative health, stamina
-- and inventory - nothing else, and nobody else's. Installed by the SERVER OPERATOR into their own game
-- mode (see README.md). Uses only the documented KCD:MP server API (docs.kcd-mp.com):
--   RegisterCommand, SendClientMessage, GetPlayerName, GetPlayerUid, IsPlayerConnected, IsPlayerInWorld,
--   IsPlayerDead, GetPlayerHealth, GetPlayerMaxHealth, GetPlayerStamina, GetPlayerMaxStamina,
--   GetPlayerInventory, GetPlayers, GetPlayerIP, GetServerTime, SetTimer, KillTimer, JsonEncode, Log
-- plus luanet (documented: trusted server Lua has the .NET class library) for one TCP listener.
--
-- Flow (2.3.0, no chat command): the trainer makes a random 10-character code per run and sends
-- `GET /kt/v1/vitals` with header `X-KT-Link: <code>`. An unknown code is bound to the one connected
-- player whose GetPlayerIP is the request's peer address; none -> 403 no_player_at_address, several ->
-- 403 ambiguous_address, that player already bound to another live code -> 403 linked_elsewhere.
-- Such a link answers only from that address. (`/kt_link <code>` in chat still binds a code, for
-- older trainers.) A linked request receives JSON
-- {"v":1,"linked":true,"inWorld":..,"dead":..,"health":..,"maxHealth":..,"stamina":..,"maxStamina":..}.
-- `GET /kt/v1/inventory` (same header) answers {"v":1,"linked":true,"inWorld":..,"total":n,"items":[[class,
-- amount, condition 0..100 or -1, quality 1..4 or 0, worn 1/0, own name of a tagged item?], ...]}; "total"
-- larger than the list = the list was cut to fit MAX_LIST_BYTES.
-- Unknown/expired code -> 403 {"v":1,"error":"not_linked"}; too many requests -> 429.
-- The link ends when the player disconnects (call KtVitalsOnDisconnect) or relinks; it is also
-- refused if the pid now belongs to someone else (pid reuse: different name or GetPlayerUid).
--
-- This file itself never changes any player's state. Optional modules register further routes on
-- the same listener and link (kt_grant.lua: POST /kt/v1/grant - off unless the operator enables it).

local M = { PROTOCOL = 1, PATH = "/kt/v1/vitals", INVENTORY_PATH = "/kt/v1/inventory", VERSION = "2.4.2" }

-- Without any one of these the companion could only hold a port open and answer nothing useful, so it does not
-- serve at all and says which is missing. GetPlayers, GetPlayerIP and GetPlayerUid (linking by address, identity),
-- GetPlayerInventory, RegisterCommand and SendClientMessage are optional: only what needs them is off.
M.REQUIRED_API = { "GetPlayerName", "IsPlayerConnected", "IsPlayerInWorld", "IsPlayerDead", "GetPlayerHealth",
                   "GetPlayerMaxHealth", "GetPlayerStamina", "GetPlayerMaxStamina", "GetServerTime", "SetTimer",
                   "JsonEncode", "Log" }

local CODE_LEN = 10
local CODE_CHARS = "^[0-9A-HJKMNP-TV-Z]+$"  -- Crockford base32 upper-case, as the trainer makes them
local MAX_HEAD = 2048
M.MAX_BODY = 4096
local MAX_LIST_BYTES = 56000  -- the trainer reads at most 64 KiB; also below the socket's send buffer

local function trim(s) return (s:gsub("^%s+", ""):gsub("%s+$", "")) end

-- "a.b.c.d" for an IPv4 peer, also when .NET reports it IPv4-mapped ("::ffff:a.b.c.d"); "" for nil.
function M.normalize_address(a)
  if type(a) ~= "string" then return "" end
  a = trim(a):lower()
  -- NLua's tostring() of a .NET object appends ": <hash>" ("127.0.0.1: 1752773402" on a real server)
  a = a:match("^(.-): %-?%d+$") or a
  return a:match("^::ffff:(%d+%.%d+%.%d+%.%d+)$") or a
end

-- api: a table with the KCD:MP functions listed above (the real globals in a game mode, mocks in tests).
-- opts: rate_per_second (default 4), burst (default 8), color (chat line colour),
--       link_ttl_minutes (default 720 = 12 h; 0 = a link lasts until disconnect / relink / /kt_unlink).
function M.new(api, opts)
  opts = opts or {}
  local self = {
    links = {},     -- code -> { pid = n, name = s }
    by_pid = {},    -- pid -> code
    -- code -> "name\0uid" of the player an automatic link first bound it to (kept for good; the game
    -- mode passes a global table so it also survives a /reload)
    bound = type(opts.bound) == "table" and opts.bound or {},
    buckets = {},   -- remote address -> { tokens = n, at = ms }
    rate = opts.rate_per_second or 4,
    burst = opts.burst or 8,
    color = opts.color or 0xFFD070FF,
    link_ttl = math.max(0, tonumber(opts.link_ttl_minutes or 720) or 720) * 60000,
  }
  local function now_ms()
    if not api.GetServerTime then return 0 end
    local ok, t = pcall(api.GetServerTime)
    return ok and tonumber(t) or 0
  end

  local function tell(pid, text)
    if not api.SendClientMessage then return end
    api.SendClientMessage(pid, self.color, "[kt_vitals] " .. text)
  end

  local function uid_of(pid)
    if not api.GetPlayerUid then return "" end
    local ok, uid = pcall(api.GetPlayerUid, pid)
    return (ok and type(uid) == "string") and uid or ""
  end

  local function ip_of(pid)
    if type(api.GetPlayerIP) ~= "function" then return "" end
    local ok, ip = pcall(api.GetPlayerIP, pid)
    return (ok and type(ip) == "string") and M.normalize_address(ip) or ""
  end

  -- Is `link` still the same person it was made for? Names are not unique; the uid (when the
  -- player's game sent one) is - both must still match. An automatic link also needs the player
  -- still at the address it was made for.
  local function still_valid(link)
    return api.IsPlayerConnected(link.pid) and api.GetPlayerName(link.pid) == link.name and
           uid_of(link.pid) == link.uid and (not link.by_address or ip_of(link.pid) == link.ip)
  end

  -- Has `link` outlived link_ttl at server time `t`? (A clock that went back counts as expired.)
  local function expired(link, t)
    return self.link_ttl > 0 and link.at ~= nil and (t - link.at > self.link_ttl or t < link.at)
  end

  -- Automatic link (no chat command): the request's peer address is compared with GetPlayerIP of
  -- every connected player. Only exactly one match links, and only when that player has no other
  -- live link (the first trainer from the player's address wins; a second one is refused, never
  -- silently swapped in). Returns the link, or nil and the error code.
  local function auto_link(code, remote, now)
    if type(api.GetPlayers) ~= "function" or type(api.GetPlayerIP) ~= "function" then return nil, "not_linked" end
    if type(code) ~= "string" or #code ~= CODE_LEN or not code:match(CODE_CHARS) then return nil, "not_linked" end
    local addr = M.normalize_address(remote)
    if addr == "" or addr == "?" then return nil, "no_player_at_address" end
    local ok, pids = pcall(api.GetPlayers)
    if not ok or type(pids) ~= "table" then return nil, "not_linked" end
    local found
    for _, pid in ipairs(pids) do
      if api.IsPlayerConnected(pid) and ip_of(pid) == addr then
        if found then return nil, "ambiguous_address" end
        found = pid
      end
    end
    if not found then return nil, "no_player_at_address" end
    -- a code bound once stays that player's: never re-bound to whoever is at the address later
    -- (after a disconnect or an expired link)
    local who = tostring(api.GetPlayerName(found)) .. "\0" .. uid_of(found)
    if self.bound[code] and self.bound[code] ~= who then return nil, "not_linked" end
    local held = self.by_pid[found]
    local other = held and held ~= code and self.links[held]
    -- only an ACTIVE other link wins: one past link_ttl no longer blocks the player's new code (A-01:
    -- a restarted trainer); it is dropped below by unlink(found) and its code is not revived
    if other and still_valid(other) and not expired(other, now) then return nil, "linked_elsewhere" end
    local stale = self.links[code]
    if stale then self.by_pid[stale.pid] = nil end
    self.unlink(found)
    -- by_address: proves only "someone at the player's IP" - modules that change the character
    -- (kt_grant) refuse such a link unless the operator allows it (grant.allow_address_link)
    local link = { pid = found, name = api.GetPlayerName(found), uid = uid_of(found), ip = addr, peer = addr,
                   at = now, by_address = true }
    self.bound[code] = who
    self.links[code] = link
    self.by_pid[found] = code
    return link
  end

  -- How many connected players come from `addr` right now (nil when the server cannot tell). Modules
  -- that change a character over an address link check this again on every request: a second
  -- player at the same address after the link was made makes the address ambiguous again.
  function self.players_at(addr)
    if type(api.GetPlayers) ~= "function" or type(api.GetPlayerIP) ~= "function" then return nil end
    local ok, pids = pcall(api.GetPlayers)
    if not ok or type(pids) ~= "table" then return nil end
    local n = 0
    for _, pid in ipairs(pids) do
      if api.IsPlayerConnected(pid) and ip_of(pid) == addr then n = n + 1 end
    end
    return n
  end

  -- A player (re)connected on this pid: a link left from a previous holder of the pid must not carry
  -- over (call from OnPlayerConnect; KtVitalsOnConnect).
  function self.on_connect(pid) self.unlink(pid) end

  function self.unlink(pid)
    local code = self.by_pid[pid]
    if code then self.links[code] = nil end
    self.by_pid[pid] = nil
  end

  -- `/kt_link <code>`
  function self.link(pid, args)
    local code = trim(args or "")
    if #code ~= CODE_LEN or not code:match(CODE_CHARS) then
      tell(pid, "usage: /kt_link <the 10-character code shown in KCD2Trainer-V2's Multiplayer panel>")
      return false
    end
    -- a code an automatic link has used keeps its address pin and its player: /kt_link must not
    -- turn it into a link that answers from anywhere
    if self.bound[code] then
      tell(pid, "that code is already in use - restart the trainer for a new code")
      return false
    end
    local holder = self.links[code]
    -- a stale holder (disconnected, or its pid now someone else) may be taken over: the code is
    -- only known to the trainer that showed it, so this is the same player reconnecting
    if holder and holder.pid ~= pid and still_valid(holder) then
      tell(pid, "that code is already linked to another player - restart the trainer for a new code")
      return false
    end
    if holder and holder.pid ~= pid then self.by_pid[holder.pid] = nil end
    self.unlink(pid)
    self.links[code] = { pid = pid, name = api.GetPlayerName(pid), uid = uid_of(pid), at = now_ms() }
    self.by_pid[pid] = code
    tell(pid, "linked: your KCD2Trainer-V2 can now read your own health, stamina and inventory (read-only)")
    return true
  end

  -- `/kt_unlink`: the player revokes their own link (the trainer's code stops working at once).
  function self.unlink_command(pid)
    local had = self.by_pid[pid] ~= nil
    self.unlink(pid)
    tell(pid, had and "unlinked: your trainer's code no longer works - /kt_link again to reconnect it"
                  or "you had no link")
  end

  local function allow(remote, now)
    local b = self.buckets[remote]
    if not b then
      b = { tokens = self.burst, at = now }
      self.buckets[remote] = b
    end
    local elapsed = now - b.at
    if elapsed < 0 then elapsed = 0 end  -- GetServerTime wraps after ~49 days
    b.tokens = math.min(self.burst, b.tokens + elapsed * self.rate / 1000)
    b.at = now
    if b.tokens < 1 then return false end
    b.tokens = b.tokens - 1
    return true
  end

  -- Drops rate-limit buckets idle for over a minute (they would be full again anyway).
  function self.prune(now)
    for remote, b in pairs(self.buckets) do
      if now - b.at > 60000 or now < b.at then self.buckets[remote] = nil end
    end
  end
  function self.bucket_count()
    local n = 0
    for _ in pairs(self.buckets) do n = n + 1 end
    return n
  end

  local function reply(status, value)
    local ok, body = pcall(api.JsonEncode, value)
    if not ok or type(body) ~= "string" then return 500, '{"v":1,"error":"internal"}' end
    return status, body
  end
  self.reply = reply

  -- The linked player's identity, for modules keying their own records by player (not by pid,
  -- which the server reuses): uid when the player's game sent one, else the name.
  function self.identity(link)
    if link.uid and link.uid ~= "" then return "uid:" .. link.uid end
    return "name:" .. tostring(link.name)
  end

  -- Extra routes ("POST /kt/v1/grant" -> fn(ctx)); fn returns status, value (a table, JSON-encoded).
  -- Every route requires a valid link: ctx = { link, pid, body, now, remote, head }.
  self.routes = {}
  function self.add_route(method, path, fn) self.routes[method .. " " .. path] = fn end

  -- a finite number as an integer, else nil
  local function int(v)
    v = tonumber(v)
    if not v or v ~= v or math.abs(v) > 2147483647 then return nil end
    return math.floor(v)
  end

  -- The linked player's own inventory records. Entries without a class or a positive amount are skipped.
  self.add_route("GET", M.INVENTORY_PATH, function(ctx)
    if type(api.GetPlayerInventory) ~= "function" then
      return 503, { v = M.PROTOCOL, error = "server_api_missing", message = "GetPlayerInventory" }
    end
    if not api.IsPlayerInWorld(ctx.pid) then
      return 200, { v = M.PROTOCOL, linked = true, inWorld = false }
    end
    local items, total, bytes = {}, 0, 0
    for _, e in ipairs(api.GetPlayerInventory(ctx.pid) or {}) do
      local class = type(e) == "table" and type(e.class) == "string" and e.class:match("^[%x%-]+$")
      local amount = class and int(e.amount)
      if amount and amount > 0 and #class <= 64 then
        total = total + 1
        local row = { class, amount, int(e.health) or -1, int(e.quality) or 0, e.worn == true and 1 or 0 }
        local name = type(e.name) == "string" and e.name:gsub("%c", "") or ""
        if name ~= "" and #name <= 96 then row[6] = name end
        bytes = bytes + #class + 48 + (row[6] and 6 * #name or 0)  -- 6: a byte escaped as \u00XX
        if bytes <= MAX_LIST_BYTES then items[#items + 1] = row end
      end
    end
    return 200, { v = M.PROTOCOL, linked = true, inWorld = true, total = total, items = items }
  end)

  local function header(head, wanted)
    for line in head:gmatch("[^\r\n]+") do
      local name, value = line:match("^([%w%-]+):%s*(.-)%s*$")
      if name and name:lower() == wanted then return value end
    end
  end

  -- head: the request line and headers (up to the blank line). remote: the peer's address text.
  -- body: the request body ("" when none). Returns status code, JSON body.
  function self.handle(head, remote, now, body)
    if not allow(remote or "?", now or 0) then return reply(429, { v = M.PROTOCOL, error = "rate_limited" }) end
    local method, path = head:match("^(%u+) (%S+) HTTP/1%.[01]\r?\n")
    if not method then return reply(400, { v = M.PROTOCOL, error = "bad_request" }) end
    local route = self.routes[method .. " " .. path]
    if not route and (method ~= "GET" or path ~= M.PATH) then
      return reply(404, { v = M.PROTOCOL, error = "not_found" })
    end
    local code = header(head, "x-kt-link")
    local link = code and self.links[code]
    -- a link answers only the address it was made from / first used from (the code travels over plain HTTP)
    if link and link.peer and M.normalize_address(remote) ~= link.peer then
      return reply(403, { v = M.PROTOCOL, error = "not_linked" })
    end
    if not link or not still_valid(link) then
      local why
      link, why = auto_link(code, remote, now or 0)
      if not link then return reply(403, { v = M.PROTOCOL, error = why }) end
    end
    if not link.peer then link.peer = M.normalize_address(remote) end  -- a /kt_link link: pinned on first use
    local t = now or 0
    if expired(link, t) then
      self.unlink(link.pid)  -- expired: an automatic link is checked afresh, a /kt_link one must be typed again
      local why
      if link.by_address then link, why = auto_link(code, remote, t) end
      if not link or not link.by_address then return reply(403, { v = M.PROTOCOL, error = why or "link_expired" }) end
    end
    if route then
      local ok, status, value = pcall(route, { link = link, pid = link.pid, body = body or "", now = now or 0,
                                               remote = remote, head = head })
      if not ok then
        api.Log("[kt_vitals] route " .. method .. " " .. path .. " failed: " .. tostring(status))
        return reply(500, { v = M.PROTOCOL, error = "internal" })
      end
      return reply(status, value)
    end
    local pid = link.pid
    if not api.IsPlayerInWorld(pid) then
      return reply(200, { v = M.PROTOCOL, linked = true, inWorld = false, dead = api.IsPlayerDead(pid) == true })
    end
    return reply(200, {
      v = M.PROTOCOL, linked = true, inWorld = true, dead = api.IsPlayerDead(pid) == true,
      health = api.GetPlayerHealth(pid), maxHealth = api.GetPlayerMaxHealth(pid),
      stamina = api.GetPlayerStamina(pid), maxStamina = api.GetPlayerMaxStamina(pid),
    })
  end

  return self
end

local REASONS = { [200] = "OK", [400] = "Bad Request", [403] = "Forbidden", [404] = "Not Found",
                  [409] = "Conflict", [410] = "Gone", [413] = "Payload Too Large", [429] = "Too Many Requests",
                  [500] = "Internal Server Error", [503] = "Service Unavailable" }

function M.http_response(status, body)
  return "HTTP/1.1 " .. status .. " " .. (REASONS[status] or "Error") .. "\r\n" ..
         "Content-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\n" ..
         "Content-Length: " .. #body .. "\r\n\r\n" .. body
end

-- Serves `instance` over TCP from a SetTimer poll - never blocks the simulation thread: it accepts
-- only Pending() connections and reads only the bytes already Available. Each client is handled in
-- its own pcall and is ALWAYS closed and dropped afterwards, so one failing peer (reset connection,
-- write error) can never wedge the listener. Returns the listener, or nil and the reason.
-- opts: port (required), bind (default "0.0.0.0"), poll_ms (default 50).
function M.serve(instance, api, opts)
  if type(opts) ~= "table" or not tonumber(opts.port) then return nil, "serve needs { port = <tcp port> }" end
  local ok, listener = pcall(function()
    for _, a in ipairs({ "System.Net.Primitives", "System.Net.Sockets", "System.Runtime" }) do
      pcall(luanet.load_assembly, a)
    end
    local TcpListener = luanet.import_type("System.Net.Sockets.TcpListener")
    local IPAddress = luanet.import_type("System.Net.IPAddress")
    assert(TcpListener and IPAddress, ".NET socket types are not available")
    local l = TcpListener(IPAddress.Parse(opts.bind or "0.0.0.0"), tonumber(opts.port))
    l:Start()
    return l
  end)
  if not ok then
    -- .NET's own text is just "A .NET exception occurred in user-code": say what was being opened
    return nil, "cannot listen on TCP " .. (opts.bind or "0.0.0.0") .. ":" .. tostring(opts.port) ..
                " - is the port already in use (another server or a second copy), or the bind address not " ..
                "one of this machine's? (" .. tostring(listener) .. ")"
  end
  local StreamWriter = luanet.import_type("System.IO.StreamWriter")
  api.Log("[kt_vitals] listening on TCP " .. (opts.bind or "0.0.0.0") .. ":" .. tostring(opts.port))

  local clients = {}
  local MAX_CLIENTS, TIMEOUT_MS = 16, 2000
  local last_error, last_prune = nil, nil

  local function report(err)
    if tostring(err) ~= last_error then
      last_error = tostring(err)
      api.Log("[kt_vitals] serve error: " .. last_error)
    end
  end

  local function respond(c, status, body)
    local w = StreamWriter(c.stream)
    w:Write(M.http_response(status, body))
    w:Flush()
  end

  -- true when this client is finished (answered, timed out, oversized). Reads only the bytes
  -- already Available: the head first, then a body of exactly Content-Length bytes (at most MAX_BODY).
  local function process(c, now)
    while c.tcp.Available > 0 and c.len < c.limit do
      c.buf[#c.buf + 1] = string.char(c.stream:ReadByte())
      c.len = c.len + 1
    end
    local data = table.concat(c.buf)
    local stop = data:find("\r\n\r\n", 1, true)
    if stop and stop + 3 > MAX_HEAD then
      respond(c, 400, '{"v":1,"error":"bad_request"}')  -- head larger than MAX_HEAD
      return true
    end
    if stop then
      local head = data:sub(1, stop + 3)
      local want = tonumber(head:lower():match("\r\ncontent%-length:%s*(%d+)") or "0") or 0
      if want > M.MAX_BODY then
        respond(c, 413, '{"v":1,"error":"body_too_large"}')
        return true
      end
      c.limit = stop + 3 + want
      if #data >= c.limit then
        local status, body = instance.handle(head, c.remote, now, data:sub(stop + 4, stop + 3 + want))
        respond(c, status, body)
        return true
      end
    end
    if not stop and c.len >= MAX_HEAD then
      respond(c, 400, '{"v":1,"error":"bad_request"}')  -- no end of head within MAX_HEAD bytes
      return true
    end
    return now - c.at > TIMEOUT_MS or now < c.at
  end

  local function step()
    local now = api.GetServerTime()
    if not last_prune or now - last_prune > 10000 or now < last_prune then
      instance.prune(now)
      last_prune = now
    end
    while #clients < MAX_CLIENTS and listener:Pending() do
      local tcp = listener:AcceptTcpClient()
      -- a whole answer fits the send buffer, so a peer that does not read never holds up the server
      pcall(function() tcp.SendBufferSize = 131072 end)
      pcall(function() tcp.SendTimeout = 1000 end)
      local remote = "?"
      -- Address:ToString() is the plain text; tostring() of the .NET object adds NLua's ": <hash>"
      -- (normalize_address strips that too, should a server's NLua differ)
      pcall(function() remote = tostring(tcp.Client.RemoteEndPoint.Address) end)
      pcall(function() remote = tcp.Client.RemoteEndPoint.Address:ToString() end)
      local got, stream = pcall(function() return tcp:GetStream() end)
      if got then
        clients[#clients + 1] = { tcp = tcp, stream = stream, buf = {}, len = 0, at = now, remote = remote,
                                  limit = MAX_HEAD }  -- raised to head + Content-Length once the head is read
      else
        pcall(function() tcp:Close() end)
      end
    end
    for i = #clients, 1, -1 do
      local c = clients[i]
      local fine, finished = pcall(process, c, now)
      if not fine then report(finished) end
      if not fine or finished then
        pcall(function() c.tcp:Close() end)
        table.remove(clients, i)
      end
    end
  end

  local timer = api.SetTimer(function()
    local fine, err = pcall(step)
    if not fine then report(err) end
  end, opts.poll_ms or 50, true)
  return listener, nil, timer
end

-- Convenience for a game mode: call KtVitalsInit({ port = 27880 }) from OnGameModeInit,
-- KtVitalsOnDisconnect(pid) from OnPlayerDisconnect and KtVitalsExit() from OnGameModeExit (a hot
-- reload discards timers and commands but not the .NET socket - KtVitalsExit() closes it so the
-- reloaded mode can listen on the same port again). Never raises into the caller's init, also on a
-- server that lacks a function (M.REQUIRED_API).
local active
function KtVitalsExit()
  if KT_VITALS_TIMER and KillTimer then
    pcall(KillTimer, KT_VITALS_TIMER)
    KT_VITALS_TIMER = nil
  end
  if KT_VITALS_LISTENER then
    pcall(function() KT_VITALS_LISTENER:Stop() end)
    KT_VITALS_LISTENER = nil
  end
end

-- Validates the top-level settings: wrong types and unknown keys are reported, never silently used.
function M.check_options(opts, log)
  local out = {}
  local function number_ok(lo) return function(v) return type(v) == "number" and v == v and v >= lo end end
  local spec = {
    port = { number_ok(1), 27880 }, bind = { function(v) return type(v) == "string" end, "0.0.0.0" },
    link_ttl_minutes = { number_ok(0), 720 }, rate_per_second = { number_ok(0.001), 4 },
    burst = { number_ok(1), 8 }, color = { number_ok(0) }, poll_ms = { number_ok(1) },
    grant = { function(v) return type(v) == "table" end },
  }
  for k, v in pairs(opts or {}) do
    if not spec[k] then
      if log then log("[kt_vitals] unknown setting '" .. tostring(k) .. "' ignored") end
    elseif spec[k][1](v) then
      out[k] = v
    elseif k == "bind" then  -- an unreadable bind address must not widen the exposure: local only
      out.bind = "127.0.0.1"
      if log then log("[kt_vitals] setting bind=" .. tostring(v) .. " is not valid - listening on 127.0.0.1 only") end
    elseif log then
      log("[kt_vitals] setting " .. k .. "=" .. tostring(v) .. " is not valid - using " .. tostring(spec[k][2]))
    end
  end
  for k, rule in pairs(spec) do
    if out[k] == nil then out[k] = rule[2] end
  end
  return out
end

-- Reads the operator's settings file (kt_settings.lua next to the game mode) afresh - a /reload of
-- the mode picks up edits (require() alone would return the copy cached before the reload).
function KtVitalsSettings(name)
  name = name or "kt_settings"
  if package and package.loaded then package.loaded[name] = nil end
  local ok, s = pcall(require, name)
  if ok and type(s) == "table" then return s end
  if Log then Log("[kt_vitals] settings file " .. name .. ".lua not loaded: " .. tostring(s)) end
  return nil
end

function KtVitalsInit(opts)
  if type(opts) ~= "table" then
    -- no settings (the file is missing or has an error): open nothing rather than guess
    KtVitalsExit()
    active = nil
    if Log then Log("[kt_vitals] NOT serving: no settings (check kt_settings.lua)") end
    return nil
  end
  opts = M.check_options(opts, Log)
  local api = {
    RegisterCommand = RegisterCommand, SendClientMessage = SendClientMessage, GetPlayerName = GetPlayerName,
    GetPlayerUid = GetPlayerUid, GetPlayers = GetPlayers, GetPlayerIP = GetPlayerIP, IsPlayerConnected = IsPlayerConnected, IsPlayerInWorld = IsPlayerInWorld,
    IsPlayerDead = IsPlayerDead, GetPlayerHealth = GetPlayerHealth, GetPlayerMaxHealth = GetPlayerMaxHealth,
    GetPlayerStamina = GetPlayerStamina, GetPlayerMaxStamina = GetPlayerMaxStamina,
    GetServerTime = GetServerTime, SetTimer = SetTimer, JsonEncode = JsonEncode, Log = Log,
    -- GetPlayerInventory: also GET /kt/v1/inventory. The rest is used only by kt_grant.lua (checked there one by one: a missing one disables grants, says which)
    GivePlayerItem = GivePlayerItem, GetPlayerInventory = GetPlayerInventory, GetItemInfo = GetItemInfo,
    IsPlayerAdmin = IsPlayerAdmin, JsonDecode = JsonDecode,
  }
  KtVitalsExit()  -- a listener left over from before a reload in this same Lua state
  local missing = {}
  for _, name in ipairs(M.REQUIRED_API) do
    if type(api[name]) ~= "function" then missing[#missing + 1] = name end
  end
  if #missing > 0 then
    active = nil
    if Log then Log("[kt_vitals] NOT serving: this server lacks " .. table.concat(missing, ", ")) end
    return nil
  end
  KT_VITALS_BOUND = KT_VITALS_BOUND or {}  -- which player each code was bound to survives a /reload of the mode
  opts.bound = KT_VITALS_BOUND
  active = M.new(api, opts)
  if opts.grant then
    local ok, grant = pcall(require, "kt_grant")
    if ok and type(grant) == "table" then
      KT_GRANT_MEMORY = KT_GRANT_MEMORY or {}  -- request_id results survive a /reload of the mode
      local attached, why = pcall(grant.attach, active, api, opts.grant, KT_GRANT_MEMORY)
      if not attached then api.Log("[kt_vitals] kt_grant failed to start: " .. tostring(why)) end
    else
      api.Log("[kt_vitals] grant settings given but kt_grant.lua could not be loaded: " .. tostring(grant))
    end
  end
  -- Not `secret = true` on purpose: the SDK says a secret command's handler "must not log or
  -- store" its argument, and the companion has to store the code to answer the trainer.
  if api.RegisterCommand then
    local ok, why = api.RegisterCommand("kt_link", function(pid, args) active.link(pid, args) end, {
      help = "Link your KCD2Trainer-V2 so it can read your own health, stamina and inventory (read-only)",
      params = "<code>",
    })
    if not ok then api.Log("[kt_vitals] RegisterCommand(kt_link) failed: " .. tostring(why)) end
    ok, why = api.RegisterCommand("kt_unlink", function(pid) active.unlink_command(pid) end, {
      help = "Revoke your KCD2Trainer-V2 link (its code stops working at once)",
    })
    if not ok then api.Log("[kt_vitals] RegisterCommand(kt_unlink) failed: " .. tostring(why)) end
  else
    api.Log("[kt_vitals] this server lacks RegisterCommand - no /kt_link and /kt_unlink, linking by address only")
  end
  local listener, err, timer = M.serve(active, api, opts)
  if listener then
    KT_VITALS_LISTENER = listener
    KT_VITALS_TIMER = timer
  else
    api.Log("[kt_vitals] NOT serving: " .. tostring(err))
  end
  return active
end

function KtVitalsOnConnect(pid)
  if active then active.on_connect(pid) end
end

function KtVitalsOnDisconnect(pid)
  if active then active.unlink(pid) end
end

return M
