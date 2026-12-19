// What DllMain calls, off the loader lock. DllMain itself (src/dll/entry.cpp) stays minimal: no
// Engine/Renderer/hook initialization inline, per Stage 1's explicit requirement. All real work -
// engine discovery, Feature Registry, data source and renderer construction, logging - happens here,
// on the thread entry.cpp spawns, mirroring KCD2Trainer-SP's src/trainer/dllmain.cpp.
//
// This DLL links its C++ runtime statically (CMakeLists.txt's KT_V2_WIN_LINK), so it has its own
// private copy of libstdc++'s exception/RTTI machinery. Once a later stage adds a hook or trampoline
// that the game's own, separately-built code calls into or returns from, a C++ exception must never
// unwind across that boundary (undefined behavior with two independent runtime instances): catch and
// contain every exception entirely inside this DLL's own code.
#pragma once
#include <windows.h>

namespace kt {

void InitializeTrainer(HMODULE module);
// Explicit FreeLibrary only: removes the hooks, leaves GPU/ImGui state allocated (see the comment on
// UnloadTrainerHooksOnly() in trainer_entry.cpp for why).
void UnloadTrainerHooksOnly();

}  // namespace kt
