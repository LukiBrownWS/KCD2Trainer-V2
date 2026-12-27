#include "data/mp_poller.hpp"

#include <algorithm>

#include "contracts/companion_backoff.hpp"
#include "contracts/companion_link.hpp"

namespace kt {
namespace {
const char* kVitalsPath = "/kt/v1/vitals";
const char* kInventoryPath = "/kt/v1/inventory";

const char* state_name(ProbeState s) {
    switch (s) {
        case ProbeState::NotConfigured: return "not configured";
        case ProbeState::Pending: return "pending";
        case ProbeState::Ok: return "ok";
        case ProbeState::Failed: return "unavailable";
    }
    return "?";
}
}  // namespace

CompanionTarget resolve_companion(const SessionInfo& session, const MpConfig& config, const std::string& link_code) {
    // CLIENT-1: the companion is strictly opt-in. Its address is only ever the one the user typed in the
    // settings; there is no fallback to the game server's own address. An empty companion_host therefore
    // means "no companion configured" - the probe and the item-grant service stay off, and the trainer
    // never connects to anyone's port 27880 on its own.
    CompanionTarget t;
    t.port = config.companion_port;
    t.host = config.companion_host;
    t.host_source = CompanionHostSource::Setting;
    if (session.mode != GameMode::Multiplayer) t.unavailable = "to nie jest sesja KCD:MP";
    else if (config.companion_host.empty())
        t.unavailable = "companion nie jest skonfigurowany – podaj jego adres w ustawieniach, żeby go włączyć";
    else if (t.port == 0) t.unavailable = "port companiona nie jest ustawiony – podaj go w ustawieniach";
    else if (link_code.empty()) t.unavailable = "brak kodu połączenia (błąd systemowego generatora losowego)";
    return t;
}

bool answered_by_companion(const net::HttpResponse& resp) {
    return resp.transport_ok && looks_like_companion_reply(resp.body);
}

CompanionFailure describe_companion_failure(const CompanionTarget& target, const net::HttpResponse& resp) {
    CompanionFailure f;
    std::string detail;
    if (!resp.transport_ok) {
        f.cause = classify_companion_transport({resp.error_code, resp.error, resp.not_sent});
        detail = resp.error;
    } else {
        f.cause = CompanionCause::OtherService;  // it answered, but not in the companion's words
        detail = "HTTP " + std::to_string(resp.status);
    }
    f.reason = companion_cause_text(f.cause, target.where(), detail);
    return f;
}

MultiplayerPoller::MultiplayerPoller(net::IHttpClient& http, SessionInfo session, MpConfig config,
                                     std::string link_code, LogFn log)
    : http_(http), session_(std::move(session)), config_(std::move(config)), log_(std::move(log)) {
    state_.is_multiplayer = session_.mode == GameMode::Multiplayer;
    state_.kcdmp_module_loaded = session_.kcdmp_module_loaded;
    state_.endpoint_known = session_.endpoint.has_value();
    state_.client_version = session_.client_version;
    if (const auto protocol = kcdmp_protocol_for_version(session_.client_version)) state_.client_protocol = *protocol;
    state_.link_code = std::move(link_code);
    state_.session_reason = "jeszcze nie odczytano";
    if (!state_.endpoint_known) {
        state_.session_state = ProbeState::NotConfigured;
        state_.session_reason = "adres serwera jest nieznany: gra nie została uruchomiona z argumentem -KcdMp_connect";
    }
    set_companion(config_);
}

void MultiplayerPoller::set_companion(const MpConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);
    target_ = resolve_companion(session_, config, state_.link_code);
    state_.vitals_state = target_.unavailable.empty() ? ProbeState::Pending : ProbeState::NotConfigured;
    state_.vitals_reason = target_.unavailable.empty() ? "jeszcze nie odczytano" : target_.unavailable;
    state_.vitals_cause.clear();
    state_.vitals = VitalsReply{};
    state_.inventory_state = state_.vitals_state;
    state_.inventory_reason = state_.vitals_reason;
    state_.inventory_cause.clear();
    state_.inventory.reset();
    inventory_mirrors_vitals_ = true;
    ++target_generation_;
}

MultiplayerState MultiplayerPoller::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

void MultiplayerPoller::publish_change(const char* channel, ProbeState state, const std::string& cause,
                                       const std::string& reason, std::string& last) {
    const std::string line = std::string("mp: ") + channel + " " + state_name(state) +
                             (cause.empty() ? std::string() : " [" + cause + "]") +
                             (reason.empty() ? std::string() : " - " + reason);
    if (line == last) return;
    last = line;
    if (log_) log_(line);
}

void MultiplayerPoller::refresh_client(double now) {
    if (!client_probe_ || now < next_client_probe_) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!state_.client_version.empty()) return;  // known once, kept for the session
    }
    next_client_probe_ = now + 5.0;
    const SessionInfo seen = client_probe_();
    std::lock_guard<std::mutex> lock(mutex_);
    state_.kcdmp_module_loaded = state_.kcdmp_module_loaded || seen.kcdmp_module_loaded;
    state_.client_version = seen.client_version;
    if (const auto protocol = kcdmp_protocol_for_version(seen.client_version)) state_.client_protocol = *protocol;
}

void MultiplayerPoller::tick(double now) {
    if (session_.mode != GameMode::Multiplayer) return;
    if (!started_) {
        started_ = true;
        next_status_ = now;
        next_vitals_ = now;
        next_inventory_ = now;
        next_client_probe_ = now;
    }
    refresh_client(now);
    if (session_.endpoint && now >= next_status_) {
        poll_status();
        next_status_ = now + config_.status_interval_seconds;
    }
    bool vitals_configured, retargeted;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        vitals_configured = state_.vitals_state != ProbeState::NotConfigured;
        retargeted = scheduled_generation_ != target_generation_;
        scheduled_generation_ = target_generation_;
    }
    if (retargeted) {  // a new address (or "Zapisz i połącz") does not wait out the old one's back-off
        next_vitals_ = next_inventory_ = now;
        vitals_silence_ = inventory_silence_ = 0;
    }
    if (vitals_configured && now >= next_vitals_) poll_vitals(now);
    if (now >= next_inventory_ && inventory_wanted_.exchange(false)) poll_inventory(now);
}

void MultiplayerPoller::poll_status() {
    const auto& ep = *session_.endpoint;
    const net::HttpResponse resp = http_.get(ep.host, ep.port, "/", {}, config_.timeout_ms);
    ProbeState st;
    std::string reason;
    ServerStatus server;
    int self_listed = -1;
    if (!resp.transport_ok) {
        st = ProbeState::Failed;
        reason = "serwer nie podaje statusu: " + resp.error +
                 " (może mieć wyłączone [server] http_status albo zamknięty port TCP)";
    } else {
        server = parse_server_status(resp.status, resp.body);
        if (server.ok) {
            st = ProbeState::Ok;
            if (session_.player_name && !server.player_list_shape_unrecognised &&
                !(server.player_list.empty() && server.players > 0)) {
                self_listed = std::find(server.player_list.begin(), server.player_list.end(), *session_.player_name) !=
                                      server.player_list.end()
                                  ? 1
                                  : 0;
            }
        } else {
            st = ProbeState::Failed;
            reason = server.error;
        }
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.session_state = st;
        state_.session_reason = reason;
        state_.server = server;
        state_.self_listed = self_listed;
    }
    publish_change("session", st, "", reason, last_status_log_);
}

void MultiplayerPoller::poll_vitals(double now) {
    std::string code;
    CompanionTarget target;
    unsigned generation;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        code = state_.link_code;
        target = target_;
        generation = target_generation_;
    }
    const net::HttpResponse resp =
        http_.get(target.host, target.port, kVitalsPath, {{"X-KT-Link", code}}, config_.timeout_ms);
    ProbeState st = ProbeState::Failed;
    std::string reason;
    std::string cause;
    VitalsReply v;
    double next = now + config_.vitals_interval_seconds;
    if (!answered_by_companion(resp)) {
        // The companion gave no usable answer: name the cause (own code) and ask less and less often until it does.
        const CompanionFailure f = describe_companion_failure(target, resp);
        reason = f.reason;
        cause = companion_cause_code(f.cause);
        next = now + companion_silence_delay(config_.failure_backoff_seconds, config_.failure_backoff_max_seconds,
                                             ++vitals_silence_);
    } else {
        vitals_silence_ = 0;  // the companion is there (even a refusal counts): back to the usual rhythm
        v = parse_vitals_reply(resp.status, resp.body);
        switch (v.outcome) {
            case VitalsOutcome::Ok: st = ProbeState::Ok; break;
            case VitalsOutcome::NotInWorld:
                reason = "połączono, ale serwer zgłasza, że Twojej postaci nie ma w świecie gry (wczytywanie?)";
                break;
            case VitalsOutcome::NotLinked:
                // The companion links by address; its refusal code says why it could not. The link
                // code itself never goes into a reason (reasons are logged).
                reason = companion_link_refusal_text(companion_refusal_code(resp.body));
                break;
            case VitalsOutcome::RateLimited:
                reason = "companion odrzucił zapytanie: za dużo zapytań na sekundę";
                next = now + std::max(config_.vitals_interval_seconds, config_.failure_backoff_seconds);
                break;
            case VitalsOutcome::ProtocolError: reason = "błąd protokołu companiona: " + v.detail; break;
        }
        if (st != ProbeState::Ok) v = VitalsReply{v.outcome};  // no stale numbers on any non-Ok outcome
    }
    next_vitals_ = next;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (generation != target_generation_) return;  // re-configured meanwhile
        state_.vitals_state = st;
        state_.vitals_reason = reason;
        state_.vitals_cause = cause;
        state_.vitals = v;
        if (st != ProbeState::Ok) {  // same link, same reason; and never a stale list
            state_.inventory_state = st;
            state_.inventory_reason = reason;
            state_.inventory_cause = cause;
            state_.inventory.reset();
            inventory_mirrors_vitals_ = true;
        } else if (inventory_mirrors_vitals_) {  // linked (again): ask at once
            inventory_mirrors_vitals_ = false;
            next_inventory_ = now;
            state_.inventory_state = ProbeState::Pending;
            state_.inventory_reason = "jeszcze nie odczytano";
            state_.inventory_cause.clear();
        }
    }
    publish_change("vitals", st, cause, reason, last_vitals_log_);
}

// Asked only while the vitals probe says "linked and in the world": without that it could only repeat
// the same refusal, and every request counts against the companion's per-address limit.
void MultiplayerPoller::poll_inventory(double now) {
    std::string code;
    CompanionTarget target;
    unsigned generation;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_.vitals_state != ProbeState::Ok) return;
        code = state_.link_code;
        target = target_;
        generation = target_generation_;
    }
    const net::HttpResponse resp =
        http_.get(target.host, target.port, kInventoryPath, {{"X-KT-Link", code}}, config_.timeout_ms);
    ProbeState st = ProbeState::Failed;
    std::string reason;
    std::string cause;
    std::shared_ptr<const OwnInventory> inventory;
    double next = now + config_.inventory_interval_seconds;
    if (!answered_by_companion(resp)) {
        const CompanionFailure f = describe_companion_failure(target, resp);
        reason = f.reason;
        cause = companion_cause_code(f.cause);
        next = now + companion_silence_delay(config_.failure_backoff_seconds, config_.failure_backoff_max_seconds,
                                             ++inventory_silence_);
    } else {
        inventory_silence_ = 0;
        InventoryReply r = parse_inventory_reply(resp.status, resp.body);
        switch (r.outcome) {
            case InventoryOutcome::Ok:
                st = ProbeState::Ok;
                inventory = std::make_shared<const OwnInventory>(std::move(r.inventory));
                break;
            case InventoryOutcome::NotInWorld: reason = "serwer zgłasza, że Twojej postaci nie ma w świecie gry"; break;
            case InventoryOutcome::NotLinked:
                reason = companion_link_refusal_text(companion_refusal_code(resp.body));
                break;
            case InventoryOutcome::RateLimited: reason = "companion odrzucił zapytanie: za dużo zapytań na sekundę"; break;
            case InventoryOutcome::NotSupported:
                reason = resp.status == 404 ? "companion na serwerze nie podaje ekwipunku – operator musi wgrać kt_vitals 2.2.0 lub nowszy"
                                            : "ten serwer nie ma funkcji GetPlayerInventory";
                next = now + config_.unsupported_backoff_seconds;
                break;
            case InventoryOutcome::ProtocolError: reason = "błąd protokołu companiona: " + r.detail; break;
        }
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (generation != target_generation_) return;  // re-configured meanwhile: ask the new one at once
        next_inventory_ = next;
        inventory_mirrors_vitals_ = false;
        state_.inventory_state = st;
        state_.inventory_reason = reason;
        state_.inventory_cause = cause;
        state_.inventory = std::move(inventory);
    }
    publish_change("inventory", st, cause, reason, last_inventory_log_);
}

}  // namespace kt
