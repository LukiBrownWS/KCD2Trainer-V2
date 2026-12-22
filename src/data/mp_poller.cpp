#include "data/mp_poller.hpp"

#include <algorithm>

#include "core/kv_config.hpp"

namespace kt {
namespace {
const char* kVitalsPath = "/kt/v1/vitals";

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

MpConfig parse_mp_config(std::string_view text) {
    MpConfig c;
    const auto kv = parse_kv_config(text);
    if (auto it = kv.find("companion_port"); it != kv.end()) c.companion_port = parse_port(it->second);
    if (auto it = kv.find("companion_host"); it != kv.end()) {
        bool ok = !it->second.empty() && it->second.size() <= 253;
        for (char ch : it->second)
            ok = ok && ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' ||
                        ch == '-' || ch == ':');
        if (ok) c.companion_host = it->second;
    }
    return c;
}

std::string default_mp_ini_text() {
    return "# KCD2Trainer-V2 - multiplayer (KCD:MP) settings. Read once when the trainer starts.\n"
           "#\n"
           "# companion_port: the TCP port of the kt_vitals companion on the server you play on.\n"
           "# Only a server whose operator installed kcdmp-companion/kt_vitals has one - ask the operator.\n"
           "# Empty = no companion: the Multiplayer panel then shows only the server status.\n"
           "companion_port =\n"
           "#\n"
           "# companion_host: only if the companion runs on a different host than the game server.\n"
           "# Empty = the host from KCD:MP's -KcdMp_connect argument.\n"
           "companion_host =\n";
}

MultiplayerPoller::MultiplayerPoller(net::IHttpClient& http, SessionInfo session, MpConfig config,
                                     std::string link_code, LogFn log)
    : http_(http), session_(std::move(session)), config_(std::move(config)), log_(std::move(log)) {
    state_.is_multiplayer = session_.mode == GameMode::Multiplayer;
    state_.kcdmp_module_loaded = session_.kcdmp_module_loaded;
    state_.endpoint_known = session_.endpoint.has_value();
    state_.link_code = std::move(link_code);
    state_.session_reason = "not polled yet";
    state_.vitals_reason = "not polled yet";
    if (!state_.endpoint_known) {
        state_.session_state = ProbeState::NotConfigured;
        state_.session_reason =
            "server address unknown: the game was not started with KCD:MP's -KcdMp_connect argument";
    }
    if (config_.companion_port == 0) {
        state_.vitals_state = ProbeState::NotConfigured;
        state_.vitals_reason =
            "companion not configured: set companion_port in %LOCALAPPDATA%\\KCD2Trainer-V2\\mp.ini (the server "
            "operator must run the kt_vitals companion - KCD:MP gives a client no authorised way to read its "
            "server-side health/stamina on its own)";
    } else if (state_.link_code.empty()) {
        state_.vitals_state = ProbeState::NotConfigured;
        state_.vitals_reason = "no link code (the system random generator failed) - the companion cannot be linked";
    } else if (!state_.endpoint_known && config_.companion_host.empty()) {
        state_.vitals_state = ProbeState::NotConfigured;
        state_.vitals_reason = "companion host unknown: no -KcdMp_connect address and no companion_host in mp.ini";
    }
}

MultiplayerState MultiplayerPoller::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

void MultiplayerPoller::publish_change(const char* channel, ProbeState state, const std::string& reason,
                                       std::string& last) {
    const std::string line = std::string("mp: ") + channel + " " + state_name(state) +
                             (reason.empty() ? std::string() : " - " + reason);
    if (line == last) return;
    last = line;
    if (log_) log_(line);
}

void MultiplayerPoller::tick(double now) {
    if (session_.mode != GameMode::Multiplayer) return;
    if (!started_) {
        started_ = true;
        next_status_ = now;
        next_vitals_ = now;
    }
    if (session_.endpoint && now >= next_status_) {
        poll_status();
        next_status_ = now + config_.status_interval_seconds;
    }
    bool vitals_configured;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        vitals_configured = state_.vitals_state != ProbeState::NotConfigured;
    }
    if (vitals_configured && now >= next_vitals_) poll_vitals(now);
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
        reason = "status endpoint unreachable: " + resp.error +
                 " (the server may run with [server] http_status = false, or its port is not reachable over TCP)";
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
    publish_change("session", st, reason, last_status_log_);
}

void MultiplayerPoller::poll_vitals(double now) {
    const std::string host = !config_.companion_host.empty() ? config_.companion_host : session_.endpoint->host;
    std::string code;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        code = state_.link_code;
    }
    const net::HttpResponse resp =
        http_.get(host, config_.companion_port, kVitalsPath, {{"X-KT-Link", code}}, config_.timeout_ms);
    ProbeState st = ProbeState::Failed;
    std::string reason;
    VitalsReply v;
    double next = now + config_.vitals_interval_seconds;
    if (!resp.transport_ok) {
        reason = "companion unreachable: " + resp.error + " (is kt_vitals loaded on the server and its TCP port open?)";
        next = now + std::max(config_.vitals_interval_seconds, config_.failure_backoff_seconds);
    } else {
        v = parse_vitals_reply(resp.status, resp.body);
        switch (v.outcome) {
            case VitalsOutcome::Ok: st = ProbeState::Ok; break;
            case VitalsOutcome::NotInWorld:
                reason = "linked, but the server reports your character is not in the world (loading, or not spawned)";
                break;
            case VitalsOutcome::NotLinked:
                // The code itself is shown by the panel from the snapshot, never put in a reason
                // (reasons are logged).
                reason = "not linked yet: type the /kt_link command shown below in the game chat (the companion "
                         "refused the code)";
                break;
            case VitalsOutcome::RateLimited:
                reason = "the companion refused the request: rate limited";
                next = now + std::max(config_.vitals_interval_seconds, config_.failure_backoff_seconds);
                break;
            case VitalsOutcome::ProtocolError: reason = "companion protocol error: " + v.detail; break;
        }
        if (st != ProbeState::Ok) v = VitalsReply{v.outcome};  // no stale numbers on any non-Ok outcome
    }
    next_vitals_ = next;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.vitals_state = st;
        state_.vitals_reason = reason;
        state_.vitals = v;
    }
    publish_change("vitals", st, reason, last_vitals_log_);
}

}  // namespace kt
