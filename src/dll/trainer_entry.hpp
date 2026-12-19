// What DllMain calls, off the loader lock. DllMain itself (src/dll/entry.cpp) stays minimal: no
// Engine/Renderer/hook initialization inline, per Stage 1's explicit requirement. All real work -
// engine discovery, Feature Registry, data source and renderer construction, logging - happens here,
// on the thread entry.cpp spawns, mirroring KCD2Trainer-SP's src/trainer/dllmain.cpp.
#pragma once
#include <windows.h>

namespace kt {

void InitializeTrainer(HMODULE module);
void ShutdownTrainer();

}  // namespace kt
