#include "engine/esp_scan.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace kt {
namespace {
std::string num(double v) {
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed, 3);
    return r.ec == std::errc() ? std::string(buf, r.ptr) : std::string("0");
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    for (std::size_t from = 0;;) {
        const auto at = s.find(sep, from);
        out.push_back(s.substr(from, at == std::string::npos ? at : at - from));
        if (at == std::string::npos) return out;
        from = at + 1;
    }
}
bool read(const std::string& s, double& v) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return !s.empty() && r.ec == std::errc() && r.ptr == s.data() + s.size() && std::isfinite(v);
}
constexpr int kEspMaxErrors = 30;
}  // namespace

std::string build_esp_setup_chunk() {
    return R"lua(
KT2ESP = { list = {}, searched = {}, at = nil, from = 1 }
local E = KT2ESP
local function yes(v) return v ~= nil and v ~= false and v ~= 0 end
local function ask(f, ...) local ok, v = pcall(f, ...) if ok then return v end return nil end
local function num(v) return (string.gsub(string.format('%.2f', v), ',', '.')) end
local STASH = { Stash = true, CartStash = true, DestroStash = true, Nest = true, ShootableStash = true }
local PREDATORS = { 'wolf', 'wilddog', 'wild_dog', 'boar' }

local function class_of(e) return tostring(e.class or ask(function() return e:GetClass() end) or '') end
local function name_of(e) return tostring(ask(function() return e:GetName() end) or '') end

-- the letter of an entity, or nil: nothing we show
local function kind_of(e)
  if e.soul and e.actor then
    local dead = ask(function() return e.actor:IsDead() end)
    if dead == nil then dead = (tonumber(ask(function() return e.soul:GetState('health') end)) or 1) <= 0 end
    if yes(dead) then return 'b' end
    if e.human then return 'p' end
    if e.horse then return 'h' end
    local what = string.lower(class_of(e) .. ' ' .. name_of(e))
    for _, w in ipairs(PREDATORS) do if string.find(what, w, 1, true) then return 'w' end end
    return 'a'
  end
  local c = class_of(e)
  if c == 'StashCorpse' then return 'b' end
  if STASH[c] then return 'c' end
  if c == 'AnimDoor' then return 'd' end
  if c == 'PickableArea' then return 'g' end
  if e.item and e.item.GetId then return 'i' end
  return nil
end

local function item_class(id)
  local it = ask(ItemManager.GetItem, id)
  return type(it) == 'table' and it.class and tostring(it.class) or nil
end

local function describe(p, e, k)
  local flags, name = '', name_of(e)
  if yes(ask(function() return e:IsHidden() end)) then flags = flags .. 'x' end
  if e.soul and k ~= 'b' then
    if k ~= 'h' and yes(ask(function() return e.soul:IsInCombatDanger() end)) then flags = flags .. 'f' end
  elseif e.soul then
    local legal = ask(function() return e.soul:IsLegalToLoot() end)
    if legal ~= nil and not yes(legal) then flags = flags .. 's' end
  elseif k == 'i' then
    name = item_class(ask(function() return e.item:GetId() end)) or name
    if yes(ask(function() return e.item:CanSteal(p.id) end)) then flags = flags .. 's' end
    local use = ask(function() return e.item:CanUse(p.id) end)
    if use ~= nil and not yes(use) then flags = flags .. 'u' end
  elseif k == 'g' then
    if e.GuidItemPicked and e.GuidItemPicked ~= '' then name = tostring(e.GuidItemPicked) end
  elseif e.UsesStealUiPrompt then
    if yes(ask(function() return e:UsesStealUiPrompt() end)) then flags = flags .. 's' end
    local filled = ask(function() return e:HasPlayerVisibleItems() end)
    if filled ~= nil and not yes(filled) then flags = flags .. 'e' end
    if yes(e.bOpened) then E.searched[tostring(e.id)] = true end
    if E.searched[tostring(e.id)] then flags = flags .. 'o' end
  end
  return flags, string.sub((string.gsub(name, '[;~|%c]', ' ')), 1, 60)
end

local function scan(p, pos, actors, loot, want, herbs)
  local list = {}
  for _, e in pairs(System.GetEntitiesInSphere(pos, math.max(actors, loot, herbs)) or {}) do
    if type(e) == 'table' and e ~= p and e.id ~= nil then
      local k = kind_of(e)
      if (k == 'c' or k == 'd') and yes(e.bLocked) and string.find(want, 'l', 1, true) then k = 'l' end
      if k and string.find(want, k, 1, true) and tostring(e.id) ~= tostring(p.id) then
        local w = ask(function() return e:GetWorldPos() end)
        if w then
          local d = math.sqrt((w.x - pos.x) ^ 2 + (w.y - pos.y) ^ 2 + (w.z - pos.z) ^ 2)
          if d <= (string.find('pwah', k, 1, true) and actors or k == 'g' and herbs or loot) then list[#list + 1] = { e = e, k = k, d = d } end
        end
      end
    end
  end
  table.sort(list, function(a, b) return a.d < b.d end)
  for i = #list, 161, -1 do list[i] = nil end
  for _, r in ipairs(list) do r.flags, r.name = describe(p, r.e, r.k) end
  return list
end

local function behind_wall(p, cam, w, e)
  local v = { x = w.x - cam.x, y = w.y - cam.y, z = w.z + 1.4 - cam.z }
  local hits = {}
  local n = ask(Physics.RayWorldIntersection, cam, v, 1, (ent_terrain or 0) + (ent_static or 0), p.id, e.id, hits)
  return tonumber(n) ~= nil and n > 0
end

function E.frame(now, actors, loot, want, walls, size, herbs)
  local function out(s) System.SetCVar('kt_out', s) end
  local p = player
  if type(p) ~= 'table' or p.id == nil or p.soul == nil then E.at, E.list, E.from = nil, {}, 1 return out('no_player') end
  local cam, dir = System.GetViewCameraPos(), System.GetViewCameraDir()
  local fov = tonumber(ask(System.GetViewCameraFov)) or 0
  if E.from == 1 and (E.at == nil or now - E.at >= 1 or now < E.at or E.want ~= want) then
    E.at, E.want = now, want
    E.list = scan(p, p:GetWorldPos(), actors, loot, want, herbs)
  end
  local rows, used, i = {}, 0, E.from
  while E.list[i] and used < size do
    local r = E.list[i]
    local w = ask(function() return r.e:GetWorldPos() end)  -- nil: gone since the scan
    if w then
      local flags = r.flags
      if walls and string.find('pwah', r.k, 1, true) and behind_wall(p, cam, w, r.e) then flags = flags .. 'n' end
      local row = r.k .. ';' .. num(w.x) .. ';' .. num(w.y) .. ';' .. num(w.z) .. ';' .. flags .. ';' .. r.name
      rows[#rows + 1], used = row, used + #row + 1
    end
    i = i + 1
  end
  local last = E.list[i] == nil
  out('esp|' .. num(cam.x) .. ';' .. num(cam.y) .. ';' .. num(cam.z) .. ';' .. (string.gsub(string.format('%.5f;%.5f;%.5f;%.5f', dir.x, dir.y, dir.z, fov), ',', '.'))
    .. '|' .. (E.from == 1 and '1' or '0') .. (last and '1' or '0') .. '|' .. table.concat(rows, '~') .. '|.')
  E.from = last and 1 or i
end
System.SetCVar('kt_out', 'ready')
)lua";
}

std::string build_esp_frame_chunk(const EspRequest& r, double now, int part_bytes) {
    std::string kinds;
    for (char c : r.kinds)
        if (c >= 'a' && c <= 'z') kinds += c;
    return "if KT2ESP == nil or KT2ESP.frame == nil then System.SetCVar('kt_out', 'no_setup') return end\n"
           "KT2ESP.frame(" + num(now) + ", " + num(r.actor_range) + ", " + num(r.loot_range) + ", '" + kinds + "', " +
           (r.walls ? "true" : "false") + ", " + std::to_string(part_bytes) + ", " + num(r.herb_range) + ")\n";
}

bool parse_esp_part(const std::string& reply, EspPart& out) {
    out = EspPart{};
    const auto f = split(reply, '|');
    if (f.size() != 5 || f[0] != "esp" || f[4] != "." || f[2].size() != 2) return false;
    const auto cam = split(f[1], ';');
    double* const into[] = {&out.camera.pos.x, &out.camera.pos.y, &out.camera.pos.z, &out.camera.dir.x,
                            &out.camera.dir.y, &out.camera.dir.z, &out.camera.fov};
    if (cam.size() != 7) return false;
    for (std::size_t i = 0; i < 7; ++i)
        if (!read(cam[i], *into[i])) return false;
    out.first = f[2][0] == '1';
    out.last = f[2][1] == '1';
    if (f[3].empty()) return true;
    for (const std::string& row : split(f[3], '~')) {
        const auto c = split(row, ';');
        EspEntity e;
        if (c.size() != 6 || c[0].size() != 1 || !read(c[1], e.pos.x) || !read(c[2], e.pos.y) || !read(c[3], e.pos.z)) return false;
        e.kind = c[0][0];
        e.flags = c[4];
        e.name = c[5];
        out.entities.push_back(std::move(e));
    }
    return true;
}

EspScanner::EspScanner(IScriptChannel& channel, std::function<bool()> scripts_allowed,
                       std::function<void(const std::string&)> log)
    : channel_(channel), scripts_allowed_(std::move(scripts_allowed)), log_(std::move(log)) {}

void EspScanner::set_unavailable(std::string reason) {
    std::lock_guard<std::mutex> lock(mutex_);
    reason_ = std::move(reason);
}
void EspScanner::set_runtime_ready(std::function<bool()> ready) { runtime_ready_ = std::move(ready); }
void EspScanner::set_runtime_failed(std::function<bool()> failed) { runtime_failed_ = std::move(failed); }
std::string EspScanner::unavailable_reason() const {
    const FeatureAvailability g = game_runtime_availability(runtime_ready_, scripts_allowed_, runtime_failed_);
    std::lock_guard<std::mutex> lock(mutex_);
    return g.available ? reason_ : g.reason;  // the gate's reason wins over this scanner's own
}
void EspScanner::set_request(const EspRequest& r) {
    std::lock_guard<std::mutex> lock(mutex_);
    request_ = r;
    if (!r.any()) frame_ = EspFrame{};
}
EspFrame EspScanner::frame() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return frame_;
}

void EspScanner::on_main_tick(double now) {
    EspRequest request;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!reason_.empty() || !request_.any()) {
            collecting_ = false;
            return;
        }
        request = request_;
    }
    if (now < paused_until_) return;
    const auto drop = [this] {
        std::lock_guard<std::mutex> lock(mutex_);
        frame_ = EspFrame{};
    };
    if (!scripts_allowed_()) {
        drop();
        return set_unavailable("to sesja KCD:MP – skrypty klienta nie działają, a pozycji innych graczy nie pokazujemy");
    }
    std::string reply;
    if (channel_.ensure_out_cvar()) {
        const auto run = [&](const std::string& chunk) {
            channel_.write_out("");
            channel_.exec_lua(chunk, "@KCD2Trainer-V2/esp");
            return channel_.read_out();
        };
        const std::string chunk = build_esp_frame_chunk(request, now, part_bytes_);
        reply = run(chunk);
        if (reply == "no_setup" && run(build_esp_setup_chunk()) == "ready") reply = run(chunk);
    }
    if (reply == "no_player") {  // a menu or a load
        collecting_ = false;
        errors_ = 0;
        paused_until_ = now + 0.25;
        return drop();
    }
    EspPart part;
    if (!parse_esp_part(reply, part)) {
        collecting_ = false;
        if (reply.compare(0, 4, "esp|") == 0 && part_bytes_ > 200) part_bytes_ /= 2;  // cut short: ask for less
        if (++errors_ < kEspMaxErrors) return;
        errors_ = 0;
        paused_until_ = now + 5;
        drop();
        if (log_) log_("esp: the game does not answer the scan (last reply: \"" + reply.substr(0, 40) + "\") - next try in 5 s");
        return;
    }
    errors_ = 0;
    if (part.first) {
        building_.clear();
        collecting_ = true;
    }
    std::shared_ptr<const std::vector<EspEntity>> done;
    if (collecting_) {
        building_.insert(building_.end(), part.entities.begin(), part.entities.end());
        if (part.last) {
            done = std::make_shared<const std::vector<EspEntity>>(std::move(building_));
            building_.clear();
            collecting_ = false;
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (!request_.any()) return;  // switched off while the script ran
    frame_.valid = true;
    frame_.camera = part.camera;
    if (done) frame_.entities = std::move(done);
}

}  // namespace kt
