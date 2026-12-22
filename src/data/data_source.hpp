// The stable contract later stages build native feature backends against: a data source reports
// whether it can actually serve requests right now, instead of a backend silently returning nothing.
// Native Core (and the Feature Registry) must not be coupled to any one backend - this interface is
// what lets SinglePlayerDataSource, MultiplayerDataSource, or a later third kind, be swapped freely.
#pragma once
#include <string>

#include "engine/player_state.hpp"
#include "engine/player_state_poll.hpp"

namespace kt {

enum class DataSourceStatus {
    Available,       // ready to serve requests
    Unavailable,     // was built, but cannot serve requests right now (e.g. not attached to a process)
    NotImplemented,  // the backend itself has not been built yet
};

class IDataSource {
public:
    virtual ~IDataSource() = default;
    // Describes the backend AS A WHOLE - most of its surface (inventory, world, combat, ...) may
    // still be NotImplemented even once one narrow capability below (get_player_state()) works;
    // this does not flip to Available just because one capability does.
    virtual DataSourceStatus status() const = 0;
    // Non-empty whenever status() != Available.
    virtual std::string unavailable_reason() const = 0;

    // The player's live health/stamina. Independently gated from status() above - a data source
    // can report this correctly (PlayerState::available) while status() still says NotImplemented
    // for the rest of its contract. Default: no implementation for this capability at all.
    virtual PlayerState get_player_state() const {
        return PlayerState{false, 0.0, 0.0, "this data source has no player-state implementation"};
    }
};

// Stage 2B (2026-12-22): wraps a PlayerStatePoller for get_player_state() - the first real
// capability this class has. Everything else is still the Stage 1 stub: honestly NotImplemented.
// `poller` may be null (e.g. in a test, or before Stage 2B's wiring runs) - get_player_state()
// reports that explicitly rather than crashing.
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

// Stage 1 stub: honestly NotImplemented. A real implementation talks to KCD:MP's documented,
// server-authoritative gamemode API rather than any client-side script-guard bypass.
class MultiplayerDataSource final : public IDataSource {
public:
    DataSourceStatus status() const override { return DataSourceStatus::NotImplemented; }
    std::string unavailable_reason() const override {
        return "native multiplayer data source not yet implemented (planned for Stage 4/6, via "
               "KCD:MP's documented server-authoritative gamemode API)";
    }
};

}  // namespace kt
