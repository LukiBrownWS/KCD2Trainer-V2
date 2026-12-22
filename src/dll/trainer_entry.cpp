#include "dll/trainer_entry.hpp"

#include <chrono>
#include <optional>
#include <string>

#include "core/log.hpp"
#include "core/paths.hpp"
#include "data/data_source.hpp"
#include "dll/attach_summary.hpp"
#include "engine/game_engine.hpp"
#include "engine/player_state_poll.hpp"
#include "engine/tick_hook.hpp"
#include "features/registry.hpp"
#include "render/dx12_renderer.hpp"
#include "render/liveness_diagnostic.hpp"
#include "render/renderer.hpp"

namespace kt {
namespace {

HANDLE g_mutex = nullptr;
// Stage 2B: declaration order matters here (all three live in this one translation unit, so this
// is plain initialization order, not the cross-TU static-init-order fiasco) - g_engine must exist
// before g_player_state_poller binds a reference to it, which must exist before g_sp_source is
// constructed holding a pointer to it.
GameEngine g_engine;
PlayerStatePoller g_player_state_poller(g_engine, /*poll_interval_seconds=*/0.5);
SinglePlayerDataSource g_sp_source(&g_player_state_poller);
MultiplayerDataSource g_mp_source;
// A raw, heap-allocated pointer that is never deleted. Destroying it would run ~Dx12Renderer()'s GPU
// and ImGui teardown, which deadlocks under the loader lock during an explicit FreeLibrary (Task 9).
// On explicit unload, UnloadTrainerHooksOnly() removes the hooks and deliberately leaks this object.
// Process termination never reaches here (src/dll/entry.cpp skips teardown entirely in that case).
Dx12Renderer* g_renderer = nullptr;
FeatureRegistry g_registry;

// Runs once per frame on the game's real main thread, inside CharacterManager::Update, once
// tick_hook.hpp's main_tick_hook_install() has patched its vtable slot (see InitializeTrainer()
// below). Never touches the renderer or any ImGui state - only polls the player-state cache that
// draw_frame() later reads from a different thread (see dx12_renderer.cpp's
// player_state_source_ use, under state_mutex_).
void on_main_tick() {
    using namespace std::chrono;
    const double now_seconds = duration<double>(steady_clock::now().time_since_epoch()).count();
    g_player_state_poller.poll_if_due(now_seconds);
}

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

    // Stage 2B: find WHGame.dll/gEnv/the engine vtables, then patch CharacterManager::Update's
    // vtable slot so on_main_tick() runs on the game's real main thread. Bounded retry (same
    // justification as try_install()'s loop above): WHGame.dll's own static data may not be fully
    // initialized in the first instant after injection. If this never succeeds within the process's
    // lifetime, player.state_panel honestly stays Unavailable - there is no later retry (see
    // docs/KNOWN_ISSUES.md); this is a deliberate scope limit for this first vertical slice, not a
    // silent failure: every step below is logged.
    bool engine_attached = false;
    bool tick_hook_installed = false;
    {
        constexpr int kAttachAttempts = 5;
        constexpr DWORD kAttachRetryDelayMs = 200;
        std::string why;
        for (int attempt = 1; attempt <= kAttachAttempts; ++attempt) {
            if (g_engine.attach(why)) {
                engine_attached = true;
                log::info("GameEngine: attach() succeeded on attempt " + std::to_string(attempt));
                break;
            }
            if (attempt < kAttachAttempts) Sleep(kAttachRetryDelayMs);
        }
        if (!engine_attached) {
            log::warn("GameEngine: attach() failed after " + std::to_string(kAttachAttempts) + " attempts - " + why +
                       " (player.state_panel will report Unavailable for this session)");
        } else {
            set_main_tick_callback(&on_main_tick);
            std::string hook_why;
            if (main_tick_hook_install(g_engine.image(), g_engine.vtables().character_manager,
                                        g_engine.character_manager_update(), hook_why)) {
                tick_hook_installed = true;
                log::info("tick_hook: CharacterManager::Update hooked - player-state polling active");
            } else {
                log::warn("tick_hook: main_tick_hook_install() failed - " + hook_why +
                           " (player.state_panel will report Unavailable for this session)");
            }
        }
    }
    // Stage 2B: wire the renderer to the SP data source regardless of whether the engine attached -
    // get_player_state() reports its own honest Unavailable reason either way (see
    // SinglePlayerDataSource::get_player_state() and PlayerStatePoller's "not polled yet" default).
    if (g_renderer) g_renderer->set_player_state_source(&g_sp_source);

    AttachSummary summary;
    summary.engine_found = engine_attached && tick_hook_installed;
    summary.feature_count = g_registry.all().size();
    summary.implemented_count = g_registry.count(FeatureStatus::Implemented);
    summary.tested_count = g_registry.count(FeatureStatus::Tested);
    summary.real_game_verified_count = g_registry.count(FeatureStatus::RealGameVerified);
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
    // Stage 2B: same safety-critical reasoning as the renderer's hooks just above - the game keeps
    // running after this unload, so a still-patched CharacterManager::Update slot would jump into
    // this DLL's now-unmapped trampoline on the game's very next frame. Independent review
    // (Important): a call already in flight on the game's main thread (e.g. mid-way through a Lua
    // exec_lua() round trip, which can take noticeably longer than a single frame) must be allowed
    // to finish naturally before the slot is restored and this DLL can be unloaded - same
    // begin_shutdown()-then-wait_for_quiescence()-then-remove() order as Dx12Renderer::
    // shutdown_hooks_only() above uses for the DXGI hook.
    main_tick_hook_begin_shutdown();
    if (!main_tick_hook_wait_for_quiescence(std::chrono::milliseconds(2000))) {
        log::warn("tick_hook: timed out after 2s waiting for an in-flight main-tick call to drain "
                   "before hook removal; proceeding anyway");
    }
    main_tick_hook_remove();
    log::info("KCD2Trainer-V2 detaching: hooks removed; GPU/ImGui state intentionally not released");
    log::close();
    if (g_mutex) {
        ReleaseMutex(g_mutex);
        CloseHandle(g_mutex);
        g_mutex = nullptr;
    }
}

}  // namespace kt
