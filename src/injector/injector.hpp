// Finding, verifying and injecting into the KCD2 game process.
#pragma once
#include <windows.h>

#include <cstdint>
#include <vector>

#include "injector/install_check.hpp"

namespace kt::injector {

struct ProcessState {
    DWORD pid = 0;
    bool readable = false;       // the module list could be read (false early while the process starts)
    bool engine_loaded = false;  // WHGame.dll is in the module list
    bool trainer_loaded = false; // a KCD2Trainer module (any version) is in the module list
    std::wstring exe_path;
    std::wstring engine_path;
    std::uintptr_t engine_base = 0;
    DWORD engine_size = 0;
};

// All processes named `exe` (case-insensitive), e.g. L"KingdomCome.exe".
std::vector<DWORD> find_processes(const std::wstring& exe);

// Process creation time as a FILETIME-shaped 64-bit value, 0 if it cannot be read.
std::uint64_t start_time(DWORD pid);

// Reads the process's module list. Call repeatedly while `readable` is false: the process has not
// finished starting yet.
ProcessState inspect(DWORD pid);

// Full install/build verification: verify_install plus confirming the WHGame.dll mapped in the
// process is byte-identical (by header) to the file on disk at engine_path.
InstallCheck verify_game(const ProcessState& state);

// Loads `dll` into the process via CreateRemoteThread + LoadLibraryW. On failure, `error` explains why.
bool inject(DWORD pid, const std::wstring& dll, std::wstring& error);

// A Windows error code as readable text, with the numeric code appended.
std::wstring win_error(DWORD code);

}  // namespace kt::injector
