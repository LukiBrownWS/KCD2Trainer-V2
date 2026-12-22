-- kt_vitals - KCD2Trainer-V2's server-side companion for KCD:MP.
--
-- Lets one player's own KCD2Trainer-V2 read that same player's server-authoritative health and
-- stamina - nothing else, and nobody else's. Installed by the SERVER OPERATOR into their own game
-- mode (see README.md). Uses only the documented KCD:MP server API (docs.kcd-mp.com):
--   RegisterCommand, SendClientMessage, GetPlayerName, GetPlayerUid, IsPlayerConnected, IsPlayerInWorld,
--   IsPlayerDead, GetPlayerHealth, GetPlayerMaxHealth, GetPlayerStamina, GetPlayerMaxStamina,
--   GetServerTime, SetTimer, KillTimer, JsonEncode, Log
-- plus luanet (documented: trusted server Lua has the .NET class library) for one TCP listener.
--
-- Flow: the trainer shows a random 10-character code; the player types `/kt_link <code>` in chat;
-- the trainer then sends `GET /kt/v1/vitals` with header `X-KT-Link: <code>` and receives JSON
-- {"v":1,"linked":true,"inWorld":..,"dead":..,"health":..,"maxHealth":..,"stamina":..,"maxStamina":..}.
-- Unknown/expired code -> 403 {"v":1,"error":"not_linked"}; too many requests -> 429.
-- The link ends when the player disconnects (call KtVitalsOnDisconnect) or relinks; it is also
-- refused if the pid now belongs to someone else (pid reuse: different name or GetPlayerUid).
--
-- Read-only: this file never changes any player's state.

local M = { PROTOCOL = 1, PATH = "/kt/v1/vitals" }

local CODE_LEN = 10
local CODE_CHARS = "^[0-9A-HJKMNP-TV-Z]+$"  -- Crockford base32 upper-case, as the trainer makes them
local MAX_HEAD = 2048

local function trim(s) return (s:gsub("^%s+", ""):gsub("%s+$", "")) end

-- api: a table with the KCD:MP functions listed above (the real globals in a game mode, mocks in tests).
-- opts: rate_per_second (default 4), burst (default 8), color (chat line colour).
function M.new(api, opts)
  opts = opts or {}
  local self = {
    links = {},     -- code -> { pid = n, name = s }
    by_pid = {},    -- pid -> code
    buckets = {},   -- remote address -> { tokens = n, at = ms }
    rate = opts.rate_per_second or 4,
    burst = opts.burst or 8,
    color = opts.color or 0xFFD070FF,
  }

  local function tell(pid, text) api.SendClientMessage(pid, self.color, "[kt_vitals] " .. text) end

  local function uid_of(pid)
    if not api.GetPlayerUid then return "" end
    local ok, uid = pcall(api.GetPlayerUid, pid)
    return (ok and type(uid) == "string") and uid or ""
  end

  -- Is `link` still the same person it was made for? Names are not unique; the uid (when the
  -- player's game sent one) is - both must still match.
  local function still_valid(link)
    return api.IsPlayerConnected(link.pid) and api.GetPlayerName(link.pid) == link.name and
           uid_of(link.pid) == link.uid
  end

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
    local holder = self.links[code]
    -- a stale holder (disconnected, or its pid now someone else) may be taken over: the code is
    -- only known to the trainer that showed it, so this is the same player reconnecting
    if holder and holder.pid ~= pid and still_valid(holder) then
      tell(pid, "that code is already linked to another player - restart the trainer for a new code")
      return false
    end
    if holder and holder.pid ~= pid then self.by_pid[holder.pid] = nil end
    self.unlink(pid)
    self.links[code] = { pid = pid, name = api.GetPlayerName(pid), uid = uid_of(pid) }
    self.by_pid[pid] = code
    tell(pid, "linked: your KCD2Trainer-V2 can now read your own health and stamina (read-only)")
    return true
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

  -- head: the request line and headers (up to the blank line). remote: the peer's address text.
  -- Returns status code, JSON body.
  function self.handle(head, remote, now)
    if not allow(remote or "?", now or 0) then return reply(429, { v = M.PROTOCOL, error = "rate_limited" }) end
    local method, path = head:match("^(%u+) (%S+) HTTP/1%.[01]\r?\n")
    if not method then return reply(400, { v = M.PROTOCOL, error = "bad_request" }) end
    if method ~= "GET" or path ~= M.PATH then return reply(404, { v = M.PROTOCOL, error = "not_found" }) end
    local code
    for line in head:gmatch("[^\r\n]+") do
      local name, value = line:match("^([%w%-]+):%s*(.-)%s*$")
      if name and name:lower() == "x-kt-link" then code = value end
    end
    local link = code and self.links[code]
    if not link or not still_valid(link) then
      return reply(403, { v = M.PROTOCOL, error = "not_linked" })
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
                  [429] = "Too Many Requests", [500] = "Internal Server Error" }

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
  if not ok then return nil, tostring(listener) end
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

  -- true when this client is finished (answered, timed out, oversized)
  local function process(c, now)
    while c.tcp.Available > 0 and c.len < MAX_HEAD do
      c.buf[#c.buf + 1] = string.char(c.stream:ReadByte())
      c.len = c.len + 1
    end
    local head = table.concat(c.buf)
    local stop = head:find("\r\n\r\n", 1, true)
    if stop then
      local status, body = instance.handle(head:sub(1, stop + 3), c.remote, now)
      local w = StreamWriter(c.stream)
      w:Write(M.http_response(status, body))
      w:Flush()
      return true
    end
    return c.len >= MAX_HEAD or now - c.at > TIMEOUT_MS or now < c.at
  end

  local function step()
    local now = api.GetServerTime()
    if not last_prune or now - last_prune > 10000 or now < last_prune then
      instance.prune(now)
      last_prune = now
    end
    while #clients < MAX_CLIENTS and listener:Pending() do
      local tcp = listener:AcceptTcpClient()
      local remote = "?"
      pcall(function() remote = tostring(tcp.Client.RemoteEndPoint.Address) end)
      local got, stream = pcall(function() return tcp:GetStream() end)
      if got then
        clients[#clients + 1] = { tcp = tcp, stream = stream, buf = {}, len = 0, at = now, remote = remote }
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
-- reloaded mode can listen on the same port again). Never raises into the caller's init.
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

function KtVitalsInit(opts)
  local api = {
    RegisterCommand = RegisterCommand, SendClientMessage = SendClientMessage, GetPlayerName = GetPlayerName,
    GetPlayerUid = GetPlayerUid, IsPlayerConnected = IsPlayerConnected, IsPlayerInWorld = IsPlayerInWorld,
    IsPlayerDead = IsPlayerDead, GetPlayerHealth = GetPlayerHealth, GetPlayerMaxHealth = GetPlayerMaxHealth,
    GetPlayerStamina = GetPlayerStamina, GetPlayerMaxStamina = GetPlayerMaxStamina,
    GetServerTime = GetServerTime, SetTimer = SetTimer, JsonEncode = JsonEncode, Log = Log,
  }
  KtVitalsExit()  -- a listener left over from before a reload in this same Lua state
  active = M.new(api, opts)
  -- Not `secret = true` on purpose: the SDK says a secret command's handler "must not log or
  -- store" its argument, and the companion has to store the code to answer the trainer.
  local ok, why = api.RegisterCommand("kt_link", function(pid, args) active.link(pid, args) end, {
    help = "Link your KCD2Trainer-V2 so it can read your own health and stamina (read-only)",
    params = "<code>",
  })
  if not ok then api.Log("[kt_vitals] RegisterCommand(kt_link) failed: " .. tostring(why)) end
  local listener, err, timer = M.serve(active, api, opts)
  if listener then
    KT_VITALS_LISTENER = listener
    KT_VITALS_TIMER = timer
  else
    api.Log("[kt_vitals] NOT serving: " .. tostring(err))
  end
  return active
end

function KtVitalsOnDisconnect(pid)
  if active then active.unlink(pid) end
end

return M
