// A KCD:MP session's data source: wraps a MultiplayerPoller. The backend as a whole stays
// NotImplemented (inventory, world, ... are not built); the narrow capabilities below are real. Sources
// are documented and server-authoritative only: KCD:MP's http_status and the server operator's optional
// kt_vitals companion - never the client's script system or game memory (KCD:MP's Lua guard limits
// every client script; the server owns health and stamina).
#pragma once
#include <string>

#include "contracts/data_source.hpp"
#include "data/mp_poller.hpp"

namespace kt {

class MultiplayerDataSource final : public IMultiplayerSource {
public:
    explicit MultiplayerDataSource(const MultiplayerPoller* poller = nullptr) : poller_(poller) {}

    // STATE-1: the real state, not a constant. NotImplemented when nothing is wired; Available when the
    // kt_vitals companion is answering with this player's vitals; Unavailable (with the reason) otherwise.
    DataSourceStatus status() const override {
        if (!poller_) return DataSourceStatus::NotImplemented;
        return poller_->snapshot().vitals_state == ProbeState::Ok ? DataSourceStatus::Available
                                                                   : DataSourceStatus::Unavailable;
    }
    std::string unavailable_reason() const override {
        if (!poller_)
            return "native multiplayer data source not wired up (no poller; inventory/world beyond the "
                   "session status and kt_vitals are planned for later)";
        const MultiplayerState s = poller_->snapshot();
        return s.vitals_state == ProbeState::Ok ? std::string() : s.vitals_reason;
    }
    // The player's own server-authoritative health/stamina, or the honest reason it is unavailable.
    PlayerState get_player_state() const override {
        if (!poller_) return PlayerState{false, 0.0, 0.0, "multiplayer polling not wired up"};
        const MultiplayerState s = poller_->snapshot();
        if (s.vitals_state != ProbeState::Ok) return PlayerState{false, 0.0, 0.0, s.vitals_reason};
        return PlayerState{true, s.vitals.health, s.vitals.stamina, ""};
    }
    MultiplayerState get_multiplayer_state() const override {
        return poller_ ? poller_->snapshot() : MultiplayerState{};
    }

private:
    const MultiplayerPoller* poller_;
};

}  // namespace kt
