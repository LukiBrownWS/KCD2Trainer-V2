#include "dll/trainer_entry.hpp"

#include <atomic>
#include <shellapi.h>

#include <chrono>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>

#include "config/settings.hpp"
#include "config/store_flush.hpp"
#include "core/flush_loop.hpp"
#include "core/guard.hpp"
#include "core/log.hpp"
#include "core/paths.hpp"
#include "core/tick_gate.hpp"
#include "core/tick_sequence.hpp"
#include "engine/sp_data_source.hpp"
#include "data/mp_data_source.hpp"
#include "data/link_code.hpp"
#include "data/link_store.hpp"
#include "data/mp_item_grant.hpp"
#include "data/mp_poller.hpp"
#include "data/mp_session.hpp"
#include "data/session_watch.hpp"
#include "engine/esp_scan.hpp"
#include "engine/attach_retry.hpp"
#include "engine/player_features.hpp"
#include "engine/sp_game_actions.hpp"
#include "engine/sp_item_grant.hpp"
#include "items/item_repository.hpp"
#include "items/item_sources.hpp"
#include "net/winhttp_client.hpp"
#include "net/net_diagnostics.hpp"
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
PlayerStatePoller g_player_state_poller(g_engine, /*poll_interval_seconds=*/0.5,
                                        [] { return detect_session().mode == GameMode::Standalone; });
ScriptDataSource g_sp_source(&g_player_state_poller);
// Stage 2B MP: built in InitializeTrainer() only when the session is a KCD:MP one (heap, never
// deleted - same lifetime reasoning as g_renderer below: a worker thread may still be inside an
// in-flight HTTP call when an explicit unload gives up waiting for it).
net::WinHttpClient* g_http = nullptr;
// ITEM-NET-1: one network-diagnostics recorder shared by the poller and the grant service. Each service
// talks to the server through its own WinHttpClient wrapped in a DiagnosticsHttpClient that feeds this
// recorder - a single rolling log of the trainer's 0.54.0 HTTP traffic. Read-only observation: it adds no
// request and nothing branches on it. Heap, never deleted (it is referenced by the worker threads' clients).
net::NetDiagnostics* g_net_diag = nullptr;
net::DiagnosticsHttpClient* g_http_diag = nullptr;
net::DiagnosticsHttpClient* g_grant_http_diag = nullptr;
MultiplayerPoller* g_mp_poller = nullptr;
MultiplayerDataSource* g_mp_source = nullptr;
MultiplayerItemGrantService* g_grant = nullptr;  // Stage 5: KCD:MP "Add to inventory" (heap, never deleted)
std::atomic<bool> g_stop{false};
// INDEP-1: the one shared input the game features read, at use, to decide their own availability - true
// once the engine is attached and the per-frame tick hook is installed. Each feature holds a callback that
// reads this; there is no bulk switch that pushes a reason onto all of them, so one feature's own failure
// never disables another, and the renderer/menu/hotkeys never wait on it.
std::atomic<bool> g_runtime_ready{false};
// INDEP-2: the engine attach / tick-hook install gave up for good this session. Read at use by the game
// features so the menu reports a permanent "engine not found" instead of the temporary "not ready yet".
std::atomic<bool> g_runtime_failed{false};
TickGate g_sp_tick;  // closed when KCD:MP appears after a single-player start
// Serialises the init thread's tick-hook install against UnloadTrainerHooksOnly(): unload sets
// g_stop under this lock, install checks g_stop under it, so a hook can never be installed after
// unload has already removed hooks (review I5 TOCTOU).
std::mutex g_hook_install_mutex;
HANDLE g_mp_worker_done = nullptr;  // signalled when the MP worker's own code has finished
HANDLE g_grant_worker_done = nullptr;  // the same for the item-grant worker
// Stage 3: the Item Browser's data (local files only - no GameEngine attach, same in SP and MP).
// Heap, never deleted (same lifetime reasoning as g_renderer).
items::ItemRepository* g_items = nullptr;
render::ItemBrowserPanel* g_item_browser = nullptr;
HANDLE g_items_worker_done = nullptr;
HANDLE g_stores_worker_done = nullptr;  // INDEP-2: settings/history flush, on its own thread (not the item worker)
// A raw, heap-allocated pointer that is never deleted. Destroying it would run ~Dx12Renderer()'s GPU
// and ImGui teardown, which deadlocks under the loader lock during an explicit FreeLibrary (Task 9).
// On explicit unload, UnloadTrainerHooksOnly() removes the hooks and deliberately leaks this object.
// Process termination never reaches here (src/dll/entry.cpp skips teardown entirely in that case).
Dx12Renderer* g_renderer = nullptr;
FeatureRegistry g_registry;

// Single Player "Add to inventory" (heap, never deleted). Null in KCD:MP sessions (g_grant instead).
ScriptItemGrantService* g_sp_grant = nullptr;
// Same lifetime. In KCD:MP they exist only so the tabs can say why they are unavailable.
PlayerFeatures* g_player_features = nullptr;
ScriptGameActions* g_sp_actions = nullptr;

// One configuration and one history for both modes (heap, never deleted). Their files are read and
// written by the items worker only.
SettingsStore* g_settings = nullptr;
OperationHistory* g_history = nullptr;
LiveOptions* g_options = nullptr;  // the menu's options and key binds (heap, never deleted)
EspScanner* g_esp = nullptr;       // Single Player only; in KCD:MP it says why it does nothing
std::atomic<bool> g_panic_started{false};

double now_seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string local_time_text() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return buf;
}

void record_grant(const GrantResult& g) {
    g_history->add(g.state == GrantState::Granted ? HistoryResult::Ok
                   : g.state == GrantState::Unknown || g.state == GrantState::GrantedUnconfirmed ? HistoryResult::Unsure
                                                                                                 : HistoryResult::Failed,
                   describe_grant_result(g));
}
void record_action(const GameAction& a, const ActionNote& n) {
    g_history->add(n.outcome == ActionOutcome::Done   ? HistoryResult::Ok
                   : n.outcome == ActionOutcome::Sent ? HistoryResult::Unsure
                                                      : HistoryResult::Failed,
                   describe_action(a) + " – " + n.text);
}

// Runs once per frame on the game's real main thread, inside CharacterManager::Update, once
// tick_hook.hpp's main_tick_hook_install() has patched its vtable slot (see InitializeTrainer()
// below). Never touches the renderer or any ImGui state - only polls the player-state cache that
// draw_frame() later reads from a different thread (see dx12_renderer.cpp's
// player_state_source_ use, under state_mutex_).
void on_main_tick() {
    const auto pass = g_sp_tick.enter();
    if (!pass) return;
    // INDEP-2: each module runs under its own exception boundary with its own log budget, so one module
    // throwing neither skips the others in this frame nor floods trainer.log, and its failure is logged
    // with the module's name. Built once; this is the same run() the test_tick_sequence.cpp test drives.
    static TickSequence seq = [] {
        TickSequence s;
        s.add("tick: player state poller", [](double now) { g_player_state_poller.poll_if_due(now); });
        s.add("tick: item grant", [](double now) { if (g_sp_grant) g_sp_grant->on_main_tick(now); });
        s.add("tick: player features", [](double now) { if (g_player_features) g_player_features->on_main_tick(now); });
        s.add("tick: game actions", [](double now) { if (g_sp_actions) g_sp_actions->on_main_tick(now); });
        s.add("tick: esp", [](double now) { if (g_esp) g_esp->on_main_tick(now); });
        return s;
    }();
    seq.run(now_seconds());
}

// The multiplayer workers: the only places HTTP happens. Never the game's main thread, never an
// ImGui callback. Stops when g_stop is set (UnloadTrainerHooksOnly()). Known limit (latent: nothing
// in this project calls FreeLibrary on this DLL; process exit skips unload entirely): an explicit
// unload waits only a bounded time for this thread, and an in-flight WinHTTP call can outlast it
// (timeouts are per phase) - see docs/KNOWN_ISSUES.md.
// ITEM-NET-1: a compact summary of the trainer's HTTP traffic for the 0.54.0 test log. Throttled to at
// most once a minute, and only once new calls have been recorded since the last line, so it never floods
// the log. Read-only: it reports the recorder, it does not change what is sent.
void log_net_diagnostics_if_due(double now) {
    if (!g_net_diag) return;
    static double next_at = 0.0;
    static unsigned last_total = 0;
    const net::NetDiagnosticsSnapshot s = g_net_diag->snapshot();
    if (s.total == last_total || now < next_at) return;
    last_total = s.total;
    next_at = now + 60.0;
    std::string line = "net: diagnostics - " + std::to_string(s.total) + " calls, " + std::to_string(s.http_ok) +
                       " ok, " + std::to_string(s.http_error) + " http-error, " +
                       std::to_string(s.transport_failures) + " no-answer";
    if (s.last_round_trip_ms >= 0) line += ", last " + std::to_string(s.last_round_trip_ms) + " ms";
    if (s.transport_failures && s.last_error_code) line += ", last-err " + std::to_string(s.last_error_code);
    log::info(line);
    if (!s.recent.empty()) log::info(net::NetDiagnostics::format_line(s.recent.front()));
}

DWORD WINAPI mp_worker(LPVOID) {
    while (!g_stop.load()) {
        run_guarded("mp: worker", [] { g_mp_poller->tick(now_seconds()); });
        run_guarded("mp: net diagnostics", [] { log_net_diagnostics_if_due(now_seconds()); });
        Sleep(100);
    }
    // Signalled as the last thing this DLL's code does on this thread: waiting on this event
    // instead of the thread handle avoids waiting on thread exit (which needs the loader lock an
    // explicit FreeLibrary already holds).
    SetEvent(g_mp_worker_done);
    return 0;
}

// Item grants have a worker (and an HTTP client) of their own: a server that does not answer the status
// query blocks the poller for seconds, and every "Add to inventory" waited behind it.
DWORD WINAPI grant_worker(LPVOID) {
    while (!g_stop.load()) {
        run_guarded("grant: worker", [] { g_grant->tick(now_seconds()); });
        Sleep(50);
    }
    SetEvent(g_grant_worker_done);  // last, as in mp_worker
    return 0;
}

// False = not started (GetLastError()); `done` is then null, so the unload has nothing to wait for.
bool start_worker(LPTHREAD_START_ROUTINE fn, HANDLE& done) {
    done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!done) return false;
    if (HANDLE t = CreateThread(nullptr, 0, fn, nullptr, 0, nullptr)) {
        CloseHandle(t);
        return true;
    }
    const DWORD error = GetLastError();
    CloseHandle(done);
    done = nullptr;
    SetLastError(error);
    return false;
}

// The panic key: every function off, the game's own values back, then every hook removed. A thread of
// its own: the request comes from the Present thread, which the hook removal waits for. The DLL stays
// loaded without doing anything (FreeLibrary deadlocks, see UnloadTrainerHooksOnly()).
DWORD WINAPI panic_worker(LPVOID) {
    log::info("panic: switching every function off");
    if (g_esp) g_esp->set_unavailable("trainer jest wyładowywany");
    if (g_player_features) {
        g_player_features->all_off();
        for (int i = 0; i < 60 && !g_player_features->at_rest(); ++i) Sleep(50);
        if (!g_player_features->at_rest()) log::warn("panic: some game values were not put back within 3 s");
    }
    UnloadTrainerHooksOnly();
    return 0;
}
void start_panic() {
    if (g_panic_started.exchange(true)) return;
    if (HANDLE t = CreateThread(nullptr, 0, panic_worker, nullptr, 0, nullptr)) CloseHandle(t);
    else log::error("panic: thread not started (" + std::to_string(GetLastError()) + ")");
}

DWORD WINAPI open_logs_worker(LPVOID) {
    ShellExecuteW(nullptr, L"open", paths::logs_dir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return 0;
}

// What "repair everything" may replace: weapons and wearables of the catalogue, never quest items.
std::vector<RepairableItem> repairable_items() {
    std::vector<RepairableItem> out;
    const auto snap = g_items ? g_items->snapshot() : nullptr;
    if (!snap) return out;
    using C = items::ItemCategory;
    for (const items::ItemRecord& r : snap->db.records()) {
        const bool wears_out = r.category == C::MeleeWeapon || r.category == C::Shield || r.category == C::RangedWeapon ||
                               r.category == C::Armor || r.category == C::Clothing;
        if (wears_out && !r.quest && !r.dev) out.push_back({r.id, r.max_quality.value_or(1)});
    }
    return out;
}

// SP-2 ranged.infinite_ammo: the ammo item classes it keeps topped up - straight from the catalogue
// (ItemCategory::Ammo), never guessed. Empty until the item data has loaded.
std::vector<std::string> ammo_classes() {
    std::vector<std::string> out;
    const auto snap = g_items ? g_items->snapshot() : nullptr;
    if (!snap) return out;
    for (const items::ItemRecord& r : snap->db.records())
        if (r.category == items::ItemCategory::Ammo) out.push_back(r.id);
    return out;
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

void flush_stores() {
    // INDEP-3: the real save path is the shared kt::flush_both_stores unit (config/store_flush) - the one
    // the unit test exercises too. It flushes each store independently (one store's exception or failed
    // write does not block the other) and keeps a failed write dirty so a later tick retries it.
    flush_both_stores(*g_settings, *g_history);
}

// INDEP-2: settings, key binds and history are flushed on their own thread, decoupled from item loading.
// They used to be written only by the items worker, after (and only if) the item catalogue finished
// loading - so an exception while loading, or a slow/never-finishing load, meant nothing was saved for
// the rest of the session. This worker always runs (never the game's main thread, never a draw thread),
// flushes periodically, and flushes once more at unload. g_settings/g_history exist before it starts.
DWORD WINAPI stores_worker(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    run_until_stopped([] { return g_stop.load(); }, [] { run_guarded("stores: flush", flush_stores); },
                      [] { Sleep(200); });  // final flush at unload is inside run_until_stopped
    SetEvent(g_stores_worker_done);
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
    if (st.state == items::RepoState::Ready) {
        // icons are optional: a failure here must not take the loaded items away
        try {
            log::info("items: " + g_items->load_icons(plan, items::file_pak_opener(), [] { return g_stop.load(); }));
        } catch (const std::exception& e) {
            log::warn(std::string("items: icons not loaded - ") + e.what());
        }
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
    // INDEP-2: the settings/history flush lives in stores_worker now - it must not depend on the item
    // catalogue having loaded (or on this worker running at all), so it is deliberately not called here.
}

// Privacy: the server address and the player's KCD:MP name are never logged - only whether they
// were found.
void log_session(const std::string& what, const SessionInfo& session) {
    std::string client = session.kcdmp_module_loaded ? "yes" : "no";
    if (session.kcdmp_module_loaded) {
        // KCD:MP 0.54.0 migration (DECISIONS.md D16): which client build and protocol the session runs on.
        const auto protocol = kcdmp_protocol_for_version(session.client_version);
        client += session.client_version.empty() ? ", version unreadable" : ", version " + session.client_version;
        client += protocol ? ", protocol " + std::to_string(*protocol) : ", protocol unknown to the trainer";
    }
    log::info("session: " + what + to_string(session.mode) + " (KcdMp_client.dll loaded: " + client +
              ", -KcdMp_connect address: " + (session.endpoint ? "present" : "absent") + ")");
}

// Stage 2B MP: the server-side data layer and its workers. Init thread only, at most once.
void start_mp_services(const SessionInfo& session) {
    const MpConfig config = g_settings->get().mp_config();
    log::info(std::string("mp: companion_port ") +
              (config.companion_port ? std::to_string(config.companion_port) : std::string("not set")) +
              "; the client's script system is NOT used in KCD:MP sessions (its Lua guard limits every "
              "client script and the server owns health/stamina)");
    // ITEM-1: reuse the code remembered for this server (…\KCD2Trainer-V2\links) so a trainer restart
    // within the companion's link TTL keeps the same link - a fresh code would be refused linked_elsewhere
    // while the old one is still active. A missing or corrupt file yields a new code. The code is never logged.
    std::string code = remembered_link_code(session.endpoint ? session.endpoint->host : std::string(),
                                            session.endpoint ? session.endpoint->port : std::uint16_t{0});
    if (code.empty()) log::warn("mp: BCryptGenRandom failed - no link code, the companion cannot be linked");
    g_http = new net::WinHttpClient();
    // ITEM-NET-1: observe every HTTP call the poller and the grant service make, into one shared recorder.
    // The decorator only times and records; it forwards the same bytes to the real WinHttpClient.
    g_net_diag = new net::NetDiagnostics();
    g_http_diag = new net::DiagnosticsHttpClient(*g_http, *g_net_diag);
    g_mp_poller = new MultiplayerPoller(*g_http_diag, session, config, code, [](const std::string& line) { log::info(line); });
    // -KcdMp_connect can be on the command line before KcdMp_client.dll is mapped: keep asking for the build.
    g_mp_poller->set_client_probe([] { return detect_session(); });
    g_mp_source = new MultiplayerDataSource(g_mp_poller);
    // Stage 5: item grants through the same companion and link code. Bound to this session's server
    // and -KcdMp_name; unavailable (with the reason) when no companion is configured.
    g_grant_http_diag = new net::DiagnosticsHttpClient(*new net::WinHttpClient(), *g_net_diag);
    g_grant = new MultiplayerItemGrantService(*g_grant_http_diag, session, config, code, [] { return random_request_id(); },
                                              [](const std::string& line) { log::info(line); });
    g_grant->set_result_sink(record_grant);
    if (g_item_browser) g_item_browser->set_grant_service(g_grant);
    g_renderer->set_ui_services([](render::UiServices& ui) {
        ui.apply_companion = [](const MpConfig& c) {
            g_mp_poller->set_companion(c);
            g_grant->set_companion(c);
        };
        ui.want_inventory = [] { g_mp_poller->want_inventory(); };
    });
    {
        const GrantServiceView gv = g_grant->view();
        log::info(std::string("grant: ") + (gv.available ? "item grants via the kt_grant companion are configured "
                                                           "(the server decides whether they are allowed)"
                                                         : "unavailable - " + gv.unavailable_reason));
    }
    if (!start_worker(grant_worker, g_grant_worker_done))
        log::error("grant: worker not started (" + std::to_string(GetLastError()) + ") - items cannot be added");
    if (start_worker(mp_worker, g_mp_worker_done)) {
        // CLIENT-1: the companion is only asked once the user sets its address in the settings; with none set
        // the worker only reads the KCD:MP server's own status and never connects to a companion port.
        log::info("mp: worker started (server status every 10 s; the companion is asked only when its address "
                  "is set in the settings)");
    } else {
        log::error("mp: worker not started (" + std::to_string(GetLastError()) +
                   ") - the Multiplayer panel stays pending");
    }
    g_renderer->set_multiplayer_source(g_mp_source);  // the menu switches to the KCD:MP view
}

// KCD:MP's module appeared after the trainer had started as single player. Single Player functions
// go off first (from here on no client script runs, DECISIONS.md D7), then the MP services start.
// Init thread; under the hook lock so an unload cannot run between starting the workers.
void switch_to_multiplayer_if_detected(SessionWatch& watch) {
    const std::optional<SessionInfo> now = watch.poll();
    if (!now) return;
    log_session("switched to ", *now);
    // No Single Player code on the game thread from here on. The switch waits for a tick that is running
    // now, however long it takes; outside the lock, so an unload is never held up by it.
    if (!g_sp_tick.close(std::chrono::milliseconds(2000))) {
        log::warn("session: a Single Player tick is still running - the switch waits for it");
        if (!g_sp_tick.drain(std::chrono::milliseconds(500), [] { return g_stop.load(); })) return;
    }
    std::lock_guard<std::mutex> lock(g_hook_install_mutex);
    if (g_stop.load()) return;
    // The game features now work out for themselves that this is a KCD:MP session (their scripts_allowed
    // callback turns false) and report themselves unavailable with the guard's reason - no bulk switch.
    // Clear the local toggle and quick-bar state so nothing shows a false ON (INDEP-2). The game-side
    // values are NOT put back here: by now the Single Player tick is closed and the KCD:MP client guard has
    // already shut the script channel, so no client script may run - all_off() clears local state only and
    // the server owns these values from here on (DECISIONS.md D7, D23).
    if (g_player_features) g_player_features->all_off();
    log::info("session: now a KCD:MP session - player, world and ESP functions report themselves unavailable "
              "(the client's script guard; the Status page spells it out)");
    start_mp_services(*now);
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

    // Never unmapped from here on: hooks other modules may chain on, and threads that outlive any
    // bounded wait, would otherwise run unmapped code after a FreeLibrary. "Unloading" is the panic key,
    // which removes the hooks and leaves the module in place.
    HMODULE pinned = nullptr;
    const bool is_pinned = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                                              reinterpret_cast<LPCWSTR>(&InitializeTrainer), &pinned) != 0;

    paths::ensure_dirs();
    log::open(paths::logs_dir() + L"\\trainer.log");
    log::info("KCD2Trainer-V2 attaching");
    if (!is_pinned) log::warn("could not pin the module (" + std::to_string(GetLastError()) + ") - do not eject it");
    g_settings = new SettingsStore(paths::settings_file());
    log::info(g_settings->load(paths::app_dir() + L"\\mp.ini"));
    g_options = new LiveOptions();
    {
        const Settings cfg = g_settings->get();
        g_options->load(cfg.profiles[static_cast<std::size_t>(cfg.profile)]);
    }
    g_history = new OperationHistory(paths::app_dir() + L"\\history.json", local_time_text);
    if (const std::string line = g_history->load(); !line.empty()) log::warn(line);

    // INDEP-2: persist settings/key binds/history on a dedicated thread from here on - independent of the
    // item catalogue loading (which may throw or never finish), and off the game and draw threads.
    if (!start_worker(stores_worker, g_stores_worker_done))
        log::error("stores: flush worker not started (" + std::to_string(GetLastError()) +
                   ") - settings may only be saved at unload");

    g_registry = build_default_registry();

    // Task 7: construct the real Dx12Renderer and install it. Unlike an earlier draft of this
    // plan, try_install() does not need to wait for the *game's* own swap chain - install() only
    // depends on our own throwaway device/factory/window/swap-chain creation succeeding, which
    // only fails if d3d12.dll/dxgi.dll are not yet loaded into this process or no GPU adapter is
    // available at this exact moment. Retry up to 5 times on a 200ms sleep (1s total) on this same
    // init thread (already off the loader lock - see src/dll/entry.cpp) to cover that narrow race.
    g_renderer = new Dx12Renderer();
    g_renderer->set_ui_services([](render::UiServices& ui) {
        ui.settings = g_settings;
        ui.history = g_history;
        ui.registry = &g_registry;
        ui.options = g_options;
        ui.panic = start_panic;
        ui.open_log_folder = [] {
            if (HANDLE t = CreateThread(nullptr, 0, open_logs_worker, nullptr, 0, nullptr)) CloseHandle(t);
        };
    });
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
    const SessionInfo session = detect_session();
    log_session("", session);
    const bool multiplayer = session.mode == GameMode::Multiplayer;
    SessionWatch watch(session, detect_session);
    if (multiplayer) start_mp_services(session);
    else g_renderer->set_player_state_source(&g_sp_source);

    // Stage 2B: find WHGame.dll/gEnv/the engine vtables. Root cause of the 2026-12-22 MP failure
    // (docs/KNOWN_ISSUES.md): gEnv's script-system/console members are only populated ~25 s after
    // injection under KCD:MP (~11 s in single player), while the old budget was 5 x 200 ms. Now a
    // bounded 1 s retry for up to kAttachAttempts seconds on this init thread, logging only when
    // the reason changes. In multiplayer the attach is a read-only diagnostic only: no tick hook,
    // no client Lua (see start_session_layer()).
    bool engine_attached = false;
    bool tick_hook_installed = false;
    {
        const auto scripts_allowed = [] { return detect_session().mode == GameMode::Standalone; };
        // INDEP-1: the game features decide their own availability, at use, from these two inputs - the
        // client's script guard (scripts_allowed) and whether the script channel is ready (g_runtime_ready,
        // set true once the tick hook is in). No reason is pushed onto them here, in SP or in KCD:MP.
        const auto runtime_ready = [] { return g_runtime_ready.load(); };
        // INDEP-2: a permanent failure (engine never found, or the tick hook could not be installed) - so the
        // features report "engine not found this session" instead of the temporary "not ready yet".
        const auto runtime_failed = [] { return g_runtime_failed.load(); };
        const auto to_log = [](const std::string& line) { log::info(line); };
        if (!multiplayer) {
            g_sp_grant = new ScriptItemGrantService(g_engine, scripts_allowed, now_seconds, to_log);
            g_sp_grant->set_runtime_ready(runtime_ready);
            g_sp_grant->set_runtime_failed(runtime_failed);
            g_sp_grant->set_result_sink(record_grant);
            if (g_item_browser) g_item_browser->set_grant_service(g_sp_grant);
        }
        g_player_features = new PlayerFeatures(g_engine, scripts_allowed, to_log);
        g_player_features->set_runtime_ready(runtime_ready);
        g_player_features->set_runtime_failed(runtime_failed);
        g_sp_actions = new ScriptGameActions(g_engine, *g_player_features, scripts_allowed, now_seconds, to_log, record_action);
        g_sp_actions->set_runtime_ready(runtime_ready);
        g_sp_actions->set_runtime_failed(runtime_failed);
        g_sp_actions->set_repairable_items(repairable_items);
        g_player_features->set_ammo_classes(ammo_classes);
        g_player_features->set_ammo_failed([] { return g_items && g_items->status().state == items::RepoState::Failed; });
        g_esp = new EspScanner(g_engine, scripts_allowed, to_log);
        g_esp->set_runtime_ready(runtime_ready);
        g_esp->set_runtime_failed(runtime_failed);
        if (multiplayer)  // the features already report this themselves (the guard); just note it once in the log
            log::info("session: KCD:MP - player, world and ESP functions report themselves unavailable "
                      "(the client's script guard; details on the Status page)");
        g_renderer->set_ui_services([](render::UiServices& ui) {
            ui.actions = g_sp_actions;
            ui.esp = g_esp;
        });
    }
    {
        constexpr int kAttachAttempts = 180;
        constexpr DWORD kAttachRetryDelayMs = 1000;
        const RetryResult r = run_bounded_retry(
            kAttachAttempts, [](std::string& why) { return g_engine.attach(why); },
            [&watch] {
                Sleep(kAttachRetryDelayMs);
                switch_to_multiplayer_if_detected(watch);
            },
            [] { return g_stop.load(); },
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

    // INDEP-1: publish the one shared input (script channel ready) the features read for themselves. No
    // per-feature push: each works out its own availability from this plus the client's script guard.
    const bool switched = detect_session().mode == GameMode::Multiplayer;
    g_runtime_ready.store(tick_hook_installed && !switched);
    // INDEP-2: in a single-player session that never got a working script channel (engine attach gave up,
    // or the tick hook could not be installed) the failure is permanent - the features say so instead of
    // "not ready yet". Not set when switched to KCD:MP (the client guard is the reason there), nor when an
    // unload was requested (r.stopped / g_stop), which is not a failure to diagnose.
    if (!multiplayer && !switched && !g_stop.load() && !tick_hook_installed)
        g_runtime_failed.store(true);
    if (g_sp_grant) {
        const bool ready = g_runtime_ready.load();
        if (ready) render::apply_game_toggles(*g_options, *g_sp_actions);  // what the profile had on
        log::info(std::string("grant(sp): Add to inventory ") + (ready ? "ready" : "unavailable"));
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

    // Started as single player: keep looking for KCD:MP's module for as long as the game runs.
    while (!multiplayer && !g_stop.load() && !g_mp_poller) {
        Sleep(1000);
        switch_to_multiplayer_if_detected(watch);
    }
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
    if (g_stores_worker_done && WaitForSingleObject(g_stores_worker_done, 5000) != WAIT_OBJECT_0) {
        log::warn("stores: flush worker did not stop within 5 s; proceeding with the unload anyway");
    }
    if (g_mp_worker_done && WaitForSingleObject(g_mp_worker_done, 5000) != WAIT_OBJECT_0) {
        log::warn("mp: worker did not stop within 5 s; proceeding with the unload anyway");
    }
    if (g_grant_worker_done && WaitForSingleObject(g_grant_worker_done, 5000) != WAIT_OBJECT_0) {
        log::warn("grant: worker did not stop within 5 s; proceeding with the unload anyway");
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
