#pragma once
#include <string>

namespace kt::paths {

// All trainer data lives under %LOCALAPPDATA%\KCD2Trainer-V2, never in the game folder, and never
// in the same folder KCD2Trainer-SP (v1) uses.
std::wstring app_dir();       // ...\KCD2Trainer-V2
std::wstring logs_dir();      // ...\KCD2Trainer-V2\logs
std::wstring profiles_dir();  // ...\KCD2Trainer-V2\profiles
std::wstring cache_dir();     // ...\KCD2Trainer-V2\cache
std::wstring links_dir();     // ...\KCD2Trainer-V2\links (remembered per-server companion link codes)
std::wstring settings_file(); // ...\KCD2Trainer-V2\settings.json
void ensure_dirs();

std::wstring module_dir(void* module);  // folder of a loaded module
bool read_file(const std::wstring& path, std::string& out);
bool write_file_atomic(const std::wstring& path, const std::string& data);

}  // namespace kt::paths
