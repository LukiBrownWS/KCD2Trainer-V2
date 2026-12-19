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
// A raw, heap-allocated pointer that is never deleted. Destroying it would run ~Dx12Renderer()'s GPU
// and ImGui teardown, which deadlocks under the loader lock during an explicit FreeLibrary (Task 9).
// On explicit unload, UnloadTrainerHooksOnly() removes the hooks and deliberately leaks this object.
// Process termination never reaches here (src/dll/entry.cpp skips teardown entirely in that case).
Dx12Renderer* g_renderer = nullptr;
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
    g_renderer = new Dx12Renderer();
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

void UnloadTrainerHooksOnly() {
    // Explicit FreeLibrary only (src/dll/entry.cpp). Removes the input subclass and the D3D12/DXGI
    // vtable hooks, bounded by wait_for_quiescence(), and nothing else. The hook removal is
    // safety-critical: the host game keeps running after the unload, so any still-patched vtable slot
    // would jump into unmapped memory on the next Present(). GPU/ImGui teardown is deliberately NOT
    // done: it deadlocks when run under the loader lock during FreeLibrary (Task 9, two failed
    // attempts). So g_renderer is never reset or deleted here and its GPU/ImGui state is leaked for
    // the remaining life of the process. No code in this project calls FreeLibrary on this DLL today.
    if (g_renderer) g_renderer->shutdown_hooks_only();
    log::info("KCD2Trainer-V2 detaching: hooks removed; GPU/ImGui state intentionally not released");
    log::close();
    if (g_mutex) {
        ReleaseMutex(g_mutex);
        CloseHandle(g_mutex);
        g_mutex = nullptr;
    }
}

}  // namespace kt
