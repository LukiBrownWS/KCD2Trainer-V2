// Item grant in KCD:MP - the trainer side of "Add to inventory".
// The trainer never creates items itself: it asks the server operator's kt_grant companion module
// (kcdmp-companion/kt_vitals/kt_grant.lua, over the same address-based link as kt_vitals) to call the
// server's own documented GivePlayerItem for the linked player. The server decides (operator
// policy, catalogue check, quotas) and reports what its inventory records show afterwards.
//
//  ItemGrantRequest            what the player asked for (class GUID, amount, optional quality/condition)
//  GrantResult / GrantState    one request's outcome, always with a reason
//  ServerGrantAdapter          HTTP to the companion (POST /kt/v1/grant, GET /kt/v1/capabilities)
//  MultiplayerItemGrantService one request at a time, bound to this session's server and link code;
//                              validation, rate limit, same-request_id retries (the companion
//                              replays a known request_id instead of giving twice)
#pragma once
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "contracts/item_grant.hpp"
#include "data/mp_poller.hpp"
#include "data/mp_session.hpp"
#include "net/http_client.hpp"

namespace kt {

std::string build_grant_body(const ItemGrantRequest& r);
GrantResult interpret_grant_reply(const net::HttpResponse& resp, const ItemGrantRequest& r);
GrantCapabilities parse_capabilities(int http_status, const std::string& body, std::string& why);

class ServerGrantAdapter {
public:
    ServerGrantAdapter(net::IHttpClient& http, std::string link_code, int timeout_ms)
        : http_(http), code_(std::move(link_code)), timeout_ms_(timeout_ms) {}
    void set_target(const std::string& host, std::uint16_t port) {
        host_ = host;
        port_ = port;
    }
    net::HttpResponse send_grant(const ItemGrantRequest& r);
    net::HttpResponse fetch_capabilities();

private:
    net::IHttpClient& http_;
    std::string host_;
    std::uint16_t port_ = 0;
    std::string code_;
    int timeout_ms_;
};

class MultiplayerItemGrantService final : public IItemGrantService {
public:
    using IdGen = std::function<std::string()>;
    using LogFn = std::function<void(const std::string&)>;
    using Clock = std::function<double()>;
    // clock: seconds, monotonic (defaults to steady_clock); used by submit() for the rate limit.
    MultiplayerItemGrantService(net::IHttpClient& http, SessionInfo session, MpConfig config, std::string link_code,
                                IdGen ids, LogFn log = nullptr, Clock clock = nullptr);

    GrantServiceView view() const override;
    std::string submit(ItemGrantRequest r) override;
    std::string submit_batch(std::vector<ItemGrantRequest> requests) override;
    void refresh_capabilities() override;
    void cancel_remaining() override;
    void tick(double now);  // the MP worker thread: does the HTTP
    void set_companion(const MpConfig& config);  // any thread; used from the next tick on
    void set_result_sink(GrantResultFn fn) { on_result_ = std::move(fn); }  // before the first submit

private:
    void finish(GrantResult g, double now);
    void remember_locked(const GrantResult& g);
    GrantResultFn on_result_;
    void start_next_locked();  // moves the next queued request into flight

    const SessionInfo session_;
    const std::string code_;
    ServerGrantAdapter adapter_;  // worker thread only
    IdGen ids_;
    LogFn log_;
    Clock clock_;

    mutable std::mutex mutex_;
    CompanionTarget target_;
    GrantCapabilities caps_;
    std::string caps_error_;
    bool silent_ = false;  // the last question about the rules got no answer at all: nothing is sent there
    double next_caps_ = 0.0;
    bool caps_requested_ = true;
    bool busy_ = false;    // a request is in flight or queued
    bool active_ = false;  // a request is in flight
    std::deque<ItemGrantRequest> queue_;
    GrantBatchReport batch_;
    std::optional<ItemGrantRequest> last_request_;
    bool all_no_connection_ = true;  // every attempt of the request in flight failed to connect
    ItemGrantRequest pending_;
    GrantResult current_;
    double next_send_ = 0.0;
    int quota_waits_ = 0;
    bool in_flight_ = false;  // the current request is being sent or its answer recorded
    bool unknown_seen_ = false;  // an attempt of the current request ended without a known outcome
    std::vector<GrantResult> history_;
};

}  // namespace kt
