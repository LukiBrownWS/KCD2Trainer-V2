#include "config/settings.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

#include "core/paths.hpp"
#include "core/json.hpp"

namespace kt {
namespace {
using net::JsonValue;
constexpr std::size_t kMaxFileBytes = 8 * 1024 * 1024;

std::string number(double v) {
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof(buf), v);
    return r.ec == std::errc() ? std::string(buf, r.ptr) : std::string("0");
}
std::string text_of(const JsonValue& o, const char* key) {
    const JsonValue* v = o.get(key);
    return v ? v->as_string() : std::string();
}
std::optional<int> int_of(const JsonValue& o, const char* key) {
    const JsonValue* v = o.get(key);
    if (!v || !v->is_number() || std::fabs(v->number) > 1e9) return std::nullopt;
    return static_cast<int>(v->number);
}

// Copies a file that cannot be understood aside before anything overwrites it.
std::string keep_broken(const FileAccess& files, const std::wstring& path, const std::string& text,
                        const std::string& what, const std::string& why) {
    const bool kept = files.write(path + L".bad", text);
    return what + " not readable (" + why + ")" + (kept ? " - kept as .bad, starting with defaults" : " - starting with defaults");
}
}  // namespace

FileAccess real_files() {
    return {[](const std::wstring& p, std::string& out) { return paths::read_file(p, out); },
            [](const std::wstring& p, const std::string& data) { return paths::write_file_atomic(p, data); }};
}

MpConfig Settings::mp_config() const {
    MpConfig c;
    c.companion_host = companion_host;
    c.companion_port = companion_port;
    return c;
}

std::string settings_to_json(const Settings& s) {
    std::string o = "{\n  \"version\": 1,\n  \"companion\": {\"host\": " + net::json_quote(s.companion_host) +
                    ", \"port\": " + std::to_string(s.companion_port) + "},\n  \"presets\": [";
    for (std::size_t i = 0; i < s.presets.size(); ++i) {
        const ItemPreset& p = s.presets[i];
        o += std::string(i ? "," : "") + "\n    {\"name\": " + net::json_quote(p.name) + ", \"items\": [";
        for (std::size_t j = 0; j < p.items.size(); ++j) {
            const PresetItem& it = p.items[j];
            o += std::string(j ? "," : "") + "\n      {\"id\": " + net::json_quote(it.id) + ", \"name\": " +
                 net::json_quote(it.name) + ", \"amount\": " + std::to_string(it.amount);
            if (it.quality) o += ", \"quality\": " + std::to_string(*it.quality);
            if (it.health) o += ", \"health\": " + std::to_string(*it.health);
            o += "}";
        }
        o += "]}";
    }
    o += "],\n  \"places\": [";
    for (std::size_t i = 0; i < s.places.size(); ++i) {
        const SavedPlace& p = s.places[i];
        o += std::string(i ? "," : "") + "\n    {\"name\": " + net::json_quote(p.name) + ", \"x\": " + number(p.x) +
             ", \"y\": " + number(p.y) + ", \"z\": " + number(p.z) + "}";
    }
    o += "],\n  \"profile\": " + std::to_string(s.profile) + ",\n  \"profiles\": [";
    for (std::size_t i = 0; i < s.profiles.size(); ++i) {
        const OptionProfile& p = s.profiles[i];
        o += std::string(i ? "," : "") + "\n    {\"values\": {";
        const char* sep = "";
        for (const auto& [id, v] : p.values) o += sep + net::json_quote(id) + ": " + number(v), sep = ", ";
        o += "}, \"keys\": {";
        sep = "";
        for (const auto& [id, k] : p.keys) o += sep + net::json_quote(id) + ": " + std::to_string(k), sep = ", ";
        o += "}, \"favourites\": [";
        sep = "";
        for (const auto& id : p.favourites) o += sep + net::json_quote(id), sep = ", ";
        o += "]}";
    }
    return o + "]\n}\n";
}

bool settings_from_json(std::string_view text, Settings& out, std::string& why) {
    JsonValue root;
    if (!net::parse_json(text, root, why, kMaxFileBytes)) return false;
    if (!root.is_object()) {
        why = "not a JSON object";
        return false;
    }
    out = Settings{};
    if (const JsonValue* c = root.get("companion")) {
        if (const std::string host = text_of(*c, "host"); valid_companion_host(host)) out.companion_host = host;
        if (const auto port = int_of(*c, "port"); port && *port >= 0 && *port <= 65535)
            out.companion_port = static_cast<std::uint16_t>(*port);
    }
    if (const JsonValue* list = root.get("presets"); list && list->is_array())
        for (const JsonValue& e : list->items) {
            ItemPreset p;
            p.name = text_of(e, "name");
            const JsonValue* items = e.get("items");
            if (p.name.empty() || !items || !items->is_array()) continue;
            for (const JsonValue& i : items->items) {
                PresetItem it;
                it.id = text_of(i, "id");
                it.name = text_of(i, "name");
                it.amount = std::max(1, int_of(i, "amount").value_or(1));
                it.quality = int_of(i, "quality");
                it.health = int_of(i, "health");
                if (!it.id.empty()) p.items.push_back(std::move(it));
            }
            out.presets.push_back(std::move(p));
        }
    if (const JsonValue* list = root.get("places"); list && list->is_array())
        for (const JsonValue& e : list->items) {
            SavedPlace p;
            p.name = text_of(e, "name");
            const JsonValue *x = e.get("x"), *y = e.get("y"), *z = e.get("z");
            if (p.name.empty() || !x || !y || !z || !x->is_number() || !y->is_number() || !z->is_number()) continue;
            p.x = x->number;
            p.y = y->number;
            p.z = z->number;
            out.places.push_back(std::move(p));
        }
    if (const auto p = int_of(root, "profile"); p && *p >= 0 && *p < kOptionProfiles) out.profile = *p;
    if (const JsonValue* list = root.get("profiles"); list && list->is_array())
        for (std::size_t i = 0; i < out.profiles.size() && i < list->items.size(); ++i) {
            OptionProfile p;
            // through LiveOptions, so that a hand-edited value ends up in its range
            LiveOptions checked;
            if (const JsonValue* v = list->items[i].get("values"); v && v->is_object())
                for (const auto& [id, value] : v->members)
                    if (value.is_number()) checked.set(id, value.number);
            p.values = checked.profile().values;
            if (const JsonValue* v = list->items[i].get("keys"); v && v->is_object())
                for (const auto& [id, value] : v->members)
                    if (value.is_number() && value.number >= 1 && value.number < 255) p.keys[id] = static_cast<int>(value.number);
            if (const JsonValue* v = list->items[i].get("favourites"); v && v->is_array())
                for (const JsonValue& id : v->items)
                    if (!id.as_string().empty()) p.favourites.insert(id.as_string());
            out.profiles[i] = std::move(p);
        }
    return true;
}

std::string SettingsStore::load(const std::wstring& legacy_mp_ini) {
    std::string text, why, line;
    Settings s;
    bool write_back = false;
    if (files_.read(path_, text)) {
        if (settings_from_json(text, s, why)) line = "settings: loaded";
        else {
            s = Settings{};
            line = keep_broken(files_, path_, text, "settings: settings.json", why);
        }
    } else {
        write_back = true;
        line = "settings: no settings.json yet - defaults";
        if (!legacy_mp_ini.empty() && files_.read(legacy_mp_ini, text)) {
            const MpConfig old = parse_mp_config(text);
            if (old.companion_port) s.companion_port = old.companion_port;
            s.companion_host = old.companion_host;
            line = "settings: no settings.json yet - companion address taken over from mp.ini";
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    value_ = std::move(s);
    dirty_ = write_back;
    return line;
}

Settings SettingsStore::get() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return value_;
}

void SettingsStore::update(const std::function<void(Settings&)>& change) {
    std::lock_guard<std::mutex> lock(mutex_);
    const Settings before = value_;
    change(value_);
    if (!(value_ == before)) dirty_ = true;
}

bool SettingsStore::flush(std::string& error) {
    error.clear();
    std::string text;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!dirty_) return false;
        text = settings_to_json(value_);
        dirty_ = false;
    }
    if (files_.write(path_, text)) return true;
    // INDEP-3: a failed write must not drop the change. dirty_ was cleared above; set it again so the next
    // flush retries the same value and the first successful write saves it (a transient disk/path error no
    // longer loses the configuration for the rest of the session).
    {
        std::lock_guard<std::mutex> lock(mutex_);
        dirty_ = true;
    }
    error = "settings: cannot write settings.json - changes are kept and retried";
    return false;
}

std::string history_to_json(const std::vector<HistoryEntry>& entries) {
    static const char* k[] = {"ok", "unsure", "failed"};
    std::string o = "{\n  \"version\": 1,\n  \"entries\": [";
    for (std::size_t i = 0; i < entries.size(); ++i)
        o += std::string(i ? "," : "") + "\n    {\"time\": " + net::json_quote(entries[i].time) + ", \"result\": \"" +
             k[static_cast<int>(entries[i].result)] + "\", \"text\": " + net::json_quote(entries[i].text) + "}";
    return o + "]\n}\n";
}

bool history_from_json(std::string_view text, std::vector<HistoryEntry>& out, std::string& why) {
    JsonValue root;
    if (!net::parse_json(text, root, why, kMaxFileBytes)) return false;
    const JsonValue* list = root.get("entries");
    if (!list || !list->is_array()) {
        why = "no entries";
        return false;
    }
    out.clear();
    for (const JsonValue& e : list->items) {
        HistoryEntry h;
        h.time = text_of(e, "time");
        h.text = text_of(e, "text");
        const std::string r = text_of(e, "result");
        h.result = r == "ok" ? HistoryResult::Ok : r == "failed" ? HistoryResult::Failed : HistoryResult::Unsure;
        if (!h.text.empty() && out.size() < kHistoryMax) out.push_back(std::move(h));
    }
    return true;
}

std::string OperationHistory::load() {
    std::string text, why;
    if (!files_.read(path_, text)) return {};
    std::vector<HistoryEntry> e;
    if (!history_from_json(text, e, why)) return keep_broken(files_, path_, text, "history: history.json", why);
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.insert(entries_.end(), e.begin(), e.end());  // anything added before the load stays on top
    if (entries_.size() > kHistoryMax) entries_.resize(kHistoryMax);
    return {};
}

void OperationHistory::add(HistoryResult result, std::string text) {
    HistoryEntry e{clock_ ? clock_() : std::string(), result, std::move(text)};
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.insert(entries_.begin(), std::move(e));
    ++added_;
    if (entries_.size() > kHistoryMax) entries_.resize(kHistoryMax);
    dirty_ = true;
}

std::vector<HistoryEntry> OperationHistory::entries() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_;
}

std::optional<HistoryEntry> OperationHistory::added_since(std::uint64_t& seen) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (seen == added_) return std::nullopt;
    seen = added_;
    return entries_.empty() ? std::nullopt : std::optional<HistoryEntry>(entries_.front());
}

void OperationHistory::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.clear();
    dirty_ = true;
}

bool OperationHistory::flush(std::string& error) {
    error.clear();
    std::string text;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!dirty_) return false;
        text = history_to_json(entries_);
        dirty_ = false;
    }
    if (files_.write(path_, text)) return true;
    // INDEP-3: keep the change (dirty_ was cleared above) so the next flush retries it after a failed write.
    {
        std::lock_guard<std::mutex> lock(mutex_);
        dirty_ = true;
    }
    error = "history: cannot write history.json - changes are kept and retried";
    return false;
}

}  // namespace kt
