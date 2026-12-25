-- The KCD:MP server API as the tests know it: the snapshot (tests/lua/sdk_api_054.txt) or the official KcdMp.d.lua,
-- and the audit of Lua sources against it. Used by test_sdk_contract.lua and kcdmp_sim.lua.
local scan = require("lua_scan").scan
local C = { SNAPSHOT = "tests/lua/sdk_api_054.txt" }

-- Lua's own globals the companion may use. Deliberately without _G, _ENV, load, dofile, debug and the like: through
-- those a name could reach the server unseen by this audit.
C.LUA = {}
for n in ("assert error ipairs math next package pairs pcall require select setmetatable string table tonumber tostring type"):gmatch("%a+") do
  C.LUA[n] = true
end
-- Documented outside KcdMp.d.lua (guide "Lua server scripting": trusted server Lua has the .NET class library).
C.DOCUMENTED_GLOBALS = { luanet = true }

function C.read(path)
  local f = io.open(path, "rb")
  if not f then return nil end
  local s = f:read("a"):gsub("\r\n", "\n")
  f:close()
  return s
end

-- name -> { params = { { name=, type=, optional= } }, vararg =, returns = { type } } from a LuaLS definition file
function C.parse_definitions(text)
  local out, types, returns = {}, {}, {}
  for line in (text .. "\n"):gmatch("([^\n]*)\n") do
    local pn, opt, pt = line:match("^%-%-%-@param%s+([%w_%.]+)(%??)%s+(%S+)")
    local rt = line:match("^%-%-%-@return%s+(%S+)")
    local name, params = line:match("^function ([%w_]+)%(([^)]*)%)")
    if pn then
      types[pn] = { type = pt, optional = opt == "?" }
    elseif rt then
      returns[#returns + 1] = rt
    elseif name then
      local sig = { params = {}, returns = returns }
      for p in params:gmatch("[%w_%.]+") do
        if p == "..." then
          sig.vararg = true
        else
          local t = types[p] or { type = "any" }
          sig.params[#sig.params + 1] = { name = p, type = t.type, optional = t.optional or false }
        end
      end
      out[name] = sig
    end
    if not line:match("^%-%-%-") then types, returns = {}, {} end
  end
  return out
end

function C.format(name, sig)
  local ps = {}
  for _, p in ipairs(sig.params) do ps[#ps + 1] = p.name .. (p.optional and "?" or "") .. ": " .. p.type end
  if sig.vararg then ps[#ps + 1] = "..." end
  return name .. "(" .. table.concat(ps, ", ") .. ")" .. (#sig.returns > 0 and " -> " .. table.concat(sig.returns, ", ") or "")
end

-- the snapshot's lines, as C.format writes them; returns the table and the lines that are not in that form
function C.parse_snapshot(text)
  local out, bad = {}, {}
  for line in text:gmatch("[^\r\n]+") do
    if line:sub(1, 1) ~= "#" then
      local name, params, rest = line:match("^([%w_]+)%((.-)%)(.*)$")
      local sig = { params = {}, returns = {} }
      if name then
        for p in params:gmatch("[^,]+") do
          p = p:match("^%s*(.-)%s*$")
          local pn, opt, pt = p:match("^([%w_]+)(%??): (%S+)$")
          if p == "..." then sig.vararg = true
          elseif pn then sig.params[#sig.params + 1] = { name = pn, type = pt, optional = opt == "?" } end
        end
        for r in (rest:match("^ %-> (.+)$") or ""):gmatch("[^,%s]+") do sig.returns[#sig.returns + 1] = r end
      end
      if name and C.format(name, sig) == line then out[name] = sig else bad[#bad + 1] = line end
    end
  end
  return out, bad
end

-- does a value of Lua type `have` satisfy the documented type `want` ("string|number", "any", ...)?
function C.accepts(want, have)
  for t in want:gmatch("[^|]+") do
    if t == "any" or t == have then return true end
  end
  return false
end

local STATIC = { number = true, string = true, boolean = true, ["nil"] = true, table = true, ["function"] = true }

-- Audits sources = { [path] = text } against sdk (name -> signature). own: name prefixes the sources may define.
-- Returns the problems (sorted strings) and the set of SDK names in use.
function C.audit(sources, sdk, own)
  local problems, used, scans, defined = {}, {}, {}, {}
  local function problem(path, line, text) problems[#problems + 1] = path .. ":" .. line .. ": " .. text end
  local function is_own(n)
    for _, prefix in ipairs(own or {}) do if n:sub(1, #prefix) == prefix then return true end end
    return false
  end
  for path, text in pairs(sources) do
    scans[path] = scan(text, path)
    for _, g in ipairs(scans[path].globals) do
      if g.mode == "write" then defined[g.name] = true end
    end
  end
  local wired, wires = {}, 0  -- keys of the `local api = { ... }` table a game mode's globals are passed in
  for path, r in pairs(scans) do
    for key, v in pairs(r.tables.api or {}) do
      wires = wires + 1
      wired[key] = true
      if not sdk[key] then problem(path, v.key_line, "api." .. key .. " is not a documented KCD:MP function") end
      if v.kind ~= "name" or v.name ~= key then problem(path, v.key_line, "api." .. key .. " is not wired to the global " .. key) end
    end
  end
  for path, r in pairs(scans) do
    for _, g in ipairs(r.globals) do
      if sdk[g.name] then
        used[g.name] = true
        if g.mode == "write" and not g.name:match("^On%u") then problem(path, g.line, "overwrites the server's " .. g.name) end
      elseif g.mode == "write" then
        if not is_own(g.name) then problem(path, g.line, "defines the undocumented global " .. g.name) end
      elseif is_own(g.name) then
        if not defined[g.name] then problem(path, g.line, g.name .. " is not defined by any companion source") end
      elseif not C.LUA[g.name] and not C.DOCUMENTED_GLOBALS[g.name] then
        problem(path, g.line, "unknown global " .. g.name .. " (not in the KCD:MP SDK)")
      end
    end
    for _, f in ipairs(r.fields) do
      if f.base == "api" then
        if sdk[f.key] then used[f.key] = true
        else problem(path, f.line, "unknown function api." .. f.key .. " (not in the KCD:MP SDK)") end
        if wires > 0 and not wired[f.key] then problem(path, f.line, "api." .. f.key .. " is used but never wired in") end
      end
    end
    for _, c in ipairs(r.calls) do
      local n = c.path:match("^api%.([%w_]+)$") or (c.global and c.path) or nil
      local sig = n and sdk[n]
      if sig then
        for i, a in ipairs(c.args) do
          local want = sig.params[i]
          if not want then
            if not sig.vararg then problem(path, c.line, n .. " takes " .. #sig.params .. " argument(s), given " .. #c.args) break end
          elseif STATIC[a.kind] and not C.accepts(want.type, a.kind) and not (a.kind == "nil" and want.optional) then
            problem(path, c.line, n .. ": argument " .. i .. " (" .. want.name .. ") is " .. a.kind .. ", documented " .. want.type)
          end
        end
        local need = 0
        for i, q in ipairs(sig.params) do if not q.optional then need = i end end
        if #c.args < need and not c.open then
          problem(path, c.line, n .. " needs at least " .. need .. " argument(s), given " .. #c.args)
        end
      end
    end
  end
  table.sort(problems)
  return problems, used, scans
end

return C
