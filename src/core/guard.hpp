// The boundary between trainer code and a thread that belongs to the game (or that nothing else
// guards): an exception that leaves it would end the game's process.
#pragma once
#include <atomic>
#include <exception>
#include <string>
#include <utility>

#include "core/log.hpp"

namespace kt {

// False = `body` threw; the exception stops here. Each call site logs its first few failures only.
template <class F>
bool run_guarded(const char* what, F&& body) noexcept {
    static std::atomic<int> reported{0};
    const auto report = [&](const char* why) noexcept {
        try {
            if (reported.fetch_add(1) < 5) log::error(std::string(what) + ": exception stopped - " + why);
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
