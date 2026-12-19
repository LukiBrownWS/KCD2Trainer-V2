// KCD2Trainer-V2.dll's entry point. Deliberately minimal: DllMain does nothing but hand off to
// InitializeTrainer/ShutdownTrainer (src/dll/trainer_entry.hpp) on a worker thread, so no
// Engine/Renderer/hook initialization ever runs under the loader lock. Mirrors the shape of
// KCD2Trainer-SP's src/trainer/dllmain.cpp.
#include <windows.h>

#include "dll/trainer_entry.hpp"

namespace {

DWORD WINAPI init_thread(LPVOID module) {
    kt::InitializeTrainer(static_cast<HMODULE>(module));
    return 0;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    switch (reason) {
        case DLL_PROCESS_ATTACH: {
            DisableThreadLibraryCalls(module);
            HANDLE t = CreateThread(nullptr, 0, init_thread, module, 0, nullptr);
            if (t) CloseHandle(t);
            break;
        }
        case DLL_PROCESS_DETACH:
            kt::ShutdownTrainer();
            break;
    }
    return TRUE;
}
