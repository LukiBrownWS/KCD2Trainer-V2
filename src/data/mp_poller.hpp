// The multiplayer data layer's worker-side half. tick() is called from the trainer's own MP
// worker thread (never the game's main thread, never an ImGui callback); it performs whichever
// HTTP reads are due and publishes one MultiplayerState snapshot under a mutex for the renderer.
// Sources, both documented and server-authoritative:
//  - session: KCD:MP's own http_status JSON on the server's port over TCP;
//  - vitals:  the server operator's kt_vitals companion (GetPlayerHealth/Stamina of the linked pid);
//  - inventory: the same companion (GetPlayerInventory of the linked pid), only while the UI shows it.
// Nothing here touches game memory or the client's Lua state.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

#include "data/mp_inventory.hpp"
#include "data/mp_session.hpp"
#include "data/mp_status.hpp"
#include "net/http_client.hpp"

namespace kt {

struct MpConfig {
    std::uint16_t companion_port = 0;  // 0 = no companion (the settings' default is kDefaultCompanionPort)
    std::string companion_host;        // empty = the KCD:MP server's own host
    double status_interval_seconds = 10.0;
    double vitals_interval_seconds = 1.0;
    double inventory_interval_seconds = 5.0;
    double unsupported_backoff_seconds = 60.0;  // a companion without the inventory route
    double failure_backoff_seconds = 5.0;
    int timeout_ms = 3000;
};

constexpr std::uint16_t kDefaultCompanionPort = 27880;  // kt_vitals' own default

// The older mp.ini (before settings.json) -> MpConfig. Invalid values are dropped (left unset).
MpConfig parse_mp_config(std::string_view text);
bool valid_companion_host(std::string_view host);

// Where the server operator's companion is, or why there is none to ask.
struct CompanionTarget {
    std::string host;
    std::uint16_t port = 0;
    std::string unavailable;  // empty = usable
};
CompanionTarget resolve_companion(const SessionInfo& session, const MpConfig& config, const std::string& link_code);

// Why nothing can be asked of the companion, for the player: what is missing and where.
std::string companion_silent_text(std::uint16_t port, const net::HttpResponse& resp);

enum class ProbeState { NotConfigured, Pending, Ok, Failed };

struct MultiplayerState {
    bool is_multiplayer = false;
    bool kcdmp_module_loaded = false;
    bool endpoint_known = false;

    ProbeState session_state = ProbeState::Pending;
    std::string session_reason;  // why, whenever session_state != Ok
    ServerStatus server;
    int self_listed = -1;  // 1 our -KcdMp_name is in playerList, 0 it is not, -1 cannot tell

    ProbeState vitals_state = ProbeState::Pending;
    std::string vitals_reason;  // why, whenever vitals_state != Ok
    VitalsReply vitals;         // values meaningful only when vitals_state == Ok
    std::string link_code;

    ProbeState inventory_state = ProbeState::Pending;
    std::string inventory_reason;                   // why, whenever inventory_state != Ok
    std::shared_ptr<const OwnInventory> inventory;  // set only when inventory_state == Ok
};

class MultiplayerPoller {
public:
    using LogFn = std::function<void(const std::string&)>;
    MultiplayerPoller(net::IHttpClient& http, SessionInfo session, MpConfig config, std::string link_code,
                      LogFn log = nullptr);

    void tick(double now_seconds);
    MultiplayerState snapshot() const;
    void set_companion(const MpConfig& config);  // any thread; used from the next tick on
    void want_inventory() { inventory_wanted_.store(true); }  // any thread, every frame the UI shows it

private:
    void poll_status();
    void poll_vitals(double now_seconds);
    void poll_inventory(double now_seconds);
    void publish_change(const char* channel, ProbeState state, const std::string& reason, std::string& last);

    net::IHttpClient& http_;
    const SessionInfo session_;
    const MpConfig config_;  // intervals and timeout; the companion's address is target_
    LogFn log_;

    bool started_ = false;
    double next_status_ = 0.0;
    double next_vitals_ = 0.0;
    double next_inventory_ = 0.0;
    std::atomic<bool> inventory_wanted_{false};
    std::string last_status_log_, last_vitals_log_, last_inventory_log_;

    mutable std::mutex mutex_;
    CompanionTarget target_;
    unsigned target_generation_ = 0;  // set_companion() calls: an answer to an older one is dropped
    MultiplayerState state_;
    bool inventory_mirrors_vitals_ = true;  // inventory_state repeats the vitals probe's failure, no answer of its own
};

}  // namespace kt
