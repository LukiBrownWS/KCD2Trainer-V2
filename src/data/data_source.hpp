// The stable contract later stages build native feature backends against: a data source reports
// whether it can actually serve requests right now, instead of a backend silently returning nothing.
// Native Core (and the Feature Registry) must not be coupled to any one backend - this interface is
// what lets SinglePlayerDataSource, MultiplayerDataSource, or a later third kind, be swapped freely.
#pragma once
#include <string>

#include "engine/player_state.hpp"
#include "engine/player_state_poll.hpp"
#include "data/mp_poller.hpp"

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

// Stage 2B MP (2026-12-22): wraps a MultiplayerPoller. Like SinglePlayerDataSource, the backend as
// a whole stays NotImplemented (inventory, world, ... are not built); the narrow capabilities
// below are real. Sources are documented and server-authoritative only: KCD:MP's http_status and
// the server operator's kt_vitals companion - never the client's script system or game memory
// (KCD:MP's Lua guard limits every client script; the server owns health and stamina).
class MultiplayerDataSource final : public IDataSource {
public:
    explicit MultiplayerDataSource(const MultiplayerPoller* poller = nullptr) : poller_(poller) {}

    DataSourceStatus status() const override { return DataSourceStatus::NotImplemented; }
    std::string unavailable_reason() const override {
        return "native multiplayer data source not yet implemented beyond the session status and the "
               "kt_vitals companion's own health/stamina (Stage 2B MP)";
    }
    // The player's own server-authoritative health/stamina, or the honest reason it is unavailable.
    PlayerState get_player_state() const override {
        if (!poller_) return PlayerState{false, 0.0, 0.0, "multiplayer polling not wired up"};
        const MultiplayerState s = poller_->snapshot();
        if (s.vitals_state != ProbeState::Ok) return PlayerState{false, 0.0, 0.0, s.vitals_reason};
        return PlayerState{true, s.vitals.health, s.vitals.stamina, ""};
    }
    MultiplayerState get_multiplayer_state() const {
        return poller_ ? poller_->snapshot() : MultiplayerState{};
    }

private:
    const MultiplayerPoller* poller_;
};

}  // namespace kt
