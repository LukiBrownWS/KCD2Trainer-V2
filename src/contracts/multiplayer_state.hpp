// What the Multiplayer Integration publishes for the menu: the KCD:MP session's status and, when the
// optional companion answers, the player's own server-side values. Pure data - the parsers and the HTTP
// that fill it live in data/ (mp_status, mp_inventory, mp_poller); Native UI sees only this.
#pragma once
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace kt {

// KCD:MP's own documented status endpoint (server.toml `[server] http_status`). A key that is missing
// stays "unknown" (-1 / empty), never guessed.
struct ServerStatus {
    bool ok = false;
    std::string error;  // non-empty whenever !ok
    std::string name, level, gamemode, version, world_time;
    int protocol = -1;  // the server's network protocol number ("protocol" key, KCD:MP >= 0.52.0 reports it)
    int players = -1;
    int max_players = -1;
    long uptime_seconds = -1;
    std::vector<std::string> player_list;
    bool player_list_shape_unrecognised = false;
};

enum class VitalsOutcome { Ok, NotInWorld, NotLinked, RateLimited, ProtocolError };

struct VitalsReply {
    VitalsOutcome outcome = VitalsOutcome::ProtocolError;
    std::string detail;  // why, for ProtocolError
    bool in_world = false;
    bool dead = false;
    double health = 0.0, max_health = 0.0, stamina = 0.0, max_stamina = 0.0;
};

struct InventoryEntry {  // one stack
    std::string item;    // class GUID
    int amount = 0;
    int condition = -1;  // 0..100, -1 = the server did not say
    int quality = 0;     // 1..4, 0 = the server did not say
    bool worn = false;
    std::string name;    // the server's own name of a tagged item, else empty
};

struct OwnInventory {
    std::vector<InventoryEntry> entries;
    std::size_t total = 0;  // stacks on the server; more than entries.size() = the list was cut
};

enum class ProbeState { NotConfigured, Pending, Ok, Failed };

struct MultiplayerState {
    bool is_multiplayer = false;
    bool kcdmp_module_loaded = false;
    bool endpoint_known = false;
    // The KCD:MP client build in this process (file version of KcdMp_client.dll; empty = not loaded or no
    // readable version) and the protocol that release speaks (-1 = the trainer's release table has no entry).
    std::string client_version;
    int client_protocol = -1;

    ProbeState session_state = ProbeState::Pending;
    std::string session_reason;  // why, whenever session_state != Ok
    ServerStatus server;
    int self_listed = -1;  // 1 our -KcdMp_name is in playerList, 0 it is not, -1 cannot tell

    ProbeState vitals_state = ProbeState::Pending;
    std::string vitals_reason;  // why, whenever vitals_state != Ok
    // The code of the cause (contracts/companion_diagnosis: timeout, refused, bad_host, ...) when the companion
    // gave no usable answer; empty when it answered (even with a refusal) or was never asked.
    std::string vitals_cause;
    VitalsReply vitals;         // values meaningful only when vitals_state == Ok
    std::string link_code;  // sent as X-KT-Link so the companion recognises this trainer; never shown

    ProbeState inventory_state = ProbeState::Pending;
    std::string inventory_reason;                   // why, whenever inventory_state != Ok
    std::string inventory_cause;                    // as vitals_cause, for the inventory request
    std::shared_ptr<const OwnInventory> inventory;  // set only when inventory_state == Ok
};

}  // namespace kt
