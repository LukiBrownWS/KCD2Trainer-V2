#include "core/paths.hpp"

#include <shlobj.h>
#include <windows.h>

#include <cstdio>

namespace kt::paths {

std::wstring app_dir() {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD n = GetEnvironmentVariableW(L"KT_APPDATA", buf, MAX_PATH * 2);  // test override
    if (n > 0 && n < MAX_PATH * 2) return buf;
    PWSTR local = nullptr;
    std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) base = local;
    if (local) CoTaskMemFree(local);
    if (base.empty()) {
        n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH * 2);
        base = (n > 0 && n < MAX_PATH * 2) ? buf : L".";
    }
    return base + L"\\KCD2Trainer-V2";
}

std::wstring logs_dir() { return app_dir() + L"\\logs"; }
std::wstring profiles_dir() { return app_dir() + L"\\profiles"; }
std::wstring cache_dir() { return app_dir() + L"\\cache"; }
std::wstring links_dir() { return app_dir() + L"\\links"; }
std::wstring settings_file() { return app_dir() + L"\\settings.json"; }

void ensure_dirs() {
    for (const auto& d : {app_dir(), logs_dir(), profiles_dir(), cache_dir(), links_dir()})
        CreateDirectoryW(d.c_str(), nullptr);
}

std::wstring module_dir(void* module) {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD n = GetModuleFileNameW(static_cast<HMODULE>(module), buf, MAX_PATH * 2);
    std::wstring p(buf, n);
    auto slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : p.substr(0, slash);
}

bool read_file(const std::wstring& path, std::string& out) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    out.clear();
    char buf[16384];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}

bool write_file_atomic(const std::wstring& path, const std::string& data) {
    std::wstring tmp = path + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return false;
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = (std::fclose(f) == 0) && ok;
    if (!ok) { DeleteFileW(tmp.c_str()); return false; }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

}  // namespace kt::paths
