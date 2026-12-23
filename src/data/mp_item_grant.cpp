#include "data/mp_item_grant.hpp"

#include "core/guard.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <utility>

#include "core/json.hpp"

namespace kt {
namespace {

using net::JsonValue;

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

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

// The companion's refusal codes in the UI's language; "" = show the server's own words.
std::string refusal_text(const std::string& code) {
    static const std::pair<const char*, const char*> k[] = {
        {"not_admin", "na tym serwerze przedmioty mogą dodawać tylko administratorzy"},
        {"grant_disabled", "operator serwera wyłączył dodawanie przedmiotów"},
        {"unknown_item", "katalog tego serwera nie zna tego przedmiotu"},
        {"item_denied", "operator serwera nie pozwala dodawać tego przedmiotu"},
        {"category_denied", "operator serwera nie pozwala dodawać tej kategorii"},
        {"not_in_world", "Twojej postaci nie ma teraz w świecie gry"},
        {"disconnected", "serwer zgłasza, że nie jesteś połączony"},
        {"no_uid", "gra nie wysłała identyfikatora gracza – dołącz przez launcher KCD:MP"},
        {"no_grant_module", "companion tego serwera nie ma modułu kt_grant"},
        {"rate_limited", "za dużo zapytań na sekundę"},
    };
    for (const auto& [c, text] : k)
        if (code == c) return text;
    return {};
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

std::string validate_grant_request(const ItemGrantRequest& r, int max_amount) {
    if (!is_class_guid(r.item_id)) return "identyfikator przedmiotu nie jest GUID-em klasy";
    if (r.amount < 1 || r.amount > max_amount) return "ilość musi być w zakresie 1–" + std::to_string(max_amount);
    if (r.quality && (*r.quality < 1 || *r.quality > 4)) return "jakość musi być w zakresie I–IV";
    if (r.health && (*r.health < 0 || *r.health > 100)) return "stan musi być w zakresie 0–100";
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
        // WinHTTP error numbers in the transport error text: 12002 timeout (perhaps sent, no answer),
        // 12029/12007/12005 could not connect / resolve (nothing sent), 12030/12152 lost mid-way.
        g.state = GrantState::Unknown;
        const std::string& e = resp.error;
        if (resp.not_sent) g.code = "no_connection";
        else if (e.find("(12002)") != std::string::npos) g.code = "timeout";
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
        g.message = "odpowiedź HTTP " + std::to_string(resp.status) + " nie jest poprawnym JSON-em";
        return g;
    }
    if (const JsonValue* rp = v.get("replayed")) g.replayed = rp->as_bool();
    const std::string error = str_of(v, "error");  // kt_vitals-level errors (before the grant module)
    if (!error.empty()) {
        g.code = error;
        if (error == "not_found") {
            g.state = GrantState::Refused;
            g.code = "no_grant_module";
            g.message = "companion tego serwera nie ma modułu kt_grant";
        } else if (error == "internal") {
            g.state = GrantState::Unknown;
            g.message = "companion zgłosił błąd wewnętrzny przed odpowiedzią";
        } else {
            g.state = GrantState::Refused;
            g.message = error == "not_linked"     ? "brak połączenia"
                        : error == "link_expired" ? "połączenie wygasło"
                                                  : error;
        }
        return g;
    }
    const std::string rid = str_of(v, "request_id");
    if (!rid.empty() && lower(rid) != lower(r.request_id)) {
        g.state = GrantState::Unknown;
        g.code = "foreign_reply";
        g.message = "serwer odpowiedział na inną prośbę";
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
            g.message = "serwer podaje " + std::to_string(amount) + " zamiast " + std::to_string(r.amount);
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
    g.message = "odpowiedź HTTP " + std::to_string(resp.status) + " bez wyniku";
    return g;
}

GrantCapabilities parse_capabilities(int http_status, const std::string& body, std::string& why) {
    GrantCapabilities c;
    why.clear();
    JsonValue v;
    std::string err;
    const bool json = net::parse_json(body, v, err) && v.is_object();
    if (http_status == 404) {
        why = "companion tego serwera nie obsługuje dodawania przedmiotów (brak modułu kt_grant albo starszy kt_vitals)";
        return c;
    }
    if (http_status == 403 && json && str_of(v, "error") == "not_linked") {
        why = "brak połączenia: wpisz na czacie gry komendę /kt_link";
        return c;
    }
    if (http_status != 200 || !json) {
        why = "nieoczekiwana odpowiedź o zasadach serwera (HTTP " + std::to_string(http_status) + ")";
        return c;
    }
    const JsonValue* g = v.get("grant");
    if (!g || !g->is_object()) {
        why = "odpowiedź companiona nie opisuje dodawania przedmiotów";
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
    const std::string what = std::to_string(g.amount) + "× " +
                             (!g.server_display.empty() ? g.server_display
                              : !g.item_name.empty()   ? g.item_name
                                                       : g.item_id);
    switch (g.state) {
        case GrantState::Idle: return {};
        case GrantState::Sending:
            if (g.local) return "Dodaję " + what + "… (czeka, gdy gra jest zatrzymana albo się wczytuje)";
            return "Wysyłam do serwera prośbę o " + what + "…";
        case GrantState::Retrying: {
            if (g.code == "quota")
                return "Czekam na limit serwera na minutę – ta sama prośba o " + what + " zostanie wysłana ponownie";
            std::string s = "Brak odpowiedzi (próba " + std::to_string(g.attempts) + " z " +
                            std::to_string(kGrantMaxAttempts) +
                            ") – ponawiam TĘ SAMĄ prośbę; serwer dodaje najwyżej raz na prośbę";
            if (g.code == "not_linked") s += ". Połącz się ponownie przez /kt_link, żeby serwer mógł odpowiedzieć";
            else if (!g.message.empty()) s += " (" + g.message + ")";
            return s;
        }
        case GrantState::Granted:
        case GrantState::GrantedUnconfirmed: {
            std::string s;
            if (g.state == GrantState::Granted) {
                s = "Dodano " + what + (g.character.empty() ? std::string() : " – postać " + g.character) +
                    (g.local ? " – potwierdzone w ekwipunku gry" : " – potwierdzone w rejestrze ekwipunku serwera");
                if (g.before >= 0 && g.after >= 0) s += " (" + std::to_string(g.before) + " → " + std::to_string(g.after) + ")";
                const std::optional<double> w = g.server_unit_weight ? g.server_unit_weight : g.local_unit_weight;
                if (w) s += "; wyliczona waga +" + std::to_string(g.amount) + " × " + num2(*w) + " = " + num2(*w * g.amount);
            } else {
                if (g.local) return "NIE potwierdzono: " + what + " – " + g.message + "; sprawdź ekwipunek";
                s = "NIE potwierdzono: serwer zlecił " + what +
                    (g.character.empty() ? std::string() : " dla postaci " + g.character) +
                    ", ale jego rejestr ekwipunku tego nie pokazuje – sprawdź ekwipunek";
            }
            if (g.replayed) s += ". (Odpowiedź na powtórzoną prośbę: dodano raz.)";
            if (!g.matches_definition)
                s += ". UWAGA: serwer dodał klasę " + (g.server_class.empty() ? std::string("(nieznaną)") : g.server_class) +
                     ", inną niż wybrana definicja " + g.item_id;
            if (g.character_mismatch) s += ". UWAGA: serwer podał inną postać niż ta z tej sesji";
            return s;
        }
        case GrantState::Refused: {
            if (g.code == "not_linked")
                return "Odmowa: brak połączenia – wpisz na czacie gry komendę /kt_link z zakładki Multiplayer";
            if (g.code == "link_expired")
                return "Odmowa: połączenie wygasło – wpisz ponownie na czacie gry komendę /kt_link z zakładki Multiplayer";
            const std::string known = refusal_text(g.code);
            const std::string text = !known.empty() ? known : g.message.empty() ? g.code : g.message;
            return "Odmowa: " + text + (g.code.empty() ? "" : " [" + g.code + "]");
        }
        case GrantState::NotDelivered:
            if (g.local) return "Nie dodano: " + g.message;
            return "Nie dostarczono: nie udało się połączyć z companionem (" + (g.message.empty() ? g.code : g.message) +
                   ") – niczego nie dodano";
        case GrantState::Unknown: {
            if (g.local) return "Brak pewnego wyniku (" + g.message + ") – sprawdź ekwipunek przed kolejną próbą";
            const std::string why = g.code == "timeout"           ? "przekroczono czas oczekiwania"
                                    : g.code == "connection_lost" ? "połączenie zostało zerwane"
                                                                  : (g.message.empty() ? g.code : g.message);
            return "Brak pewnej odpowiedzi serwera (" + why +
                   ") – przedmiot mógł zostać dodany albo nie; sprawdź ekwipunek przed kolejną próbą";
        }
    }
    return {};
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
    return "Seria: dodane " + std::to_string(b.granted) + ", niepotwierdzone " + std::to_string(b.unconfirmed) +
           ", odmowy " + std::to_string(b.refused) + ", niedostarczone " + std::to_string(b.not_delivered) +
           ", niewysłane " + std::to_string(b.not_sent) + ", bez wyniku " + std::to_string(b.unknown) + " (gotowe " +
           std::to_string(b.done) + " z " + std::to_string(b.total) + ")";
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
      adapter_(http, code_, config.timeout_ms),
      ids_(std::move(ids)),
      log_(std::move(log)),
      clock_(clock ? std::move(clock) : Clock([] {
          return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
      })) {
    set_companion(config);
}

void MultiplayerItemGrantService::set_companion(const MpConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);
    target_ = resolve_companion(session_, config, code_);
    caps_ = GrantCapabilities{};
    caps_error_.clear();
    silent_ = false;
    caps_requested_ = true;
}

GrantServiceView MultiplayerItemGrantService::view() const {
    std::lock_guard<std::mutex> lock(mutex_);
    GrantServiceView v;
    v.available = target_.unavailable.empty() && !silent_;
    v.unavailable_reason = silent_ ? caps_error_ : target_.unavailable;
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
    if (std::string why = validate_grant_request(r); !why.empty()) return why;
    return submit_batch({std::move(r)});
}

std::string MultiplayerItemGrantService::submit_batch(std::vector<ItemGrantRequest> requests) {
    if (requests.empty()) return "nic nie zaznaczono – zaznacz przedmioty do dodania";
    std::lock_guard<std::mutex> lock(mutex_);
    if (!target_.unavailable.empty()) return target_.unavailable;
    if (silent_) return caps_error_;  // asked again every 10 s
    if (!busy_) batch_ = GrantBatchReport{};  // otherwise: joins the running series
    batch_.total += static_cast<int>(requests.size());
    for (auto& r : requests) {
        std::string why = validate_grant_request(r);
        if (why.empty()) {
            r.request_id = ids_ ? ids_() : std::string();
            bool rid_ok = r.request_id.size() >= 16 && r.request_id.size() <= 32;
            for (char c : r.request_id) rid_ok = rid_ok && is_hex(c);
            if (!rid_ok) why = "nie udało się utworzyć identyfikatora prośby (błąd generatora losowego)";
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
            remember_locked(g);
            if (!busy_) current_ = g;  // never leave an older success on screen as this click's answer
            continue;
        }
        queue_.push_back(std::move(r));
    }
    if (!busy_ && !queue_.empty()) {
        busy_ = true;
        next_send_ = 0.0;
        start_next_locked();
    }
    return {};
}

void MultiplayerItemGrantService::remember_locked(const GrantResult& g) {
    if (on_result_) run_guarded("grant: recording the result", [&] { on_result_(g); });  // must not stall the series
    history_.insert(history_.begin(), g);
    if (history_.size() > kGrantHistoryMax) history_.resize(kGrantHistoryMax);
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
    std::lock_guard<std::mutex> lock(mutex_);
    batch_.not_sent += static_cast<int>(queue_.size());
    queue_.clear();
    // An item waiting for the server's limit was refused, so nothing was given: drop it too (unless a
    // send is running right now, or an earlier attempt's outcome is unknown).
    if (active_ && !in_flight_ && !unknown_seen_ && current_.state == GrantState::Retrying && current_.code == "quota") {
        current_.state = GrantState::Refused;
        current_.code = "cancelled";
        current_.message = "anulowano w trakcie czekania na limit serwera – niczego nie dodano";
        ++batch_.not_sent;
        remember_locked(current_);
        active_ = false;
        busy_ = false;
    }
}

void MultiplayerItemGrantService::finish(GrantResult g, double now) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        current_ = g;
        active_ = false;
        in_flight_ = false;
        ++batch_.done;
        switch (g.state) {
            case GrantState::Granted: ++batch_.granted; break;
            case GrantState::GrantedUnconfirmed: ++batch_.unconfirmed; break;
            case GrantState::Refused: ++batch_.refused; break;
            case GrantState::NotDelivered: ++batch_.not_delivered; break;
            default: ++batch_.unknown; break;
        }
        remember_locked(g);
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
    bool want_caps;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!target_.unavailable.empty()) return;
        adapter_.set_target(target_.host, target_.port);  // the worker thread is the adapter's only user
        want_caps = caps_requested_ || now >= next_caps_;
        caps_requested_ = false;
    }
    if (want_caps) {
        const net::HttpResponse resp = adapter_.fetch_capabilities();
        std::string why;
        GrantCapabilities c;
        if (resp.transport_ok) c = parse_capabilities(resp.status, resp.body, why);
        std::unique_lock<std::mutex> lock(mutex_);
        if (!caps_requested_) {  // else: the address changed meanwhile - the next tick asks again
            caps_ = c;
            silent_ = !resp.transport_ok;
            caps_error_ = silent_ ? companion_silent_text(target_.port, resp) : why;
            next_caps_ = now + (c.known ? 30.0 : 10.0);
            // Clicked before this was known. A series that already got answers goes on through its own retries.
            if (silent_ && active_ && current_.attempts == 0 && batch_.done == 0 && quota_waits_ == 0) {
                in_flight_ = true;  // cancel_remaining() must not record it a second time meanwhile
                GrantResult g = current_;
                g.state = GrantState::NotDelivered;
                g.code = "no_connection";
                g.message = resp.error;
                lock.unlock();
                finish(g, now);
                return;
            }
        }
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
    // A throw while sending counts as a lost reply: same request, same bounded attempts.
    net::HttpResponse reply{false, 0, "", "internal error while sending"};
    run_guarded("grant: send", [&] { reply = adapter_.send_grant(req); });
    GrantResult g = interpret_grant_reply(reply, req);
    g.attempts = attempt;  // in_flight_ is cleared together with recording what this answer means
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
            in_flight_ = false;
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
        in_flight_ = false;
        current_.state = GrantState::Retrying;
        current_.code = g.code;
        current_.message = g.message;
        next_send_ = now + wait;
        return;
    }
    if (g.state == GrantState::Unknown && never_connected) {
        g.state = GrantState::NotDelivered;  // no attempt ever reached the companion: nothing was sent
    } else if (after_lost) {
        g.message = "jedna z odpowiedzi zaginęła, a serwer podaje teraz: " + (g.message.empty() ? g.code : g.message);
        g.state = GrantState::Unknown;
    }
    finish(g, now);
}

}  // namespace kt
