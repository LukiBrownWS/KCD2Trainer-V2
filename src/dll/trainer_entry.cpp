#include "dll/trainer_entry.hpp"

#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>

#include "core/log.hpp"
#include "core/paths.hpp"
#include "data/data_source.hpp"
#include "data/link_code.hpp"
#include "data/mp_item_grant.hpp"
#include "data/mp_poller.hpp"
#include "data/mp_session.hpp"
#include "engine/attach_retry.hpp"
#include "engine/sp_item_grant.hpp"
#include "items/item_repository.hpp"
#include "items/item_sources.hpp"
#include "net/winhttp_client.hpp"
#include "dll/attach_summary.hpp"
#include "engine/game_engine.hpp"
#include "engine/player_state_poll.hpp"
#include "engine/tick_hook.hpp"
#include "features/registry.hpp"
#include "render/dx12_renderer.hpp"
#include "render/item_browser_panel.hpp"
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
// Stage 2B MP: built in InitializeTrainer() only when the session is a KCD:MP one (heap, never
// deleted - same lifetime reasoning as g_renderer below: a worker thread may still be inside an
// in-flight HTTP call when an explicit unload gives up waiting for it).
net::WinHttpClient* g_http = nullptr;
MultiplayerPoller* g_mp_poller = nullptr;
MultiplayerDataSource* g_mp_source = nullptr;
MultiplayerItemGrantService* g_grant = nullptr;  // Stage 5: KCD:MP "Add to inventory" (heap, never deleted)
std::atomic<bool> g_stop{false};
// Serialises the init thread's tick-hook install against UnloadTrainerHooksOnly(): unload sets
// g_stop under this lock, install checks g_stop under it, so a hook can never be installed after
// unload has already removed hooks (review I5 TOCTOU).
std::mutex g_hook_install_mutex;
HANDLE g_mp_worker_done = nullptr;  // signalled when the MP worker's own code has finished
// Stage 3: the Item Browser's data (local files only - no GameEngine attach, same in SP and MP).
// Heap, never deleted (same lifetime reasoning as g_renderer).
items::ItemRepository* g_items = nullptr;
render::ItemBrowserPanel* g_item_browser = nullptr;
HANDLE g_items_worker_done = nullptr;
// A raw, heap-allocated pointer that is never deleted. Destroying it would run ~Dx12Renderer()'s GPU
// and ImGui teardown, which deadlocks under the loader lock during an explicit FreeLibrary (Task 9).
// On explicit unload, UnloadTrainerHooksOnly() removes the hooks and deliberately leaks this object.
// Process termination never reaches here (src/dll/entry.cpp skips teardown entirely in that case).
Dx12Renderer* g_renderer = nullptr;
FeatureRegistry g_registry;

// Single Player "Add to inventory" (heap, never deleted). Null in KCD:MP sessions.
SinglePlayerItemGrantService* g_sp_grant = nullptr;

// Runs once per frame on the game's real main thread, inside CharacterManager::Update, once
// tick_hook.hpp's main_tick_hook_install() has patched its vtable slot (see InitializeTrainer()
// below). Never touches the renderer or any ImGui state - only polls the player-state cache that
// draw_frame() later reads from a different thread (see dx12_renderer.cpp's
// player_state_source_ use, under state_mutex_).
void on_main_tick() {
    using namespace std::chrono;
    const double now_seconds = duration<double>(steady_clock::now().time_since_epoch()).count();
    g_player_state_poller.poll_if_due(now_seconds);
    if (g_sp_grant) g_sp_grant->on_main_tick(now_seconds);
}

// The multiplayer worker: the only place HTTP happens. Never the game's main thread, never an
// ImGui callback. Stops when g_stop is set (UnloadTrainerHooksOnly()). Known limit (latent: nothing
// in this project calls FreeLibrary on this DLL; process exit skips unload entirely): an explicit
// unload waits only a bounded time for this thread, and an in-flight WinHTTP call can outlast it
// (timeouts are per phase) - see docs/KNOWN_ISSUES.md.
DWORD WINAPI mp_worker(LPVOID) {
    using namespace std::chrono;
    while (!g_stop.load()) {
        const double now_seconds = duration<double>(steady_clock::now().time_since_epoch()).count();
        g_mp_poller->tick(now_seconds);
        if (g_grant) g_grant->tick(now_seconds);  // Stage 5: item grants share this worker (HTTP only here)
        Sleep(100);
    }
    // Signalled as the last thing this DLL's code does on this thread: waiting on this event
    // instead of the thread handle avoids waiting on thread exit (which needs the loader lock an
    // explicit FreeLibrary already holds).
    SetEvent(g_mp_worker_done);
    return 0;
}

// Stage 3: loads the item data (Tables.pak, localization, KCD:MP server mods) once, then writes
// queued exports until g_stop. Its own thread: never the game's threads, never an ImGui callback.
void items_worker_body();

DWORD WINAPI items_worker(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    // Exception barrier (review I1): an exception escaping a thread function calls std::terminate,
    // which would end the game. Item data includes untrusted server-mod files.
    try {
        items_worker_body();
    } catch (const std::exception& e) {
        g_items->fail(std::string("item loading stopped by an internal error: ") + e.what());
        log::error(std::string("items: worker exception - ") + e.what());
    } catch (...) {
        g_items->fail("item loading stopped by an unknown internal error");
        log::error("items: worker exception (unknown)");
    }
    SetEvent(g_items_worker_done);
    return 0;
}

void items_worker_body() {
    const items::ItemLoadPlan plan = items::discover_item_sources();
    log::info("items: loading (Tables.pak" + std::string(plan.loc_en.path.empty() ? "" : ", English_xml.pak") +
              (plan.loc_pl.path.empty() ? "" : ", Polish_xml.pak") + ", " + std::to_string(plan.mods.size()) +
              " KCD:MP server mod folder(s))");
    g_items->load(plan, items::file_pak_opener(), [] { return g_stop.load(); });
    const items::RepoStatus st = g_items->status();
    if (st.state == items::RepoState::Ready) {
        const auto snap = g_items->snapshot();
        log::info("items: " + st.message + "; " + std::to_string(snap ? snap->notes.size() : 0) + " data note(s)");
    } else {
        log::warn("items: item browser unavailable - " + st.message);
    }
    const items::ExportWriter writer = [](const std::string& name, const std::string& text, std::string& shown,
                                          std::string& why) {
        const std::wstring dir = paths::app_dir() + L"\\exports";
        CreateDirectoryW(dir.c_str(), nullptr);
        const std::wstring path = dir + L"\\" + std::wstring(name.begin(), name.end());  // name is ASCII by construction
        if (!paths::write_file_atomic(path, text)) {
            why = "cannot write the file (Windows error " + std::to_string(GetLastError()) + ")";
            return false;
        }
        shown = "%LOCALAPPDATA%\\KCD2Trainer-V2\\exports\\" + name;
        return true;
    };
    while (!g_stop.load()) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        // per-export barrier: a failed export must not switch the loaded browser to Failed
        try {
            if (g_items->process_exports(writer, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
                                         t.wMilliseconds))
                log::info("items: " + g_items->status().export_message);
        } catch (const std::exception& e) {
            g_items->report_export_error(std::string("export failed: internal error (") + e.what() + ")");
            log::error(std::string("items: export exception - ") + e.what());
        }
        Sleep(200);
    }
}

MpConfig load_mp_config() {
    const std::wstring path = paths::app_dir() + L"\\mp.ini";
    std::string text;
    if (!paths::read_file(path, text)) {
        paths::write_file_atomic(path, default_mp_ini_text());  // a commented template; configures nothing
        log::info("mp: no mp.ini yet - wrote a commented template (no companion configured)");
        return MpConfig{};
    }
    return parse_mp_config(text);
}

// Stage 2B MP: detection + (in KCD:MP) the server-side data layer. Returns the session it found.
SessionInfo start_session_layer() {
    const SessionInfo session = detect_session();
    // Privacy: the server address and the player's KCD:MP name are never logged - only whether
    // they were found.
    log::info(std::string("session: ") + to_string(session.mode) + " (KcdMp_client.dll loaded: " +
              (session.kcdmp_module_loaded ? "yes" : "no") + ", -KcdMp_connect address: " +
              (session.endpoint ? "present" : "absent") + ")");
    if (session.mode != GameMode::Multiplayer) return session;

    const MpConfig config = load_mp_config();
    log::info(std::string("mp: companion_port ") +
              (config.companion_port ? std::to_string(config.companion_port) : std::string("not set")) +
              "; the client's script system is NOT used in KCD:MP sessions (its Lua guard limits every "
              "client script and the server owns health/stamina)");
    std::string code = random_link_code();
    if (code.empty()) log::warn("mp: BCryptGenRandom failed - no link code, the companion cannot be linked");
    g_http = new net::WinHttpClient();
    g_mp_poller = new MultiplayerPoller(*g_http, session, config, code, [](const std::string& line) { log::info(line); });
    g_mp_source = new MultiplayerDataSource(g_mp_poller);
    // Stage 5: item grants through the same companion and link code. Bound to this session's server
    // and -KcdMp_name; unavailable (with the reason) when no companion is configured.
    g_grant = new MultiplayerItemGrantService(*g_http, session, config, code, [] { return random_request_id(); },
                                              [](const std::string& line) { log::info(line); });
    if (g_item_browser) g_item_browser->set_grant_service(g_grant);
    {
        const GrantServiceView gv = g_grant->view();
        log::info(std::string("grant: ") + (gv.available ? "item grants via the kt_grant companion are configured "
                                                           "(the server decides whether they are allowed)"
                                                         : "unavailable - " + gv.unavailable_reason));
    }
    g_mp_worker_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE worker = g_mp_worker_done ? CreateThread(nullptr, 0, mp_worker, nullptr, 0, nullptr) : nullptr;
    if (worker) {
        CloseHandle(worker);
        log::info("mp: worker started (server status every 10 s, companion every 1 s)");
    } else {
        log::error("mp: worker not started (" + std::to_string(GetLastError()) +
                   ") - the Multiplayer panel stays pending");
        if (g_mp_worker_done) CloseHandle(g_mp_worker_done);
        g_mp_worker_done = nullptr;  // nothing to wait for at unload
    }
    return session;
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

    // Stage 3: the Item Browser - starts loading right away on its own thread; needs no engine attach.
    g_items = new items::ItemRepository();
    g_item_browser = new render::ItemBrowserPanel(*g_items);
    g_items_worker_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (HANDLE t = g_items_worker_done ? CreateThread(nullptr, 0, items_worker, nullptr, 0, nullptr) : nullptr) {
        CloseHandle(t);
        if (g_renderer) g_renderer->set_item_browser(g_item_browser);
    } else {
        log::error("items: worker not started (" + std::to_string(GetLastError()) + ") - item browser unavailable");
        if (g_items_worker_done) CloseHandle(g_items_worker_done);
        g_items_worker_done = nullptr;
    }

    // Stage 2B MP: decide the session kind first and wire the renderer right away, so the panel
    // shows honest live statuses while the (possibly long) engine attach below is still retrying.
    const SessionInfo session = start_session_layer();
    const bool multiplayer = session.mode == GameMode::Multiplayer;
    if (g_renderer) {
        if (multiplayer && g_mp_source) g_renderer->set_multiplayer_source(g_mp_source);
        else g_renderer->set_player_state_source(&g_sp_source);
    }

    // Stage 2B: find WHGame.dll/gEnv/the engine vtables. Root cause of the 2026-12-22 MP failure
    // (docs/KNOWN_ISSUES.md): gEnv's script-system/console members are only populated ~25 s after
    // injection under KCD:MP (~11 s in single player), while the old budget was 5 x 200 ms. Now a
    // bounded 1 s retry for up to kAttachAttempts seconds on this init thread, logging only when
    // the reason changes. In multiplayer the attach is a read-only diagnostic only: no tick hook,
    // no client Lua (see start_session_layer()).
    bool engine_attached = false;
    bool tick_hook_installed = false;
    if (!multiplayer) {
        g_sp_grant = new SinglePlayerItemGrantService(
            g_engine, [] { return detect_session().mode == GameMode::SinglePlayer; },
            [] {
                return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
            },
            [](const std::string& line) { log::info(line); });
        if (g_item_browser) g_item_browser->set_grant_service(g_sp_grant);
    }
    {
        constexpr int kAttachAttempts = 180;
        constexpr DWORD kAttachRetryDelayMs = 1000;
        const RetryResult r = run_bounded_retry(
            kAttachAttempts, [](std::string& why) { return g_engine.attach(why); },
            [] { Sleep(kAttachRetryDelayMs); }, [] { return g_stop.load(); },
            [](int attempt, const std::string& why) {
                log::info("GameEngine: attach attempt " + std::to_string(attempt) + " not ready - " + why +
                          " (retrying every 1 s, up to " + std::to_string(kAttachAttempts) + " s)");
            });
        if (r.succeeded) {
            engine_attached = true;
            log::info("GameEngine: attach() succeeded on attempt " + std::to_string(r.attempts) + " (~" +
                      std::to_string(r.attempts - 1) + " s after the first try)");
        } else {
            log::warn("GameEngine: attach() gave up after " + std::to_string(r.attempts) + " attempts" +
                      (r.stopped ? " (unload requested)" : "") + " - " + r.last_why +
                      (multiplayer ? "" : " (player.state_panel will report Unavailable for this session)"));
        }
        if (engine_attached && multiplayer) {
            log::info("GameEngine: multiplayer session - attach kept as a read-only diagnostic; the "
                      "CharacterManager::Update tick hook and client-side Lua polling are not installed");
        } else if (engine_attached) {
            // Review I4: the session was classified at injection; KcdMp_client.dll might have
            // loaded since. Re-check right before installing anything that leads to client Lua -
            // in a KCD:MP session the client's script system is never used (DECISIONS.md D7).
            const SessionInfo now_session = detect_session();
            std::lock_guard<std::mutex> lock(g_hook_install_mutex);
            if (g_stop.load()) {
                log::info("tick_hook: not installed - unload already requested");
            } else if (now_session.mode == GameMode::Multiplayer) {
                log::warn("tick_hook: not installed - the session now looks like KCD:MP (KcdMp_client.dll "
                          "loaded after injection); client-side Lua stays off");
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
    }

    if (g_sp_grant) {
        g_sp_grant->set_unavailable(tick_hook_installed ? ""
                                                        : "the game engine hook is not installed - see trainer.log");
        log::info(std::string("grant(sp): Add to inventory ") + (tick_hook_installed ? "ready" : "unavailable"));
    }

    AttachSummary summary;
    summary.game_mode = to_string(session.mode);
    summary.engine_found = multiplayer ? engine_attached : (engine_attached && tick_hook_installed);
    if (multiplayer) summary.engine_note = "diagnostic only in multiplayer: no tick hook, no client Lua";
    summary.feature_count = g_registry.all().size();
    summary.implemented_count = g_registry.count(FeatureStatus::Implemented);
    summary.tested_count = g_registry.count(FeatureStatus::Tested);
    summary.real_game_verified_count = g_registry.count(FeatureStatus::RealGameVerified);
    summary.unavailable_count = g_registry.count(FeatureStatus::Unavailable);
    summary.not_implemented_count = g_registry.count(FeatureStatus::NotImplemented);
    summary.data_source_status =
        multiplayer && g_mp_source ? g_mp_source->status() : g_sp_source.status();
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
    {
        // ends the engine-attach retry and the MP worker; under the lock so the init thread can
        // no longer install the tick hook after this point (review I5)
        std::lock_guard<std::mutex> lock(g_hook_install_mutex);
        g_stop.store(true);
    }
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
    // Stage 2B MP: bounded wait for the worker to leave this DLL's code. NOT a guarantee: WinHTTP
    // timeouts are per phase, so an in-flight call can outlast 5 s, and the init thread (attach
    // retry) is not joined either. Latent only - nothing calls FreeLibrary on this DLL today and
    // process exit skips this function (docs/KNOWN_ISSUES.md).
    if (g_items_worker_done && WaitForSingleObject(g_items_worker_done, 5000) != WAIT_OBJECT_0) {
        log::warn("items: worker did not stop within 5 s (still loading?); proceeding with the unload anyway");
    }
    if (g_mp_worker_done && WaitForSingleObject(g_mp_worker_done, 5000) != WAIT_OBJECT_0) {
        log::warn("mp: worker did not stop within 5 s; proceeding with the unload anyway");
    }
    log::info("KCD2Trainer-V2 detaching: hooks removed; GPU/ImGui state intentionally not released");
    log::close();
    if (g_mutex) {
        ReleaseMutex(g_mutex);
        CloseHandle(g_mutex);
        g_mutex = nullptr;
    }
}

}  // namespace kt
