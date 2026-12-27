// INDEP-2: the per-frame tick runs several independent game modules (player-state poller, item grant,
// player features, game actions, ESP). Each must have its own exception boundary: one module throwing
// must not skip the others in the same frame, and its failure must be logged with that module's name,
// not swallowed. This is the small, testable unit the real on_main_tick() path is built from - the test
// drives the same run() the trainer does, not run_guarded() on its own.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/guard.hpp"

namespace kt {

// A fixed list of named per-frame steps. Build it once (add() each module), then call run(now) every
// frame. Each step runs under its own guard with its own suppression counter, so a throwing step neither
// stops the later steps this frame nor the same step next frame, and its failures are logged with its
// name (then suppressed per kGuardLogLimit) instead of flooding or vanishing.
class TickSequence {
public:
    using Step = std::function<void(double now)>;

    void add(std::string name, Step step) {
        steps_.push_back(std::make_unique<Entry>(std::move(name), std::move(step)));
    }

    void run(double now) {
        for (const auto& e : steps_)
            run_guarded_counted(e->name.c_str(), e->failures, [&] { e->step(now); });
    }

    std::size_t size() const { return steps_.size(); }

private:
    struct Entry {
        Entry(std::string n, Step s) : name(std::move(n)), step(std::move(s)) {}
        std::string name;
        Step step;
        std::atomic<int> failures{0};  // this module's own log budget - independent of every other module's
    };
    // unique_ptr: Entry holds a std::atomic, which is neither copyable nor movable.
    std::vector<std::unique_ptr<Entry>> steps_;
};

}  // namespace kt
