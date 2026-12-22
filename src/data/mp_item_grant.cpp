#include "data/mp_item_grant.hpp"

#include <algorithm>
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
    if (!resp.transport_ok) {
        g.state = GrantState::Unknown;
        g.code = "no_reply";
        g.message = resp.error;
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
            g.message = error == "not_linked" ? "not linked" : error;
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
        if (const JsonValue* rp = v.get("replayed")) g.replayed = rp->as_bool();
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
        case GrantState::Sending: return "Sending the request for " + what + " to the server...";
        case GrantState::Retrying: {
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
                    " - confirmed by the server's inventory records";
                if (g.before >= 0 && g.after >= 0) s += " (" + std::to_string(g.before) + " -> " + std::to_string(g.after) + ")";
            } else {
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
            return "Refused: " + (g.message.empty() ? g.code : g.message) + (g.code.empty() ? "" : " [" + g.code + "]");
        case GrantState::Unknown:
            return "No reliable answer from the server (" + (g.message.empty() ? g.code : g.message) +
                   ") - the item may or may not have been added; check your inventory before trying again";
    }
    return {};
}

std::string grant_confirmation_text(const ItemGrantRequest& r, const std::string& character) {
    std::string s = "Add " + std::to_string(r.amount) + "x " + (r.item_name.empty() ? r.item_id : r.item_name) +
                    " (ID " + r.item_id + ") to " + (character.empty() ? std::string("your character") : character) +
                    " on this server?\nQuality: " + (r.quality ? roman(*r.quality) : "the item's own") +
                    ".  Condition: " + (r.health ? std::to_string(*r.health) + "%" : std::string("new (100%)")) + ".";
    return s;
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
    v.link_code = code_;
    v.character = session_.player_name.value_or(std::string());
    return v;
}

void MultiplayerItemGrantService::refresh_capabilities() {
    std::lock_guard<std::mutex> lock(mutex_);
    caps_requested_ = true;
}

std::string MultiplayerItemGrantService::submit(ItemGrantRequest r) {
    if (!unavailable_.empty()) return unavailable_;
    const double now = clock_();
    std::lock_guard<std::mutex> lock(mutex_);
    if (busy_) return "a grant is still in progress - wait for its result";
    if (now - last_done_ < kGrantMinInterval) return "please wait a moment before the next grant";
    if (std::string why = validate_grant_request(r, caps_); !why.empty()) return why;
    r.request_id = ids_ ? ids_() : std::string();
    bool rid_ok = r.request_id.size() >= 16 && r.request_id.size() <= 32;
    for (char c : r.request_id) rid_ok = rid_ok && is_hex(c);
    if (!rid_ok) return "could not create a request id (random generator failed)";
    pending_ = r;
    busy_ = true;
    next_send_ = 0.0;
    current_ = GrantResult{};
    unknown_seen_ = false;
    current_.state = GrantState::Sending;
    current_.request_id = r.request_id;
    current_.item_id = r.item_id;
    current_.item_name = r.item_name;
    current_.amount = r.amount;
    current_.quality = r.quality;
    current_.health = r.health;
    return {};
}

void MultiplayerItemGrantService::finish(GrantResult g, double now) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        current_ = g;
        busy_ = false;
        last_done_ = now;
        history_.insert(history_.begin(), g);
        if (history_.size() > 8) history_.resize(8);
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
    GrantState before;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!busy_ || now < next_send_) return;
        req = pending_;
        attempt = current_.attempts + 1;
        before = current_.state;
        current_.attempts = attempt;
    }
    GrantResult g = interpret_grant_reply(adapter_.send_grant(req), req);
    g.attempts = attempt;
    if (g.state == GrantState::Granted || g.state == GrantState::GrantedUnconfirmed) {
        if (session_.player_name && !g.character.empty() && g.character != *session_.player_name) g.character_mismatch = true;
    }
    // Transient: nothing is known to have happened, or the outcome is unknown - re-send the SAME
    // request_id (the companion replays a finished one instead of giving twice).
    // An Unknown that a replay would only repeat (the server's own "unknown", a different amount, a
    // reply to another request) ends at once with its exact reason.
    const bool definitive = g.code == "give_error" || g.code == "unknown" || g.code == "amount_mismatch" ||
                            g.code == "foreign_reply";
    const bool outcome_unknown = g.state == GrantState::Unknown && !definitive;
    const bool limiter = g.state == GrantState::Refused && g.code == "rate_limited";
    if (outcome_unknown) {
        std::lock_guard<std::mutex> lock(mutex_);
        unknown_seen_ = true;
    }
    bool unknown_before;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        unknown_before = unknown_seen_;
    }
    // not_linked after an attempt whose outcome was unknown: the player may have reconnected - wait for
    // a re-link, the replay will then tell what happened. Otherwise nothing was given: a refusal.
    const bool relink = g.state == GrantState::Refused && g.code == "not_linked" && before == GrantState::Retrying &&
                        unknown_before;
    if ((outcome_unknown || limiter || relink) && attempt < kGrantMaxAttempts) {
        double wait = backoff(attempt);
        if (relink) wait = std::max(wait, 5.0);
        std::lock_guard<std::mutex> lock(mutex_);
        current_.state = GrantState::Retrying;
        current_.code = g.code;
        current_.message = g.message;
        next_send_ = now + wait;
        return;
    }
    if (relink || limiter) {  // out of attempts while waiting: the outcome stays unknown
        g.state = GrantState::Unknown;
        if (relink) g.message = "not linked after a lost reply";
    }
    finish(g, now);
}

}  // namespace kt
