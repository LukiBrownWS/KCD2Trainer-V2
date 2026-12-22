#include "data/mp_item_grant.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>

#include "net/json.hpp"

namespace kt {
namespace {

using net::JsonValue;

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

const char* roman(int q) {
    static const char* k[] = {"?", "I", "II", "III", "IV"};
    return (q >= 1 && q <= 4) ? k[q] : "?";
}

std::string str_of(const JsonValue& v, const char* key) {
    const JsonValue* m = v.get(key);
    return m && m->is_string() ? m->text : std::string();
}

long long int_of(const JsonValue& v, const char* key, long long fallback) {
    const JsonValue* m = v.get(key);
    if (!m || !m->is_number() || !std::isfinite(m->number) || std::fabs(m->number) > 1e15) return fallback;
    return static_cast<long long>(m->number);
}

std::optional<int> opt_int(const JsonValue& v, const char* key) {
    const JsonValue* m = v.get(key);
    if (!m || !m->is_number() || m->number < -1e9 || m->number > 1e9) return std::nullopt;
    return static_cast<int>(m->number);
}

std::string num2(double v) {  // locale-independent, at most 2 decimals ("2.75", "0.55", "3")
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof(buf), std::round(v * 100.0) / 100.0, std::chars_format::fixed, 2);
    std::string s = r.ec == std::errc() ? std::string(buf, r.ptr) : std::string("?");
    while (s.size() > 1 && s.find('.') != std::string::npos && (s.back() == '0' || s.back() == '.')) {
        const bool dot = s.back() == '.';
        s.pop_back();
        if (dot) break;
    }
    return s;
}

// Backoff before attempt n+1 after attempt n failed without an answer (seconds).
double backoff(int attempts) {
    static const double k[] = {1, 2, 4, 8, 15, 30};
    return k[std::min(std::max(attempts, 1), 6) - 1];
}

}  // namespace

const char* to_string(GrantState s) {
    switch (s) {
        case GrantState::Idle: return "idle";
        case GrantState::Sending: return "sending";
        case GrantState::Retrying: return "retrying";
        case GrantState::Granted: return "granted";
        case GrantState::GrantedUnconfirmed: return "granted (unconfirmed)";
        case GrantState::Refused: return "refused";
        case GrantState::NotDelivered: return "not delivered";
        case GrantState::Unknown: return "unknown";
    }
    return "?";
}

bool is_class_guid(std::string_view s) {
    if (s.size() != 36) return false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? s[i] != '-' : !is_hex(s[i])) return false;
    }
    return true;
}

std::string validate_grant_request(const ItemGrantRequest& r, const GrantCapabilities& caps) {
    if (caps.known && !caps.enabled)
        return caps.message.empty() ? "this server does not allow item grants" : caps.message;
    if (!is_class_guid(r.item_id)) return "the item id is not a class GUID";
    const int max = (caps.known && caps.max_amount > 0) ? std::min(caps.max_amount, kGrantAbsoluteMaxAmount)
                                                         : kGrantAbsoluteMaxAmount;
    if (r.amount < 1 || r.amount > max)
        return "amount must be 1.." + std::to_string(max) + (caps.known ? " (this server's limit)" : "");
    if (r.quality) {
        if (caps.known && !caps.quality) return "this server does not allow choosing the quality";
        if (*r.quality < 1 || *r.quality > 4) return "quality must be I..IV";
    }
    if (r.health) {
        if (caps.known && !caps.health) return "this server does not allow choosing the condition";
        if (*r.health < 0 || *r.health > 100) return "condition must be 0..100";
    }
    return {};
}

std::string build_grant_body(const ItemGrantRequest& r) {
    // every value is validated (GUID, hex id, integers), so no escaping is needed beyond quoting
    std::string out = "{\"v\":1,\"request_id\":\"" + r.request_id + "\",\"item\":\"" + r.item_id +
                      "\",\"amount\":" + std::to_string(r.amount) + ",\"quality\":" +
                      (r.quality ? std::to_string(*r.quality) : std::string("null")) + ",\"health\":" +
                      (r.health ? std::to_string(*r.health) : std::string("null")) + "}";
    return out;
}

GrantResult interpret_grant_reply(const net::HttpResponse& resp, const ItemGrantRequest& r) {
    GrantResult g;
    g.request_id = r.request_id;
    g.item_id = r.item_id;
    g.item_name = r.item_name;
    g.amount = r.amount;
    g.quality = r.quality;
    g.health = r.health;
    g.local_unit_weight = r.unit_weight;
    if (!resp.transport_ok) {
        // WinHTTP error numbers in the transport error text: 12002 timeout (sent, no answer),
        // 12029/12007/12005 could not connect / resolve (nothing sent), 12030/12152 lost mid-way.
        g.state = GrantState::Unknown;
        const std::string& e = resp.error;
        if (e.find("(12002)") != std::string::npos) g.code = "timeout";
        else if (e.find("(12029)") != std::string::npos || e.find("(12007)") != std::string::npos ||
                 e.find("(12005)") != std::string::npos)
            g.code = "no_connection";
        else if (e.find("(12030)") != std::string::npos || e.find("(12152)") != std::string::npos)
            g.code = "connection_lost";
        else g.code = "no_reply";
        g.message = e;
        return g;
    }
    JsonValue v;
    std::string err;
    if (!net::parse_json(resp.body, v, err) || !v.is_object()) {
        g.state = GrantState::Unknown;
        g.code = "unreadable_reply";
        g.message = "HTTP " + std::to_string(resp.status) + " with a reply that is not JSON";
        return g;
    }
    if (const JsonValue* rp = v.get("replayed")) g.replayed = rp->as_bool();
    const std::string error = str_of(v, "error");  // kt_vitals-level errors (before the grant module)
    if (!error.empty()) {
        g.code = error;
        if (error == "not_found") {
            g.state = GrantState::Refused;
            g.code = "no_grant_module";
            g.message = "this server's companion has no kt_grant module (item grants not installed)";
        } else if (error == "internal") {
            g.state = GrantState::Unknown;
            g.message = "the companion reported an internal error before answering";
        } else {
            g.state = GrantState::Refused;
            g.message = error == "not_linked"     ? "not linked"
                        : error == "link_expired" ? "the link expired"
                                                  : error;
        }
        return g;
    }
    const std::string rid = str_of(v, "request_id");
    if (!rid.empty() && lower(rid) != lower(r.request_id)) {
        g.state = GrantState::Unknown;
        g.code = "foreign_reply";
        g.message = "the server answered a different request";
        return g;
    }
    g.code = str_of(v, "code");
    g.message = str_of(v, "message");
    const std::string status = str_of(v, "status");
    if (status == "unknown") {  // e.g. give_error: the server itself cannot say what happened
        g.state = GrantState::Unknown;
        if (g.code.empty()) g.code = "unknown";
        return g;
    }
    const JsonValue* ok = v.get("ok");
    const bool granted_like = (resp.status == 200 && ok && ok->as_bool()) || status == "unconfirmed";
    if (granted_like) {
        g.server_class = str_of(v, "class");
        g.server_name = str_of(v, "name");
        g.server_display = str_of(v, "display");
        g.category = str_of(v, "category");
        g.character = str_of(v, "character");
        if (const JsonValue* c = v.get("confirmed")) g.confirmed = c->as_bool();
        if (const JsonValue* w = v.get("weight"); w && w->is_number() && std::isfinite(w->number) && w->number >= 0)
            g.server_unit_weight = w->number;
        g.before = int_of(v, "before", -1);
        g.after = int_of(v, "after", -1);
        const long long amount = int_of(v, "amount", r.amount);
        if (amount != r.amount) {
            g.state = GrantState::Unknown;
            g.code = "amount_mismatch";
            g.message = "the server reports " + std::to_string(amount) + " instead of " + std::to_string(r.amount);
            return g;
        }
        g.quality = opt_int(v, "quality");
        g.health = opt_int(v, "health");
        g.matches_definition = !g.server_class.empty() && lower(g.server_class) == lower(r.item_id);
        if (g.before >= 0 && g.after >= 0 && g.after - g.before != r.amount) g.confirmed = false;  // exact, or not confirmed
        g.state = (g.confirmed && status != "unconfirmed") ? GrantState::Granted : GrantState::GrantedUnconfirmed;
        return g;
    }
    if (ok && !ok->as_bool()) {
        g.state = GrantState::Refused;
        if (g.code.empty()) g.code = "refused";
        return g;
    }
    g.state = GrantState::Unknown;
    g.code = "unexpected_reply";
    g.message = "HTTP " + std::to_string(resp.status) + " without a result";
    return g;
}

GrantCapabilities parse_capabilities(int http_status, const std::string& body, std::string& why) {
    GrantCapabilities c;
    why.clear();
    JsonValue v;
    std::string err;
    const bool json = net::parse_json(body, v, err) && v.is_object();
    if (http_status == 404) {
        why = "this server's companion does not offer item grants (kt_grant module not installed, or an older kt_vitals)";
        return c;
    }
    if (http_status == 403 && json && str_of(v, "error") == "not_linked") {
        why = "not linked yet: type the /kt_link command in the game chat";
        return c;
    }
    if (http_status != 200 || !json) {
        why = "unexpected capabilities reply (HTTP " + std::to_string(http_status) + ")";
        return c;
    }
    const JsonValue* g = v.get("grant");
    if (!g || !g->is_object()) {
        why = "the companion's capabilities do not describe item grants";
        return c;
    }
    c.known = true;
    c.enabled = g->get("enabled") && g->get("enabled")->as_bool();
    c.code = str_of(*g, "code");
    c.message = str_of(*g, "message");
    c.who = str_of(*g, "who");
    c.version = str_of(v, "version");
    c.admin = g->get("admin") && g->get("admin")->as_bool();
    c.quality = g->get("quality") && g->get("quality")->as_bool();
    c.health = g->get("health") && g->get("health")->as_bool();
    c.unverified = g->get("unverified") && g->get("unverified")->as_bool();
    c.max_amount = static_cast<int>(std::min<long long>(int_of(*g, "max_amount", 0), kGrantAbsoluteMaxAmount));
    c.per_minute = static_cast<int>(int_of(*g, "per_minute", 0));
    c.items_per_minute = static_cast<int>(int_of(*g, "items_per_minute", 0));
    if (const JsonValue* cats = g->get("categories"); cats && cats->is_array())
        for (const auto& e : cats->items)
            if (e.is_string()) c.categories.push_back(e.text);
    return c;
}

std::string describe_grant_result(const GrantResult& g) {
    const std::string what = std::to_string(g.amount) + "x " +
                             (!g.server_display.empty() ? g.server_display
                              : !g.item_name.empty()   ? g.item_name
                                                       : g.item_id);
    switch (g.state) {
        case GrantState::Idle: return {};
        case GrantState::Sending:
            if (g.local) return "Adding " + what + "... (waits while the game is paused or loading)";
            return "Sending the request for " + what + " to the server...";
        case GrantState::Retrying: {
            if (g.code == "quota")
                return "Waiting for the server's per-minute limit - the same request for " + what + " will be sent again";
            std::string s = "No answer yet (attempt " + std::to_string(g.attempts) + " of " +
                            std::to_string(kGrantMaxAttempts) + ") - re-sending the SAME request; the server gives at most once per request";
            if (g.code == "not_linked") s += ". Re-link with /kt_link so the server can answer";
            else if (!g.message.empty()) s += " (" + g.message + ")";
            return s;
        }
        case GrantState::Granted:
        case GrantState::GrantedUnconfirmed: {
            std::string s;
            if (g.state == GrantState::Granted) {
                s = "Added " + what + (g.character.empty() ? std::string() : " to " + g.character) +
                    (g.local ? " - confirmed by the game's inventory" : " - confirmed by the server's inventory records");
                if (g.before >= 0 && g.after >= 0) s += " (" + std::to_string(g.before) + " -> " + std::to_string(g.after) + ")";
                const std::optional<double> w = g.server_unit_weight ? g.server_unit_weight : g.local_unit_weight;
                if (w) s += "; calculated weight +" + std::to_string(g.amount) + " x " + num2(*w) + " = " + num2(*w * g.amount);
            } else {
                if (g.local) return "NOT confirmed: " + what + " - " + g.message + "; check your inventory";
                s = "NOT confirmed: the server ordered " + what +
                    (g.character.empty() ? std::string() : " for " + g.character) +
                    " but its inventory records do not show it - check your inventory";
            }
            if (g.replayed) s += ". (Answer to a repeated request: given once.)";
            if (!g.matches_definition)
                s += ". WARNING: the server gave class " + (g.server_class.empty() ? std::string("(unknown)") : g.server_class) +
                     ", different from the selected definition " + g.item_id;
            if (g.character_mismatch) s += ". WARNING: the server named a different character than this session's";
            return s;
        }
        case GrantState::Refused:
            if (g.code == "not_linked") return "Refused: not linked - type the /kt_link command shown in the Multiplayer panel in the game chat";
            if (g.code == "link_expired") return "Refused: the link expired - type the /kt_link command shown in the Multiplayer panel again";
            return "Refused: " + (g.message.empty() ? g.code : g.message) + (g.code.empty() ? "" : " [" + g.code + "]");
        case GrantState::NotDelivered:
            if (g.local) return "Not added: " + g.message;
            return "Not delivered: the companion could not be reached (" + (g.message.empty() ? g.code : g.message) +
                   ") - nothing was added";
        case GrantState::Unknown: {
            if (g.local) return "No reliable result (" + g.message + ") - check your inventory before trying again";
            const std::string why = g.code == "timeout"           ? "the request timed out"
                                    : g.code == "connection_lost" ? "the connection was lost"
                                                                  : (g.message.empty() ? g.code : g.message);
            return "No reliable answer from the server (" + why +
                   ") - the item may or may not have been added; check your inventory before trying again";
        }
    }
    return {};
}

std::string grant_confirmation_text(const ItemGrantRequest& r, const std::string& character, bool local) {
    std::string s = "Add " + std::to_string(r.amount) + "x " + (r.item_name.empty() ? r.item_id : r.item_name) +
                    " (ID " + r.item_id + ") to " + (character.empty() ? std::string("your character") : character) +
                    (local ? "?" : " on this server?") + "\nQuality: " + (r.quality ? roman(*r.quality) : "the item's own") +
                    ".  Condition: " + (r.health ? std::to_string(*r.health) + "%" : std::string("new (100%)")) + ".";
    return s;
}

std::string grant_parameters_text(const ItemGrantRequest& r) {
    return "{\"item\":\"" + r.item_id + "\",\"amount\":" + std::to_string(r.amount) +
           ",\"quality\":" + (r.quality ? std::to_string(*r.quality) : std::string("null")) +
           ",\"health\":" + (r.health ? std::to_string(*r.health) : std::string("null")) +
           ",\"note\":\"KCD2Trainer-V2 grant parameters (class, amount, quality, condition) - not a copy of an "
           "inventory item: the server recreates only these\"}";
}

std::string describe_batch(const GrantBatchReport& b) {
    if (b.total == 0) return {};
    return "Batch: " + std::to_string(b.granted) + " granted, " + std::to_string(b.unconfirmed) + " not confirmed, " +
           std::to_string(b.refused) + " refused, " + std::to_string(b.not_delivered) + " not delivered, " + std::to_string(b.not_sent) + " not sent, " +
           std::to_string(b.unknown) + " unknown (" + std::to_string(b.done) + " of " + std::to_string(b.total) + " done)";
}

net::HttpResponse ServerGrantAdapter::send_grant(const ItemGrantRequest& r) {
    return http_.post(host_, port_, "/kt/v1/grant", {{"X-KT-Link", code_}}, build_grant_body(r), timeout_ms_);
}

net::HttpResponse ServerGrantAdapter::fetch_capabilities() {
    return http_.get(host_, port_, "/kt/v1/capabilities", {{"X-KT-Link", code_}}, timeout_ms_);
}

MultiplayerItemGrantService::MultiplayerItemGrantService(net::IHttpClient& http, SessionInfo session, MpConfig config,
                                                         std::string link_code, IdGen ids, LogFn log, Clock clock)
    : session_(std::move(session)),
      code_(std::move(link_code)),
      host_(!config.companion_host.empty() ? config.companion_host
            : session_.endpoint             ? session_.endpoint->host
                                            : std::string()),
      port_(config.companion_port),
      adapter_(http, host_, port_, code_, config.timeout_ms),
      ids_(std::move(ids)),
      log_(std::move(log)),
      clock_(clock ? std::move(clock) : Clock([] {
          return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
      })) {
    if (session_.mode != GameMode::Multiplayer) unavailable_ = "item grants work only in a KCD:MP session";
    else if (port_ == 0)
        unavailable_ = "companion not configured: set companion_port in %LOCALAPPDATA%\\KCD2Trainer-V2\\mp.ini (the "
                       "server must run kt_vitals with kt_grant enabled)";
    else if (host_.empty()) unavailable_ = "companion host unknown: no -KcdMp_connect address and no companion_host";
    else if (code_.empty()) unavailable_ = "no link code (the system random generator failed)";
}

GrantServiceView MultiplayerItemGrantService::view() const {
    std::lock_guard<std::mutex> lock(mutex_);
    GrantServiceView v;
    v.available = unavailable_.empty();
    v.unavailable_reason = unavailable_;
    v.caps = caps_;
    v.caps_error = caps_error_;
    v.busy = busy_;
    v.current = current_;
    v.history = history_;
    v.batch = batch_;
    v.last_request = last_request_;
    v.link_code = code_;
    v.character = session_.player_name.value_or(std::string());
    return v;
}

void MultiplayerItemGrantService::refresh_capabilities() {
    std::lock_guard<std::mutex> lock(mutex_);
    caps_requested_ = true;
}

std::string MultiplayerItemGrantService::admit_locked(double now) const {
    if (busy_) return "a grant is still in progress - wait for its result";
    if (now - last_done_ < kGrantMinInterval) return "please wait a moment before the next grant";
    return {};
}

void MultiplayerItemGrantService::start_next_locked() {
    pending_ = queue_.front();
    queue_.pop_front();
    last_request_ = pending_;
    active_ = true;
    unknown_seen_ = false;
    all_no_connection_ = true;
    quota_waits_ = 0;
    current_ = GrantResult{};
    current_.state = GrantState::Sending;
    current_.request_id = pending_.request_id;
    current_.item_id = pending_.item_id;
    current_.item_name = pending_.item_name;
    current_.amount = pending_.amount;
    current_.quality = pending_.quality;
    current_.health = pending_.health;
    current_.local_unit_weight = pending_.unit_weight;
}

std::string MultiplayerItemGrantService::submit(ItemGrantRequest r) {
    if (!unavailable_.empty()) return unavailable_;
    const double now = clock_();
    std::lock_guard<std::mutex> lock(mutex_);
    if (std::string why = admit_locked(now); !why.empty()) return why;
    if (std::string why = validate_grant_request(r, caps_); !why.empty()) return why;
    r.request_id = ids_ ? ids_() : std::string();
    bool rid_ok = r.request_id.size() >= 16 && r.request_id.size() <= 32;
    for (char c : r.request_id) rid_ok = rid_ok && is_hex(c);
    if (!rid_ok) return "could not create a request id (random generator failed)";
    batch_ = GrantBatchReport{};
    batch_.total = 1;
    queue_.push_back(std::move(r));
    busy_ = true;
    next_send_ = 0.0;
    start_next_locked();
    return {};
}

std::string MultiplayerItemGrantService::submit_batch(std::vector<ItemGrantRequest> requests) {
    if (!unavailable_.empty()) return unavailable_;
    if (requests.empty()) return "nothing selected - tick the items to add first";
    if (static_cast<int>(requests.size()) > kGrantMaxBatch)
        return "at most " + std::to_string(kGrantMaxBatch) + " items per batch";
    const double now = clock_();
    GrantResult local_refusal;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (std::string why = admit_locked(now); !why.empty()) return why;
        batch_ = GrantBatchReport{};
        batch_.total = static_cast<int>(requests.size());
        for (auto& r : requests) {
            std::string why = validate_grant_request(r, caps_);
            if (why.empty()) {
                r.request_id = ids_ ? ids_() : std::string();
                bool rid_ok = r.request_id.size() >= 16 && r.request_id.size() <= 32;
                for (char c : r.request_id) rid_ok = rid_ok && is_hex(c);
                if (!rid_ok) why = "could not create a request id (random generator failed)";
            }
            if (!why.empty()) {  // reported, never sent
                GrantResult g;
                g.state = GrantState::Refused;
                g.code = "invalid_request";
                g.message = why;
                g.item_id = r.item_id;
                g.item_name = r.item_name;
                g.amount = r.amount;
                ++batch_.refused;
                ++batch_.done;
                history_.insert(history_.begin(), g);
                local_refusal = g;
                continue;
            }
            queue_.push_back(std::move(r));
        }
        if (history_.size() > static_cast<std::size_t>(kGrantMaxBatch)) history_.resize(kGrantMaxBatch);
        if (!queue_.empty()) {
            busy_ = true;
            next_send_ = 0.0;
            start_next_locked();
        } else {
            last_done_ = now;
            current_ = local_refusal;  // never leave an older success on screen as this click's answer
        }
    }
    return {};
}

namespace {
// Outcomes after which the rest of a batch is not worth sending (or must not be sent before the
// player has looked at their inventory).
bool stops_batch(const GrantResult& g) {
    if (g.state == GrantState::NotDelivered || g.state == GrantState::Unknown) return true;
    if (g.state != GrantState::Refused) return false;
    for (const char* c : {"not_linked", "link_expired", "grant_disabled", "server_api_missing", "no_grant_module",
                          "not_admin", "no_uid"})
        if (g.code == c) return true;
    return false;
}
}  // namespace

void MultiplayerItemGrantService::cancel_remaining() {
    const double now = clock_();
    std::lock_guard<std::mutex> lock(mutex_);
    batch_.not_sent += static_cast<int>(queue_.size());
    queue_.clear();
    // An item waiting for the server's limit was refused, so nothing was given: drop it too (unless a
    // send is running right now, or an earlier attempt's outcome is unknown).
    if (active_ && !in_flight_ && !unknown_seen_ && current_.state == GrantState::Retrying && current_.code == "quota") {
        current_.state = GrantState::Refused;
        current_.code = "cancelled";
        current_.message = "cancelled while waiting for the server's limit - nothing was added";
        ++batch_.not_sent;
        history_.insert(history_.begin(), current_);
        active_ = false;
        busy_ = false;
        last_done_ = now;
    }
}

void MultiplayerItemGrantService::finish(GrantResult g, double now) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        current_ = g;
        active_ = false;
        ++batch_.done;
        switch (g.state) {
            case GrantState::Granted: ++batch_.granted; break;
            case GrantState::GrantedUnconfirmed: ++batch_.unconfirmed; break;
            case GrantState::Refused: ++batch_.refused; break;
            case GrantState::NotDelivered: ++batch_.not_delivered; break;
            default: ++batch_.unknown; break;
        }
        history_.insert(history_.begin(), g);
        if (history_.size() > static_cast<std::size_t>(kGrantMaxBatch)) history_.resize(kGrantMaxBatch);
        last_done_ = now;
        if (stops_batch(g)) {
            batch_.not_sent += static_cast<int>(queue_.size());
            queue_.clear();
        }
        if (!queue_.empty()) {
            next_send_ = now + kGrantBatchSpacing;
            start_next_locked();
        } else {
            busy_ = false;
        }
    }
    if (log_)
        log_("grant: request " + g.request_id.substr(0, 8) + " " + to_string(g.state) + " - " + std::to_string(g.amount) +
             "x " + (g.server_name.empty() ? g.item_id : g.server_name) + (g.code.empty() ? "" : " [" + g.code + "]") +
             (g.replayed ? " (replayed)" : ""));
}

void MultiplayerItemGrantService::tick(double now) {
    if (!unavailable_.empty()) return;
    bool want_caps;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        want_caps = caps_requested_ || now >= next_caps_;
    }
    if (want_caps) {
        const net::HttpResponse resp = adapter_.fetch_capabilities();
        std::string why;
        GrantCapabilities c;
        if (resp.transport_ok) c = parse_capabilities(resp.status, resp.body, why);
        else why = "companion unreachable: " + resp.error;
        std::lock_guard<std::mutex> lock(mutex_);
        caps_ = c;
        caps_error_ = why;
        caps_requested_ = false;
        next_caps_ = now + (c.known ? 30.0 : 10.0);
    }

    ItemGrantRequest req;
    int attempt;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!active_ || now < next_send_) return;
        req = pending_;
        attempt = current_.attempts + 1;
        current_.attempts = attempt;
        in_flight_ = true;
    }
    GrantResult g = interpret_grant_reply(adapter_.send_grant(req), req);
    g.attempts = attempt;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        in_flight_ = false;
    }
    now = std::max(now, clock_());  // the request may have taken seconds
    if (g.state == GrantState::Granted || g.state == GrantState::GrantedUnconfirmed) {
        if (session_.player_name && !g.character.empty() && g.character != *session_.player_name) g.character_mismatch = true;
    }
    // An Unknown that a replay would only repeat (the server's own "unknown", a different amount, a
    // reply to another request) ends at once with its exact reason.
    const bool definitive = g.code == "give_error" || g.code == "unknown" || g.code == "amount_mismatch" ||
                            g.code == "foreign_reply";
    const bool outcome_unknown = g.state == GrantState::Unknown && !definitive;
    const bool limiter = g.state == GrantState::Refused && g.code == "rate_limited";
    bool unknown_before;
    bool never_connected;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // "could not connect" means nothing was sent; any other attempt may have reached the server
        if (!(g.state == GrantState::Unknown && g.code == "no_connection")) all_no_connection_ = false;
        if (outcome_unknown && g.code != "no_connection") unknown_seen_ = true;
        unknown_before = unknown_seen_;
        never_connected = all_no_connection_;
    }
    // The server's per-minute limit, inside a batch: wait and re-send the same request, without using
    // up its attempts (it is not cached server-side). A single click shows the refusal at once.
    if (g.state == GrantState::Refused && g.code == "quota" && !g.replayed && !unknown_before) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (batch_.total > 1 && quota_waits_ < kGrantMaxQuotaWaits) {
            ++quota_waits_;
            current_.attempts = attempt - 1;
            current_.state = GrantState::Retrying;
            current_.code = g.code;
            current_.message = g.message;
            next_send_ = now + kGrantQuotaWait;
            return;
        }
    }
    // After an attempt with an unknown outcome, a later refusal that is NOT the server's replay of this
    // request says nothing about the lost attempt: it must never read as "nothing was added". The
    // session ones may clear (re-link, back in the world): keep asking; the replay then tells.
    const bool after_lost = unknown_before && g.state == GrantState::Refused && !g.replayed;
    const bool may_clear = g.code == "not_linked" || g.code == "link_expired" || g.code == "quota" ||
                           g.code == "rate_limited" || g.code == "not_in_world" || g.code == "disconnected";
    const bool relink = after_lost && may_clear;
    if ((outcome_unknown || (limiter && !after_lost) || relink) && attempt < kGrantMaxAttempts) {
        double wait = backoff(attempt);
        if (relink) wait = std::max(wait, 5.0);
        std::lock_guard<std::mutex> lock(mutex_);
        current_.state = GrantState::Retrying;
        current_.code = g.code;
        current_.message = g.message;
        next_send_ = now + wait;
        return;
    }
    if (g.state == GrantState::Unknown && never_connected) {
        g.state = GrantState::NotDelivered;  // no attempt ever reached the companion: nothing was sent
    } else if (after_lost) {
        g.message = "a reply was lost, and the server now says: " + (g.message.empty() ? g.code : g.message);
        g.state = GrantState::Unknown;
    }
    finish(g, now);
}

}  // namespace kt
