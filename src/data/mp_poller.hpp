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

#include "contracts/companion_config.hpp"
#include "data/mp_inventory.hpp"
#include "data/mp_session.hpp"
#include "data/mp_status.hpp"
#include "net/http_client.hpp"

namespace kt {

// Where the server operator's companion is, or why there is none to ask.
struct CompanionTarget {
    std::string host;
    std::uint16_t port = 0;
    std::string unavailable;  // empty = usable
};
CompanionTarget resolve_companion(const SessionInfo& session, const MpConfig& config, const std::string& link_code);

// Why nothing can be asked of the companion, for the player: what is missing and where.
std::string companion_silent_text(std::uint16_t port, const net::HttpResponse& resp);

class MultiplayerPoller {
public:
    using LogFn = std::function<void(const std::string&)>;
    MultiplayerPoller(net::IHttpClient& http, SessionInfo session, MpConfig config, std::string link_code,
                      LogFn log = nullptr);

    void tick(double now_seconds);
    MultiplayerState snapshot() const;
    void set_companion(const MpConfig& config);  // any thread; used from the next tick on
    void want_inventory() { inventory_wanted_.store(true); }  // any thread, every frame the UI shows it
    // KcdMp_client.dll can be mapped after the session was classified (-KcdMp_connect is on the command line from
    // the start). While the client build is unknown, tick() asks this at most every 5 seconds and publishes the
    // module state and version it returns (detect_session in the trainer). Set before the first tick.
    void set_client_probe(std::function<SessionInfo()> probe) { client_probe_ = std::move(probe); }

private:
    void refresh_client(double now_seconds);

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
    double next_client_probe_ = 0.0;
    std::function<SessionInfo()> client_probe_;
    std::atomic<bool> inventory_wanted_{false};
    std::string last_status_log_, last_vitals_log_, last_inventory_log_;

    mutable std::mutex mutex_;
    CompanionTarget target_;
    unsigned target_generation_ = 0;  // set_companion() calls: an answer to an older one is dropped
    unsigned scheduled_generation_ = 0;  // worker thread only: the target the next_* times belong to
    MultiplayerState state_;
    bool inventory_mirrors_vitals_ = true;  // inventory_state repeats the vitals probe's failure, no answer of its own
};

}  // namespace kt
