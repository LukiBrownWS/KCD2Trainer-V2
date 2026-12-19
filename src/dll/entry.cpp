// KCD2Trainer-V2.dll's entry point. Deliberately minimal: DllMain does nothing but hand off to
// InitializeTrainer/ShutdownTrainer (src/dll/trainer_entry.hpp) on a worker thread, so no
// Engine/Renderer/hook initialization ever runs under the loader lock. Mirrors the shape of
// KCD2Trainer-SP's src/trainer/dllmain.cpp.
//
// DLL_PROCESS_DETACH (Stage 2A Task 7 fix-round): ShutdownTrainer() now destroys a real
// Dx12Renderer (src/render/dx12_renderer.cpp), whose destructor does real GPU-driver work - seven
// COM Release() calls (fence/command-list/allocators/back-buffers/SRV+RTV heaps/device) and
// ImGui_ImplDX12_Shutdown()/ImGui_ImplWin32_Shutdown()/ImGui::DestroyContext() - none of which
// carry a timeout. A GPU driver's own cleanup path can re-enter its user-mode-driver machinery
// (deferred cleanup, telemetry flush, shader-cache finalization) exactly the way
// D3D12CreateDevice/CreateDXGIFactory2 do on the attach side, which is why that side was already
// run off a worker thread instead of directly in DllMain. The detach side previously ran directly
// on DllMain's own thread (under the loader lock) because NullRenderer's destructor was a no-op;
// that is no longer true, so it needs the same treatment, handled per Microsoft's own documented
// DllMain guidance on lpvReserved:
//   - Non-null lpvReserved: the process itself is terminating (not an explicit FreeLibrary
//     unload). Per that guidance, a DLL should avoid calling functions that require other DLLs to
//     still be loaded in this case - and the OS is about to reclaim every handle, GPU resource and
//     mapped DLL regardless of what this code does. Skip ShutdownTrainer()'s heavy teardown
//     entirely; just log that it happened.
//   - Null lpvReserved: an explicit FreeLibrary unload (no call site exists in this codebase
//     today - there is no "eject trainer" feature yet - but this stays correct for if one is
//     added). Real cleanup is still required, but not synchronously on the detach thread itself:
//     offload ShutdownTrainer() onto a worker thread (the same CreateThread primitive the attach
//     side already uses) and join it with a bounded timeout, logging a warning and proceeding with
//     the unload if it does not finish in time - never an unbounded join from DLL_PROCESS_DETACH,
//     per this plan's own Global Constraints text.
#include <windows.h>

#include "core/log.hpp"
#include "dll/trainer_entry.hpp"

namespace {

DWORD WINAPI init_thread(LPVOID module) {
    kt::InitializeTrainer(static_cast<HMODULE>(module));
    return 0;
}

DWORD WINAPI shutdown_thread(LPVOID) {
    kt::ShutdownTrainer();
    return 0;
}

constexpr DWORD kShutdownJoinTimeoutMs = 3000;

}  // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID lpReserved) {
    switch (reason) {
        case DLL_PROCESS_ATTACH: {
            DisableThreadLibraryCalls(module);
            HANDLE t = CreateThread(nullptr, 0, init_thread, module, 0, nullptr);
            if (t) CloseHandle(t);
            break;
        }
        case DLL_PROCESS_DETACH:
            if (lpReserved != nullptr) {
                // Process termination, not an explicit unload - see the file comment above.
                kt::log::info("KCD2Trainer-V2 detaching: process terminating, skipping explicit teardown");
                break;
            }
            {
                HANDLE t = CreateThread(nullptr, 0, shutdown_thread, nullptr, 0, nullptr);
                if (!t) {
                    // Could not even start the worker: run teardown inline rather than silently
                    // skipping it - this is the explicit-unload path, so the caller may depend on
                    // ShutdownTrainer() having actually run (log closed, mutex released) before
                    // FreeLibrary returns.
                    kt::ShutdownTrainer();
                    break;
                }
                if (WaitForSingleObject(t, kShutdownJoinTimeoutMs) != WAIT_OBJECT_0) {
                    kt::log::warn("KCD2Trainer-V2 detaching: ShutdownTrainer() did not finish "
                                   "within 3s; proceeding with unload anyway");
                }
                CloseHandle(t);
            }
            break;
    }
    return TRUE;
}
