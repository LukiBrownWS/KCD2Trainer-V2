#include "render/liveness_diagnostic.hpp"

#include "core/log.hpp"
#include "render/dx12_hook.hpp"

#include <cstdio>
#include <memory>
#include <string>

#include <windows.h>

namespace kt::render {

namespace {

struct DiagnosticArgs {
    long long delay_seconds = 0;
};

DWORD WINAPI run_diagnostic(LPVOID param) {
    // Owns the heap allocation CreateThread's param was given below; freed on every exit path.
    std::unique_ptr<DiagnosticArgs> args(static_cast<DiagnosticArgs*>(param));
    const long long seconds = args->delay_seconds;

    // DWORD Sleep() takes milliseconds; a plain `seconds * 1000` is bounded well within DWORD range
    // for the single-digit-second delays this diagnostic is ever called with (Task 7: 10s).
    Sleep(static_cast<DWORD>(seconds * 1000));

    // Finding I2: two independently logged outcomes - "did our swap-chain-creation hook capture a
    // real queue/hwnd/swap-chain pairing" and "did an independent Present actually fire" - rather
    // than one combined flag that could make either one falsely stand in for the other.
    char buf[256];
    if (kt::render::saw_independent_swap_chain_creation()) {
        std::snprintf(buf, sizeof(buf),
                      "liveness diagnostic: independent swap-chain creation observed within %llds - "
                      "this hook captured a real queue/hwnd/swap-chain pairing to draw against",
                      seconds);
    } else {
        std::snprintf(buf, sizeof(buf),
                      "liveness diagnostic: no independent swap-chain creation observed after %llds - "
                      "this hook has not captured any real queue/hwnd/swap-chain pairing; the "
                      "renderer cannot draw even if Present itself is being intercepted",
                      seconds);
    }
    kt::log::info(buf);

    if (kt::render::saw_independent_present()) {
        std::snprintf(buf, sizeof(buf),
                      "liveness diagnostic: independent Present observed within %llds - "
                      "vtable-sharing hypothesis held for this build/driver",
                      seconds);
    } else {
        std::snprintf(buf, sizeof(buf),
                      "liveness diagnostic: no independent Present observed after %llds - hook "
                      "is installed but has not intercepted the real game; vtable sharing may not "
                      "hold for this build/driver",
                      seconds);
    }
    kt::log::info(buf);
    return 0;
}

}  // namespace

void start_liveness_diagnostic(std::chrono::seconds delay) {
    auto* args = new DiagnosticArgs{delay.count()};
    HANDLE t = CreateThread(nullptr, 0, run_diagnostic, args, 0, nullptr);
    if (!t) {
        // Thread creation itself failed: nothing to join/drain (no thread exists), so just log and
        // free what run_diagnostic would otherwise have owned - this is not a D3D12/ImGui touch.
        kt::log::warn("liveness diagnostic: failed to start background thread");
        delete args;
        return;
    }
    CloseHandle(t);  // fire-and-forget, same pattern as src/dll/entry.cpp's init_thread
}

}  // namespace kt::render
