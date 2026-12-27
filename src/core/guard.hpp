// The boundary between trainer code and a thread that belongs to the game (or that nothing else
// guards): an exception that leaves it would end the game's process.
#pragma once
#include <atomic>
#include <exception>
#include <string>
#include <utility>

#include "core/log.hpp"

namespace kt {

// How many failures a single counter logs in full before it says it is going quiet. The next failure
// after this many logs one "further exceptions suppressed" line; the rest are silent, so a module that
// throws every frame neither floods trainer.log nor disappears from it without a trace.
inline constexpr int kGuardLogLimit = 5;

// False = `body` threw; the exception stops here. `reported` is this guard's own failure counter: give a
// different one per module and each keeps its own independent log budget (INDEP-2). The first
// kGuardLogLimit failures are logged in full, then exactly one "suppressed" line, then silence.
template <class F>
bool run_guarded_counted(const char* what, std::atomic<int>& reported, F&& body) noexcept {
    const auto report = [&](const char* why) noexcept {
        try {
            const int n = reported.fetch_add(1);
            if (n < kGuardLogLimit) {
                log::error(std::string(what) + ": exception stopped - " + why);
            } else if (n == kGuardLogLimit) {
                log::error(std::string(what) + ": further exceptions suppressed (logged the first " +
                           std::to_string(kGuardLogLimit) + ")");
            }
        } catch (...) {
        }
    };
    try {
        std::forward<F>(body)();
        return true;
    } catch (const std::exception& e) {
        report(e.what());
    } catch (...) {
        report("unknown");
    }
    return false;
}

// False = `body` threw; the exception stops here. One shared per-call-site counter: convenient where a
// single logical site guards one kind of body (a worker loop). For several modules that must each keep a
// separate log budget, give each its own counter through run_guarded_counted().
template <class F>
bool run_guarded(const char* what, F&& body) noexcept {
    static std::atomic<int> reported{0};
    return run_guarded_counted(what, reported, std::forward<F>(body));
}

// Drawing that must not be resumed once anything of the renderer's failed half way: an ImGui frame left
// open or half rebuilt GPU objects. State changes (resize, swap chain) keep running after that.
class DrawLatch {
public:
    // Both return true exactly once: when this call has just switched drawing off.
    template <class F>
    bool draw(const char* what, F&& body) noexcept {
        return !failed_.load(std::memory_order_acquire) && state(what, std::forward<F>(body));
    }
    template <class F>
    bool state(const char* what, F&& body) noexcept {
        return !run_guarded(what, std::forward<F>(body)) && !failed_.exchange(true, std::memory_order_acq_rel);
    }

private:
    std::atomic<bool> failed_{false};
};

}  // namespace kt
