-- A small Lua 5.4 parser for tests: what a source file reads, writes and calls, by scope. Unlike a text search it
-- does not see names in comments and strings, knows a local from a global, and gives each call's arguments.
--
-- scan(text, name) returns
--   globals = { { name=, line=, mode = "read" | "write" } }      names not bound by a local or a parameter
--   fields  = { { base=, key=, line= } }                         `base.key` / `base["key"]` on a plain name
--   dynamic = { { base=, line= } }                               `base[expr]` on a plain name
--   calls   = { { path=, args=, line=, open= } }                 `f(...)` and `base.f(...)`; pcall(f, ...) is
--                                                                recorded as the call of f. open = the last
--                                                                argument may expand to several values
--   tables  = { [local name] = { key = value } }                 `local name = { key = value, ... }`
-- An argument / value is { kind = "number"|"string"|"boolean"|"nil"|"table"|"function"|"name"|"field"|"other", ... }.
local KEYWORDS = {}
for w in ("and break do else elseif end false for function goto if in local nil not or repeat return then true until while"):gmatch("%a+") do
  KEYWORDS[w] = true
end

local function lex(s, name)
  local toks, i, line = {}, 1, 1
  local function add(t, v) toks[#toks + 1] = { t = t, v = v, line = line } end
  local function lines_in(text) for _ in text:gmatch("\n") do line = line + 1 end end
  while i <= #s do
    local ws = s:match("^%s+", i)
    if ws then lines_in(ws) i = i + #ws end
    if i > #s then break end
    local comment = s:sub(i, i + 1) == "--"
    local at = comment and i + 2 or i
    local eq = s:match("^%[(=*)%[", at)
    if eq then
      local _, stop = s:find("]" .. eq .. "]", at, true)
      assert(stop, name .. ":" .. line .. ": unfinished long bracket")
      if not comment then add("string", s:sub(at + #eq + 2, stop - #eq - 2)) end
      lines_in(s:sub(i, stop))
      i = stop + 1
    elseif comment then
      i = s:find("\n", i, true) or #s + 1
    else
      local c = s:sub(i, i)
      if c == '"' or c == "'" then
        local j = i + 1
        while s:sub(j, j) ~= c do
          assert(j <= #s, name .. ":" .. line .. ": unfinished string")
          j = j + (s:sub(j, j) == "\\" and 2 or 1)
        end
        add("string", s:sub(i + 1, j - 1))
        lines_in(s:sub(i, j))
        i = j + 1
      elseif c:match("[%a_]") then
        local w = s:match("^[%w_]+", i)
        add(KEYWORDS[w] and "key" or "name", w)
        i = i + #w
      elseif s:match("^%.?%d", i) then
        local n = s:match("^0[xX][%x%.]+[pP]?[%+%-]?%d*", i) or s:match("^[%d%.]+[eE][%+%-]?%d+", i) or s:match("^[%d%.]+", i)
        add("number", n)
        i = i + #n
      else
        local op
        for _, o in ipairs({ "...", "..", "==", "~=", "<=", ">=", "//", "::", "<<", ">>" }) do
          if s:sub(i, i + #o - 1) == o then op = o break end
        end
        op = op or c
        assert(op:match("^[%+%-%*/%%%^#&~|<>=%(%){}%[%];:,%.]+$"), name .. ":" .. line .. ": unexpected " .. op)
        add("op", op)
        i = i + #op
      end
    end
  end
  add("eof", "<eof>")
  return toks
end

local BINARY = {}
for w in ("+ - * / // % ^ & | ~ << >> .. == ~= < <= > >= and or"):gmatch("%S+") do BINARY[w] = true end

local function scan(text, name)
  name = name or "?"
  local toks, p = lex(text, name), 1
  local out = { globals = {}, fields = {}, dynamic = {}, calls = {}, tables = {} }
  local scope = nil
  local block, expr  -- forward

  local function tok() return toks[p] end
  local function is(v) local t = toks[p] return (t.t == "op" or t.t == "key") and t.v == v end
  local function take(v) if is(v) then p = p + 1 return true end end
  local function expect(v)
    if not take(v) then error(("%s:%d: expected '%s' near '%s'"):format(name, tok().line, v, tok().v), 0) end
  end
  local function ident()
    local t = tok()
    if t.t ~= "name" then error(("%s:%d: expected a name near '%s'"):format(name, t.line, t.v), 0) end
    p = p + 1
    return t.v, t.line
  end
  local function push() scope = { up = scope, names = {} } end
  local function pop() scope = scope.up end
  local function declare(n) scope.names[n] = true end
  local function is_local(n)
    local s = scope
    while s do if s.names[n] then return true end s = s.up end
    return false
  end
  local function use(e, mode)
    if e.kind == "name" and e.global and not e.seen then
      e.seen = true
      out.globals[#out.globals + 1] = { name = e.name, line = e.line, mode = mode }
    end
    return e
  end
  local function path_of(e)
    if e.kind == "name" then return e.name end
    if e.kind == "field" and e.base.kind == "name" then return e.base.name .. "." .. e.key end
  end

  local function exprlist()
    local list, open = {}, false
    repeat
      list[#list + 1] = expr()
      local last = list[#list]
      open = last.call or last.vararg or false
    until not take(",")
    return list, open
  end

  local function body(is_method)
    push()
    if is_method then declare("self") end
    expect("(")
    if not is(")") then
      repeat
        if take("...") then break end
        declare((ident()))
      until not take(",")
    end
    expect(")")
    block()
    expect("end")
    pop()
    return { kind = "function" }
  end

  local function table_literal()
    local t = { kind = "table", pairs = {} }
    expect("{")
    while not is("}") do
      if take("[") then
        expr() expect("]") expect("=") expr()
      elseif tok().t == "name" and toks[p + 1].t == "op" and toks[p + 1].v == "=" then
        local k, line = ident()
        expect("=")
        local v = expr()
        v.key_line = line
        t.pairs[k] = v
      else
        expr()
      end
      if not (take(",") or take(";")) then break end
    end
    expect("}")
    return t
  end

  local function record_call(f, args, open, line)
    local path = path_of(f)
    if path then out.calls[#out.calls + 1] = { path = path, global = f.global, args = args, open = open, line = line } end
    if (path == "pcall" or path == "xpcall") and args[1] then
      record_call(args[1], { table.unpack(args, path == "pcall" and 2 or 3) }, open, line)
    end
  end

  local function suffixed(target)
    local e
    if take("(") then
      local inner = expr()
      expect(")")
      e = { kind = "other", inner = inner }
    else
      local n, line = ident()
      e = { kind = "name", name = n, line = line, global = not is_local(n) }
    end
    while true do
      local line = tok().line
      if take(".") then
        local k = ident()
        use(e, "read")
        if e.kind == "name" then out.fields[#out.fields + 1] = { base = e.name, global = e.global, key = k, line = line } end
        e = { kind = "field", base = e, key = k, line = line }
      elseif take("[") then
        local k = expr()
        expect("]")
        use(e, "read")
        if k.kind == "string" and e.kind == "name" then
          out.fields[#out.fields + 1] = { base = e.name, global = e.global, key = k.value, line = line }
          e = { kind = "field", base = e, key = k.value, line = line }
        else
          if e.kind == "name" then out.dynamic[#out.dynamic + 1] = { base = e.name, global = e.global, line = line } end
          e = { kind = "other", indexed = true }
        end
      elseif is("(") or is("{") or is(":") or tok().t == "string" then
        local method = take(":") and (ident())
        local args, open = {}, false
        if tok().t == "string" then
          args = { { kind = "string", value = tok().v } }
          p = p + 1
        elseif is("{") then
          args = { table_literal() }
        else
          expect("(")
          if not is(")") then args, open = exprlist() end
          expect(")")
        end
        use(e, "read")
        if not method then record_call(e, args, open, line) end
        e = { kind = "other", call = true }
      else
        if not target then use(e, "read") end
        return e
      end
    end
  end

  local function simple()
    local t = tok()
    if t.t == "number" or t.t == "string" then p = p + 1 return { kind = t.t, value = t.v } end
    if take("nil") then return { kind = "nil" } end
    if take("true") or take("false") then return { kind = "boolean" } end
    if take("...") then return { kind = "other", vararg = true } end
    if take("function") then return body(false) end
    if is("{") then return table_literal() end
    return suffixed(false)
  end

  -- precedence does not matter here: only what is read, and whether the whole expression is one plain value
  function expr()
    local unary = false
    while is("-") or is("not") or is("#") or is("~") do
      if is("not") then unary = "boolean" elseif not unary then unary = "number" end
      p = p + 1
    end
    local e = simple()
    if unary then e = { kind = (unary == "boolean" or e.kind == "number") and unary or "other" } end
    if (tok().t == "op" or tok().t == "key") and BINARY[tok().v] then
      p = p + 1
      expr()
      e = { kind = "other" }
    end
    return e
  end

  local function statement()
    if take(";") then return end
    if take("if") then
      expr() expect("then") push() block() pop()
      while take("elseif") do expr() expect("then") push() block() pop() end
      if take("else") then push() block() pop() end
      expect("end")
    elseif take("while") then
      expr() expect("do") push() block() pop() expect("end")
    elseif take("do") then
      push() block() pop() expect("end")
    elseif take("for") then
      local names = { (ident()) }
      while take(",") do names[#names + 1] = (ident()) end
      if not take("=") then expect("in") end
      exprlist()
      expect("do") push()
      for _, n in ipairs(names) do declare(n) end
      block() pop() expect("end")
    elseif take("repeat") then
      push() block() expect("until") expr() pop()
    elseif take("function") then
      local n, line = ident()
      local e = { kind = "name", name = n, line = line, global = not is_local(n) }
      local simple_name, method = true, false
      while is(".") or is(":") do
        method = is(":")
        p = p + 1
        ident()
        simple_name = false
      end
      use(e, simple_name and "write" or "read")
      body(method)
    elseif take("local") then
      if take("function") then
        declare((ident()))
        body(false)
      else
        local names = {}
        repeat
          names[#names + 1] = (ident())
          if take("<") then ident() expect(">") end
        until not take(",")
        local values = take("=") and exprlist() or {}
        for i, n in ipairs(names) do
          declare(n)
          if values[i] and values[i].kind == "table" then out.tables[n] = values[i].pairs end
        end
      end
    elseif take("goto") then ident()
    elseif take("::") then ident() expect("::")
    elseif take("break") then return
    else
      local targets = { suffixed(true) }
      while take(",") do targets[#targets + 1] = suffixed(true) end
      if take("=") then
        exprlist()
        for _, e in ipairs(targets) do use(e, "write") end
      end
    end
  end

  function block()
    while true do
      if take("return") then
        if not (is("end") or is("else") or is("elseif") or is("until") or is(";") or tok().t == "eof") then exprlist() end
        take(";")
        return
      end
      if is("end") or is("else") or is("elseif") or is("until") or tok().t == "eof" then return end
      statement()
    end
  end

  push()
  block()
  if tok().t ~= "eof" then error(("%s:%d: unexpected '%s'"):format(name, tok().line, tok().v), 0) end
  return out
end

return { scan = scan }
