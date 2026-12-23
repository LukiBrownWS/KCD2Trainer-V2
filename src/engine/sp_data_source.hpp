// Single Player's data source: wraps a PlayerStatePoller (the optional Lua provider) for
// get_player_state(). Everything else is honestly NotImplemented. `poller` may be null (e.g. in a test,
// or before the start-up wiring runs) - get_player_state() reports that explicitly rather than crashing.
#pragma once
#include <string>

#include "contracts/data_source.hpp"
#include "engine/player_state_poll.hpp"

namespace kt {

class SinglePlayerDataSource final : public IDataSource {
public:
    explicit SinglePlayerDataSource(const PlayerStatePoller* poller = nullptr) : poller_(poller) {}

    DataSourceStatus status() const override { return DataSourceStatus::NotImplemented; }
    std::string unavailable_reason() const override {
        return "native single-player data source not yet implemented (planned for Stage 4) - except "
               "get_player_state(), wired up in Stage 2B";
    }
    PlayerState get_player_state() const override {
        if (!poller_) return PlayerState{false, 0.0, 0.0, "player-state polling not wired up"};
        return poller_->snapshot();
    }

private:
    const PlayerStatePoller* poller_;
};

}  // namespace kt
