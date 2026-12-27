// The stable contract the menu (Native UI) and the start-up summary read game data through: a data
// source reports whether it can actually serve requests right now, instead of a backend silently
// returning nothing. The providers live elsewhere and are swapped freely behind these interfaces:
// ScriptDataSource (engine/sp_data_source.hpp, the optional Lua provider) and
// MultiplayerDataSource (data/mp_data_source.hpp, the Multiplayer Integration). Pure: no I/O.
#pragma once
#include <string>

#include "contracts/multiplayer_state.hpp"

namespace kt {

enum class DataSourceStatus {
    Available,       // ready to serve requests
    Unavailable,     // was built, but cannot serve requests right now (e.g. not attached to a process)
    NotImplemented,  // the backend itself has not been built yet
};

// The player's live health/stamina, or the reason they are not known (never shown as zero).
struct PlayerState {
    bool available = false;
    double health = 0.0;
    double stamina = 0.0;
    std::string error;  // non-empty whenever available == false; empty whenever available == true
};

class IDataSource {
public:
    virtual ~IDataSource() = default;
    // STATE-1: the source's real, current state - not a constant. NotImplemented means nothing is wired up
    // (no provider at all); Available means the source can serve its data right now; Unavailable means it is
    // wired but cannot serve right now (no character loaded, the companion is down, ...), with the reason
    // below. The backends here implement one narrow capability (get_player_state()), so their status tracks
    // whether that capability is actually serving - never a hard-coded value regardless of the live state.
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

// A KCD:MP session's data source: also the session status and the companion's answers.
class IMultiplayerSource : public IDataSource {
public:
    virtual MultiplayerState get_multiplayer_state() const = 0;
};

}  // namespace kt
