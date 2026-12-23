// Item grant in KCD:MP - the trainer side of "Add to inventory".
// The trainer never creates items itself: it asks the server operator's kt_grant companion module
// (kcdmp-companion/kt_vitals/kt_grant.lua, over the same /kt_link link as kt_vitals) to call the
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

#include "data/mp_poller.hpp"
#include "data/mp_session.hpp"
#include "net/http_client.hpp"

namespace kt {

constexpr int kGrantAbsoluteMaxAmount = 5000;  // GivePlayerItem: "One call makes up to 5000 of a class"
constexpr int kGrantMaxAttempts = 6;           // sends of one request (first + retries of the same request_id)
constexpr std::size_t kGrantHistoryMax = 50;   // finished requests a service keeps (the lasting list is OperationHistory)
constexpr double kGrantBatchSpacing = 0.5;     // seconds between two grants of one series
constexpr double kGrantQuotaWait = 10.0;       // batch only: wait this long after a "quota" refusal ...
constexpr int kGrantMaxQuotaWaits = 8;         // ... at most this many times per item

struct ItemGrantRequest {
    std::string item_id;    // the class GUID from the local item data (ItemRecord::id)
    std::string item_name;  // for display only
    int amount = 1;
    std::optional<int> quality;  // 1..4 (I..IV); nullopt = the class's own
    std::optional<int> health;   // condition 0..100; nullopt = new
    std::string request_id;      // assigned by the service (16-32 hex), reused for every retry
    int max_quality = 1;                // the local record's MaxQuality (Single Player quality bands)
    bool quest = false;                 // the local record's IsQuestItem
    std::optional<double> unit_weight;  // the local record's Weight - display cross-check only
};

// Granted: the server's records grew by the amount. GrantedUnconfirmed: the server ordered the give
// but its records do not show it. Refused: the server (or the local check) said no - nothing given.
// NotDelivered: the companion could never be reached - nothing was sent, nothing given.
// Unknown: sent, but no usable answer (timeout, lost connection) - may or may not have been given.
enum class GrantState { Idle, Sending, Retrying, Granted, GrantedUnconfirmed, Refused, NotDelivered, Unknown };
const char* to_string(GrantState s);

struct GrantResult {
    bool local = false;  // Single Player: done by the game itself, no server involved (wording only)
    GrantState state = GrantState::Idle;
    std::string code;     // server/companion code (granted, not_admin, bad_amount, not_linked, ...) or a local one
    std::string message;  // the server's own words, or the transport error
    std::string request_id;
    std::string item_id, item_name;
    int amount = 0;
    std::optional<int> quality, health;
    std::string server_class, server_name, server_display, category, character;
    bool confirmed = false;           // the server's inventory records grew by `amount`
    bool matches_definition = false;  // server_class == item_id (case-insensitive)
    bool replayed = false;            // the answer to a repeated request_id (given once)
    long long before = -1, after = -1;
    int attempts = 0;
    bool character_mismatch = false;  // the server named another character than this session's -KcdMp_name
    std::optional<double> server_unit_weight;  // GetItemInfo's weight, as the companion reported it
    std::optional<double> local_unit_weight;   // the local record's Weight (from the request)
};

struct GrantBatchReport {
    int total = 0, done = 0, granted = 0, unconfirmed = 0, refused = 0, not_delivered = 0, unknown = 0;
    int not_sent = 0;  // cancelled, or the batch stopped before reaching them
};
std::string describe_batch(const GrantBatchReport& b);

struct GrantCapabilities {
    bool known = false;  // a capabilities reply was read
    bool enabled = false;
    std::string code, message, who, version;
    bool admin = false, quality = false, health = false, unverified = false;
    int max_amount = 0, per_minute = 0, items_per_minute = 0;
    std::vector<std::string> categories;  // empty = every category
};

bool is_class_guid(std::string_view s);
// "" when the request is well-formed; otherwise the reason. What the server allows is the server's own
// answer, never decided here.
std::string validate_grant_request(const ItemGrantRequest& r, int max_amount = kGrantAbsoluteMaxAmount);
std::string build_grant_body(const ItemGrantRequest& r);
GrantResult interpret_grant_reply(const net::HttpResponse& resp, const ItemGrantRequest& r);
GrantCapabilities parse_capabilities(int http_status, const std::string& body, std::string& why);
std::string describe_grant_result(const GrantResult& g);
// The grant's parameters (class, amount, quality, condition) as JSON for the clipboard - explicitly
// NOT a copy of an inventory item: the server recreates class, amount, condition and quality only.
std::string grant_parameters_text(const ItemGrantRequest& r);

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

struct GrantServiceView {
    bool local = false;  // Single Player service: no server rules, no link
    bool available = false;
    std::string unavailable_reason;
    int max_amount = kGrantAbsoluteMaxAmount;  // per request
    GrantCapabilities caps;
    std::string caps_error;  // why the capabilities are unknown
    bool busy = false;
    GrantResult current;
    std::vector<GrantResult> history;  // finished requests, newest first (at most kGrantHistoryMax)
    GrantBatchReport batch;            // the last submit/submit_batch
    std::optional<ItemGrantRequest> last_request;  // the last request actually sent ("Repeat Last Grant")
    std::string link_code;             // to show "/kt_link CODE" when the server says not linked
    std::string character;             // this session's -KcdMp_name (may be empty)
};

// Told about every finished request, on the worker / main thread (never the UI thread).
using GrantResultFn = std::function<void(const GrantResult&)>;

// What the Item Browser talks to (UI thread). Implemented by MultiplayerItemGrantService.
class IItemGrantService {
public:
    virtual ~IItemGrantService() = default;
    virtual GrantServiceView view() const = 0;
    // Validates and queues (also while others are running); "" = accepted, otherwise why not.
    virtual std::string submit(ItemGrantRequest r) = 0;
    // A series: one grant per entry, sequentially, each with its own request id. Invalid entries are
    // reported as refused without being sent. "" = accepted.
    virtual std::string submit_batch(std::vector<ItemGrantRequest> requests) = 0;
    virtual void refresh_capabilities() = 0;
    // Drops the not-yet-sent entries of the current batch (the one in flight finishes normally).
    virtual void cancel_remaining() = 0;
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
