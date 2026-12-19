#include "dll/trainer_entry.hpp"

#include <string>

#include "core/log.hpp"
#include "core/paths.hpp"
#include "data/data_source.hpp"
#include "dll/attach_summary.hpp"
#include "features/registry.hpp"
#include "render/renderer.hpp"

namespace kt {
namespace {

HANDLE g_mutex = nullptr;
SinglePlayerDataSource g_sp_source;
MultiplayerDataSource g_mp_source;
NullRenderer g_renderer;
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

    AttachSummary summary;
    summary.engine_found = false;  // Stage 1 does not discover a real engine process: no hook is installed yet
    summary.feature_count = g_registry.all().size();
    summary.implemented_count = g_registry.count(FeatureStatus::Implemented);
    summary.tested_count = g_registry.count(FeatureStatus::Tested);
    summary.unavailable_count = g_registry.count(FeatureStatus::Unavailable);
    summary.not_implemented_count = g_registry.count(FeatureStatus::NotImplemented);
    summary.data_source_status = g_sp_source.status();  // SP and MP stubs agree: both NotImplemented
    summary.renderer_status = g_renderer.status();

    log::info(build_attach_summary(summary));
}

void ShutdownTrainer() {
    // Quiescent renderer/hook teardown (Stage 2A Task 6, correction point 6) belongs here, BEFORE
    // the "detaching" log line below: Task 7 is what replaces g_renderer's current NullRenderer with
    // a real Dx12Renderer instance, and that instance's destructor (src/render/dx12_renderer.cpp)
    // already implements the full required sequence in order - remove_win32_input() ->
    // kt::render::begin_shutdown() -> kt::render::wait_for_quiescence() (bounded, logs a warning and
    // proceeds on timeout, never an unbounded wait) -> the renderer's own GPU fence wait -> ImGui
    // shutdown -> ImGui::DestroyContext() -> kt::render::remove(). Task 7 only needs to destroy (or
    // reset()) that Dx12Renderer instance at this point in ShutdownTrainer() - explicitly, not via
    // static/global destructor timing, which would run too late (after FreeLibraryAndExitThread) to
    // guarantee no trampoline is mid-execution when this function's own log::close()/mutex cleanup
    // below runs. No Dx12Renderer is owned here yet in the current (Stage 1 + Task 2-6) code, so
    // there is nothing to destroy at this call site yet - this comment is the handoff for Task 7.
    log::info("KCD2Trainer-V2 detaching");
    log::close();
    if (g_mutex) {
        ReleaseMutex(g_mutex);
        CloseHandle(g_mutex);
        g_mutex = nullptr;
    }
}

}  // namespace kt
