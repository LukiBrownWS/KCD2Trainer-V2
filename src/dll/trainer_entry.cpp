#include "dll/trainer_entry.hpp"

#include <chrono>
#include <optional>
#include <string>

#include "core/log.hpp"
#include "core/paths.hpp"
#include "data/data_source.hpp"
#include "dll/attach_summary.hpp"
#include "features/registry.hpp"
#include "render/dx12_renderer.hpp"
#include "render/liveness_diagnostic.hpp"
#include "render/renderer.hpp"

namespace kt {
namespace {

HANDLE g_mutex = nullptr;
SinglePlayerDataSource g_sp_source;
MultiplayerDataSource g_mp_source;
// std::optional, not a bare Dx12Renderer, so ShutdownTrainer() can force ~Dx12Renderer() to run
// explicitly (g_renderer.reset()) at the exact point in ShutdownTrainer() the quiescent-shutdown
// sequence requires, rather than relying on this global's static-destructor timing - which would
// run only after FreeLibraryAndExitThread, too late to guarantee no dx12_hook trampoline is
// mid-execution when this function's own log::close()/mutex cleanup runs (see the comment that
// used to live on this line, now resolved below in ShutdownTrainer()).
std::optional<Dx12Renderer> g_renderer;
FeatureRegistry g_registry;

}  // namespace

void InitializeTrainer(HMODULE module) {
    // One trainer per process: a second injection (e.g. a retried loader attempt) backs out instead
    // of running twice.
    const std::wstring mutex_name = L"Local\\KCD2Trainer-V2.Dll." + std::to_wstring(GetCurrentProcessId());
    g_mutex = CreateMutexW(nullptr, TRUE, mutex_name.c_str());
    if (!g_mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (g_mutex) CloseHandle(g_mutex);
        g_mutex = nullptr;
        FreeLibraryAndExitThread(module, 0);
        return;  // unreachable: FreeLibraryAndExitThread does not return
    }

    paths::ensure_dirs();
    log::open(paths::logs_dir() + L"\\trainer.log");
    log::info("KCD2Trainer-V2 attaching");

    g_registry = build_default_registry();

    // Task 7: construct the real Dx12Renderer and install it. Unlike an earlier draft of this
    // plan, try_install() does not need to wait for the *game's* own swap chain - install() only
    // depends on our own throwaway device/factory/window/swap-chain creation succeeding, which
    // only fails if d3d12.dll/dxgi.dll are not yet loaded into this process or no GPU adapter is
    // available at this exact moment. Retry up to 5 times on a 200ms sleep (1s total) on this same
    // init thread (already off the loader lock - see src/dll/entry.cpp) to cover that narrow race.
    g_renderer.emplace();
    constexpr int kInstallAttempts = 5;
    constexpr DWORD kInstallRetryDelayMs = 200;
    bool install_ok = false;
    for (int attempt = 1; attempt <= kInstallAttempts; ++attempt) {
        if (g_renderer->try_install()) {
            install_ok = true;
            log::info("Dx12Renderer: try_install() succeeded on attempt " + std::to_string(attempt));
            break;
        }
        if (attempt < kInstallAttempts) {
            Sleep(kInstallRetryDelayMs);
        }
    }
    if (!install_ok) {
        log::warn("Dx12Renderer: try_install() failed after " + std::to_string(kInstallAttempts) +
                   " attempts - " + g_renderer->unavailable_reason());
    } else {
        // Cross-instance liveness diagnostic (plan's "Verifying the vtable-sharing assumption",
        // check #2): read-only, one-shot, logs once in 10s whether a real (non-dummy) SwapChain
        // was ever observed - turns a silently-stuck NotImplemented status into a named diagnosis
        // instead of leaving it unexplained.
        kt::render::start_liveness_diagnostic(std::chrono::seconds(10));
    }

    AttachSummary summary;
    summary.engine_found = false;  // Stage 1 does not discover a real engine process: no hook is installed yet
    summary.feature_count = g_registry.all().size();
    summary.implemented_count = g_registry.count(FeatureStatus::Implemented);
    summary.tested_count = g_registry.count(FeatureStatus::Tested);
    summary.unavailable_count = g_registry.count(FeatureStatus::Unavailable);
    summary.not_implemented_count = g_registry.count(FeatureStatus::NotImplemented);
    summary.data_source_status = g_sp_source.status();  // SP and MP stubs agree: both NotImplemented
    summary.renderer_status = g_renderer->status();

    log::info(build_attach_summary(summary));
}

void ShutdownTrainer() {
    // Quiescent renderer/hook teardown (Stage 2A Task 6, correction point 6), BEFORE the
    // "detaching" log line below: g_renderer's destructor (src/render/dx12_renderer.cpp) already
    // implements the full required sequence in order - remove_win32_input() ->
    // kt::render::begin_shutdown() -> kt::render::wait_for_quiescence() (bounded, logs a warning and
    // proceeds on timeout, never an unbounded wait) -> the renderer's own GPU fence wait -> ImGui
    // shutdown -> ImGui::DestroyContext() -> kt::render::remove(). g_renderer is a
    // std::optional<Dx12Renderer> specifically so this reset() can force that destructor to run
    // right here, explicitly, rather than relying on static/global destructor timing - which would
    // run only after FreeLibraryAndExitThread, too late to guarantee no trampoline is mid-execution
    // when this function's own log::close()/mutex cleanup below runs.
    g_renderer.reset();
    log::info("KCD2Trainer-V2 detaching");
    log::close();
    if (g_mutex) {
        ReleaseMutex(g_mutex);
        CloseHandle(g_mutex);
        g_mutex = nullptr;
    }
}

}  // namespace kt
