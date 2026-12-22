// Bridges IScriptChannel to a thread-safe PlayerState cache. poll_if_due() must be called only
// from the game's main thread (tick_hook.hpp's callback); snapshot() may be called from any
// thread (the renderer's Present-thread draw callback reads it there) - the mutex is the only
// point of contact between the two, so no caller ever touches game memory or the script system
// directly from inside an ImGui draw callback (see docs/DECISIONS.md).
#pragma once
#include <mutex>

#include "engine/player_state.hpp"
#include "engine/script_channel.hpp"

namespace kt {

class PlayerStatePoller {
public:
    // `poll_interval_seconds`: how often poll_if_due() actually calls through `channel` once due.
    explicit PlayerStatePoller(IScriptChannel& channel, double poll_interval_seconds = 0.5)
        : channel_(channel), interval_(poll_interval_seconds) {}

    // `now_seconds` is injected (not read from a clock here) so the throttle is unit-testable
    // without a real timer. Always polls on the very first call (there is nothing cached yet).
    void poll_if_due(double now_seconds);

    PlayerState snapshot() const;

private:
    IScriptChannel& channel_;
    const double interval_;
    bool polled_once_ = false;
    double last_poll_seconds_ = 0.0;
    mutable std::mutex mutex_;
    // A reader before the first poll_if_due() call (or while the tick hook was never installed at
    // all) sees this, not a blank "(no reason given)".
    PlayerState latest_{false, 0.0, 0.0, "not polled yet"};
};

}  // namespace kt
