// The V2 loader's identity: a window class and a data folder distinct from KCD2Trainer-SP's loader,
// so both can run on the same machine at once without colliding.
#pragma once
#include <string>

namespace kt::loader {

// "KCD2TrainerV2Loader" plus the KT_LOADER_INSTANCE test-override suffix, if set.
std::wstring window_class_base();

// %LOCALAPPDATA%\KCD2Trainer-V2, or KT_APPDATA when that test override is set.
std::wstring app_dir();

}  // namespace kt::loader
