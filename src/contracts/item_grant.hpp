// Item grant contract: what the Item Browser (UI) and every grant provider (Single Player Lua,
// KCD:MP companion) share. Pure types, validation and wording - no network, no Lua.
#pragma once
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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
    // Single Player only: whether the base game's Tables.pak defines this class. A class that exists only
    // in a KCD:MP server mod cannot be created by the game outside that server's session, so the SP grant
    // refuses it at once (naming the mod) instead of waiting out the confirm window (SPFIX-1). Defaults true:
    // a request whose origin is unknown is still attempted.
    bool base_game_known = true;
    std::string origin;  // the record's origin label ("Tables.pak" or "server mod <modid>"), for the message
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
    // ITEM-NET-1: the WinHTTP/Win32 error number behind a no-answer outcome (Unknown/NotDelivered), for
    // diagnosing a 0.54.0 session; 0 when a complete HTTP answer arrived or none was recorded.
    int transport_error_code = 0;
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
    std::string link;  // "address" (linked by the player's IP, D14) or "code"; empty from older companions
    bool admin = false, quality = false, health = false, unverified = false;
    int max_amount = 0, per_minute = 0, items_per_minute = 0;
    std::vector<std::string> categories;  // empty = every category
};

bool is_class_guid(std::string_view s);
// "" when the request is well-formed; otherwise the reason. What the server allows is the server's own
// answer, never decided here.
std::string validate_grant_request(const ItemGrantRequest& r, int max_amount = kGrantAbsoluteMaxAmount);
std::string describe_grant_result(const GrantResult& g);
// Why adding items needs the server operator: KCD:MP's documented server API (GivePlayerItem) is
// server-side only and a player's client has no call that adds an item, so a server without the
// operator's kt_grant cannot be given items by the trainer - and the trainer does not look for another way.
std::string grant_needs_operator_text();
// The grant's parameters (class, amount, quality, condition) as JSON for the clipboard - explicitly
// NOT a copy of an inventory item: the server recreates class, amount, condition and quality only.
std::string grant_parameters_text(const ItemGrantRequest& r);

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

}  // namespace kt
