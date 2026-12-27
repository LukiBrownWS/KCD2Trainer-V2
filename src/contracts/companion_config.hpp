// Where the optional KCD:MP companion is and how often it is asked - the part of the multiplayer
// configuration that the settings (Native Core) and the menu (Native UI) need, without the network
// code that uses it (data/mp_poller, Multiplayer Integration). Pure: no I/O.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace kt {

struct MpConfig {
    std::uint16_t companion_port = 0;  // 0 = no companion (the settings' default is kDefaultCompanionPort)
    std::string companion_host;        // empty = no companion (CLIENT-1: opt-in only, no server-address fallback)
    double status_interval_seconds = 10.0;
    double vitals_interval_seconds = 1.0;
    double inventory_interval_seconds = 5.0;
    double unsupported_backoff_seconds = 60.0;  // a companion without the inventory route
    // A companion that gave no answer is asked again after failure_backoff_seconds, then twice as long each time,
    // never longer than failure_backoff_max_seconds (contracts/companion_backoff); the first answer ends it.
    double failure_backoff_seconds = 5.0;
    double failure_backoff_max_seconds = 60.0;
    int timeout_ms = 3000;
};

constexpr std::uint16_t kDefaultCompanionPort = 27880;  // kt_vitals' own default

// The older mp.ini (before settings.json) -> MpConfig. Invalid values are dropped (left unset).
MpConfig parse_mp_config(std::string_view text);
bool valid_companion_host(std::string_view host);

}  // namespace kt
