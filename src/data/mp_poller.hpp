// The multiplayer data layer's worker-side half. tick() is called from the trainer's own MP
// worker thread (never the game's main thread, never an ImGui callback); it performs whichever
// HTTP reads are due and publishes one MultiplayerState snapshot under a mutex for the renderer.
// Sources, both documented and server-authoritative:
//  - session: KCD:MP's own http_status JSON on the server's port over TCP;
//  - vitals:  the server operator's kt_vitals companion (GetPlayerHealth/Stamina of the linked pid).
// Nothing here touches game memory or the client's Lua state.
#pragma once
#include <functional>
#include <mutex>
#include <string>
#include <string_view>

#include "data/mp_session.hpp"
#include "data/mp_status.hpp"
#include "net/http_client.hpp"

namespace kt {

struct MpConfig {
    std::uint16_t companion_port = 0;  // 0 = no companion configured
    std::string companion_host;        // empty = the KCD:MP server's own host
    double status_interval_seconds = 10.0;
    double vitals_interval_seconds = 1.0;
    double failure_backoff_seconds = 5.0;
    int timeout_ms = 3000;
};

// %LOCALAPPDATA%\KCD2Trainer-V2\mp.ini -> MpConfig. Invalid values are dropped (left unset).
MpConfig parse_mp_config(std::string_view text);
// The commented template written when mp.ini does not exist yet (configures nothing by itself).
std::string default_mp_ini_text();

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
};

class MultiplayerPoller {
public:
    using LogFn = std::function<void(const std::string&)>;
    MultiplayerPoller(net::IHttpClient& http, SessionInfo session, MpConfig config, std::string link_code,
                      LogFn log = nullptr);

    void tick(double now_seconds);
    MultiplayerState snapshot() const;

private:
    void poll_status();
    void poll_vitals(double now_seconds);
    void publish_change(const char* channel, ProbeState state, const std::string& reason, std::string& last);

    net::IHttpClient& http_;
    const SessionInfo session_;
    const MpConfig config_;
    LogFn log_;

    bool started_ = false;
    double next_status_ = 0.0;
    double next_vitals_ = 0.0;
    std::string last_status_log_, last_vitals_log_;

    mutable std::mutex mutex_;
    MultiplayerState state_;
};

}  // namespace kt
