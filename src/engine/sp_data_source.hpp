// Single Player's data source: wraps a PlayerStatePoller (the optional Lua provider) for
// get_player_state(). `poller` may be null (e.g. in a test, or before the start-up wiring runs) - then the
// source is NotImplemented (nothing is wired up). STATE-1: once a poller is wired, status() tracks whether
// the player state is actually being served right now, instead of a constant NotImplemented.
#pragma once
#include <string>

#include "contracts/data_source.hpp"
#include "engine/player_state_poll.hpp"

namespace kt {

class ScriptDataSource final : public IDataSource {
public:
    explicit ScriptDataSource(const PlayerStatePoller* poller = nullptr) : poller_(poller) {}

    DataSourceStatus status() const override {
        if (!poller_) return DataSourceStatus::NotImplemented;  // no provider wired up at all
        return poller_->snapshot().available ? DataSourceStatus::Available : DataSourceStatus::Unavailable;
    }
    std::string unavailable_reason() const override {
        if (!poller_)
            return "native single-player data source not wired up (no player-state poller; the rest is "
                   "planned for Stage 4)";
        const PlayerState s = poller_->snapshot();
        return s.available ? std::string() : s.error;
    }
    PlayerState get_player_state() const override {
        if (!poller_) return PlayerState{false, 0.0, 0.0, "player-state polling not wired up"};
        return poller_->snapshot();
    }

private:
    const PlayerStatePoller* poller_;
};

}  // namespace kt
