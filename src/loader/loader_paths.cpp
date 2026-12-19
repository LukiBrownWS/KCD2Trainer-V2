#include "loader/loader_paths.hpp"

#include <windows.h>
#include <shlobj.h>

namespace kt::loader {
namespace {
std::wstring env(const wchar_t* name) {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH * 2);
    return n && n < MAX_PATH * 2 ? std::wstring(buf, n) : std::wstring();
}
}  // namespace

std::wstring window_class_base() { return L"KCD2TrainerV2Loader" + env(L"KT_LOADER_INSTANCE"); }

std::wstring app_dir() {
    if (std::wstring over = env(L"KT_APPDATA"); !over.empty()) return over;  // test override, as in the DLL
    PWSTR p = nullptr;
    std::wstring base = L".";
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) base = p;
    if (p) CoTaskMemFree(p);
    return base + L"\\KCD2Trainer-V2";
}

}  // namespace kt::loader
