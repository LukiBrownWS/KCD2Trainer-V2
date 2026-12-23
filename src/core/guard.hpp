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

}  // namespace kt
