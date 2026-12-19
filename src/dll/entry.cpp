// KCD2Trainer-V2.dll's entry point. Deliberately minimal: DllMain does nothing but hand off to
// InitializeTrainer (src/dll/trainer_entry.hpp) on a worker thread, so no Engine/Renderer/hook
// initialization ever runs under the loader lock. Mirrors the shape of KCD2Trainer-SP's
// src/trainer/dllmain.cpp.
//
// DLL_PROCESS_DETACH (Task 9 fix round, option 2):
//   - Non-null lpvReserved: the process itself is terminating (not an explicit FreeLibrary unload).
//     Per Microsoft's DllMain guidance, the DLL should avoid calling functions that need other DLLs
//     in this case, and the OS reclaims every handle, GPU resource and mapped DLL regardless. So
//     the full teardown is skipped entirely; this branch only logs.
//   - Null lpvReserved: an explicit FreeLibrary unload (no call site exists in this codebase today;
//     there is no "eject trainer" feature). The D3D12/DXGI vtable hooks and the input subclass must
//     be removed before this DLL unmaps, because the host game keeps running and would jump into
//     unmapped memory on its next Present(). That removal is done synchronously here by
//     UnloadTrainerHooksOnly(), bounded by its own quiescence wait. GPU/ImGui teardown is NOT run:
//     it deadlocks when run under the loader lock during FreeLibrary (two failed attempts in Task 9:
//     a bounded join crashed the host, an unbounded join hung), so that state is leaked instead.
#include <windows.h>

#include "core/log.hpp"
#include "dll/trainer_entry.hpp"

namespace {

DWORD WINAPI init_thread(LPVOID module) {
    kt::InitializeTrainer(static_cast<HMODULE>(module));
    return 0;
}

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
            kt::UnloadTrainerHooksOnly();
            break;
    }
    return TRUE;
}
