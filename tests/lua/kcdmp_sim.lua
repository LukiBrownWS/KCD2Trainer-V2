-- A simulated KCD:MP game mode host for the companion's REAL files. It is a stand-in, not a server: it shows how the
-- modules work together and that they keep to the documented API, never what a real server or player does.
-- Strict on purpose: a global that is not documented raises, every call's arguments and every returned value are
-- checked against the snapshot's types (sdk_contract.lua), and only the companion's own files can be required.
local C = require("sdk_contract")
local Sim = {}

local LISTED_NIL = { GetItemInfo = true, GetPlayerIP = true }  -- answers nil for an unknown item / (0.54.0) no player

local function encode(v)
  if type(v) == "table" then
    local parts = {}
    if #v > 0 or next(v) == nil then
      for _, x in ipairs(v) do parts[#parts + 1] = encode(x) end
      return "[" .. table.concat(parts, ",") .. "]"
    end
    local keys = {}
    for k in pairs(v) do keys[#keys + 1] = k end
    table.sort(keys)
    for _, k in ipairs(keys) do parts[#parts + 1] = encode(tostring(k)) .. ":" .. encode(v[k]) end
    return "{" .. table.concat(parts, ",") .. "}"
  end
  if type(v) == "string" then return '"' .. v:gsub('[\\"]', "\\%0"):gsub("\n", "\\n") .. '"' end
  return v == nil and "null" or tostring(v)
end
local function decode_flat(text)  -- flat objects only: what the trainer sends
  local out = {}
  if not text:match("^%s*{.*}%s*$") then return nil, "not an object" end
  for k, v in text:gmatch('"([%w_]+)"%s*:%s*("?[^,}"]*"?)') do
    if v:sub(1, 1) == '"' then out[k] = v:sub(2, -2)
    elseif v == "true" or v == "false" then out[k] = v == "true"
    elseif v ~= "null" then out[k] = math.tointeger(tonumber(v)) or tonumber(v) end
  end
  return out
end

-- opts: dir (the companion's folder), without = { [API name] = true } (a server that lacks them),
--       settings (Lua source used instead of kt_settings.lua), stock (source of a stand-in freeroam.lua)
function Sim.new(opts)
  local sdk = C.parse_snapshot(assert(C.read(C.SNAPSHOT)))
  local self = { log = {}, chat = {}, players = {}, catalogue = {}, commands = {}, timers = {}, violations = {}, calls = {},
                 now = 1000, listeners = {} }
  local function violation(text) self.violations[#self.violations + 1] = text error(text, 0) end

  local impl = {}
  function impl.Log(...) self.log[#self.log + 1] = table.concat({ ... }, " ") end
  function impl.GetServerTime() return self.now end
  function impl.GetPlayers() local t = {} for pid in pairs(self.players) do t[#t + 1] = pid end table.sort(t) return t end
  local function of(pid, key, none) local pl = self.players[pid] if pl then return pl[key] end return none end
  function impl.GetPlayerIP(pid) return of(pid, "ip", nil) end
  function impl.GetPlayerName(pid) return of(pid, "name", nil) end
  function impl.GetPlayerUid(pid) return of(pid, "uid", "") end
  function impl.IsPlayerConnected(pid) return self.players[pid] ~= nil end
  function impl.IsPlayerInWorld(pid) return of(pid, "in_world", false) end
  function impl.IsPlayerDead() return false end
  function impl.IsPlayerAdmin(pid) return of(pid, "admin", false) end
  function impl.GetPlayerHealth(pid) return of(pid, "health", -1) end
  function impl.GetPlayerMaxHealth(pid) return self.players[pid] and 100 or -1 end
  function impl.GetPlayerStamina(pid) return of(pid, "stamina", -1) end
  function impl.GetPlayerMaxStamina(pid) return self.players[pid] and 100 or -1 end
  function impl.GetPlayerInventory(pid)
    local copy = {}
    for class, n in pairs(of(pid, "bag", {})) do copy[#copy + 1] = { class = class, amount = n, health = 100 } end
    return copy
  end
  function impl.GivePlayerItem(pid, item, amount)
    local bag = of(pid, "bag", nil)
    if not bag then return false end
    bag[item] = (bag[item] or 0) + (amount or 1)
    return true
  end
  function impl.GetItemInfo(key) return self.catalogue[key] end
  function impl.SendClientMessage(pid, _, text)
    if not self.players[pid] then return false end
    self.chat[#self.chat + 1] = text
    return true
  end
  function impl.RegisterCommand(name, fn) self.commands[name] = fn return true, "" end
  function impl.SetTimer(fn, ms, repeating) self.timers[#self.timers + 1] = { fn = fn, ms = ms, repeating = repeating } return #self.timers end
  function impl.KillTimer(id) local had = self.timers[id] ~= nil self.timers[id] = nil return had end
  function impl.JsonEncode(v) return encode(v), "" end
  function impl.JsonDecode(text) return decode_flat(text) end

  local env = {}
  self.env = env
  for name, sig in pairs(sdk) do
    if not name:match("^On%u") and not (opts.without or {})[name] then
      local fn = assert(impl[name], "kcdmp_sim has no " .. name)
      env[name] = function(...)
        local n = select("#", ...)
        self.calls[name] = (self.calls[name] or 0) + 1
        if n > #sig.params and not sig.vararg then violation(name .. ": " .. n .. " arguments, documented " .. #sig.params) end
        for i, p in ipairs(sig.params) do
          local v = (select(i, ...))
          if not C.accepts(p.type, type(v)) and not (v == nil and p.optional) then
            violation(name .. ": " .. p.name .. " is " .. type(v) .. ", documented " .. p.type)
          end
        end
        local r = table.pack(fn(...))
        if sig.returns[1] and not C.accepts(sig.returns[1], type(r[1])) and not (r[1] == nil and LISTED_NIL[name]) then
          error("kcdmp_sim itself returns " .. type(r[1]) .. " from " .. name .. ", documented " .. sig.returns[1])
        end
        return table.unpack(r, 1, r.n)
      end
    end
  end
  for name in pairs(C.LUA) do env[name] = _G[name] end

  -- the .NET sockets, as far as kt_vitals uses them
  local pending = {}
  local types = {}
  types["System.Net.IPAddress"] = { Parse = function(text) return text end }
  types["System.Net.Sockets.TcpListener"] = function(bind, port)
    for _, l in ipairs(self.listeners) do
      if l.open and l.port == port then error("A .NET exception occurred in user-code") end
    end
    local l = { bind = bind, port = port, open = false }
    function l:Start() self.open = true end
    function l:Stop() self.open = false end
    function l:Pending() return self.open and #pending > 0 end
    function l:AcceptTcpClient() return table.remove(pending, 1) end
    self.listeners[#self.listeners + 1] = l
    return l
  end
  types["System.IO.StreamWriter"] = function(stream)
    return { Write = function(_, s) stream.out = stream.out .. s end, Flush = function() end }
  end
  env.luanet = { load_assembly = function() end, import_type = function(n) return types[n] end }

  env.package = { loaded = {} }
  env.require = function(name)
    if env.package.loaded[name] then return env.package.loaded[name] end
    local text = (name == "kt_settings" and opts.settings) or (name == "freeroam" and opts.stock) or C.read(opts.dir .. name .. ".lua")
    if not text then error("module '" .. name .. "' not found", 0) end
    local result = assert(load(text, "@" .. name .. ".lua", "t", env))() or true
    env.package.loaded[name] = result
    return result
  end
  setmetatable(env, { __index = function(_, name)
    -- optional by design: callbacks a mode may not define, the companion's own state, functions this server lacks
    if name:match("^On%u") or name:match("^KT_") or (opts.without or {})[name] then return nil end
    violation("undocumented global " .. tostring(name))
  end })

  function self.start(mode) env.require(mode) env.OnGameModeInit() end
  function self.open_ports()
    local t = {}
    for _, l in ipairs(self.listeners) do if l.open then t[#t + 1] = l.bind .. ":" .. l.port end end
    return table.concat(t, " ")
  end
  function self.logged(text)
    for _, l in ipairs(self.log) do if l:find(text, 1, true) then return true end end
    return false
  end
  -- One HTTP request through the companion's listener; ticks the timers until it is answered. nil = no answer.
  function self.http(ip, method, path, code, body)
    local request = method .. " " .. path .. " HTTP/1.1\r\nHost: x\r\nX-KT-Link: " .. code .. "\r\n" ..
                    (body and "Content-Length: " .. #body .. "\r\n" or "") .. "\r\n" .. (body or "")
    local stream = { out = "", at = 1 }
    function stream:ReadByte() self.at = self.at + 1 return request:byte(self.at - 1) end
    local closed = false
    local tcp = setmetatable({ Client = { RemoteEndPoint = { Address = { ToString = function() return ip end } } },
                               GetStream = function() return stream end, Close = function() closed = true end },
                             { __index = function(_, k) if k == "Available" then return #request - stream.at + 1 end end })
    pending[#pending + 1] = tcp
    for _ = 1, 100 do
      self.now = self.now + 50
      for _, t in pairs(self.timers) do t.fn() end
      if closed then break end
    end
    for i = #pending, 1, -1 do if pending[i] == tcp then table.remove(pending, i) end end
    local status = tonumber(stream.out:match("^HTTP/1%.1 (%d+)"))
    return status, stream.out:match("\r\n\r\n(.*)$")
  end
  return self
end

return Sim
