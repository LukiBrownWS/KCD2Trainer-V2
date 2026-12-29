#include "injector/injector.hpp"

#include <tlhelp32.h>

using NTSTATUS = LONG;
#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#endif

#include <cstdint>
#include <cwctype>
#include <vector>

namespace kt::injector {
namespace {

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::wstring image_path(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    std::wstring path(MAX_PATH * 4, L'\0');
    DWORD size = static_cast<DWORD>(path.size());
    const bool ok = QueryFullProcessImageNameW(process, 0, path.data(), &size) != 0;
    CloseHandle(process);
    if (!ok) return {};
    path.resize(size);
    return path;
}

// The real path of a file with junctions, symbolic links and substituted drives followed; "" on failure.
std::wstring resolve_path(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    std::wstring out(MAX_PATH * 2, L'\0');
    DWORD n = GetFinalPathNameByHandleW(file, out.data(), static_cast<DWORD>(out.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (n >= out.size()) {  // the buffer was too small: n is the size needed
        out.assign(n, L'\0');
        n = GetFinalPathNameByHandleW(file, out.data(), static_cast<DWORD>(out.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    }
    CloseHandle(file);
    if (n == 0 || n >= out.size()) return {};
    out.resize(n);
    return out;
}

// The first bytes of a file ("" when it cannot be read).
std::string read_file_head(const std::wstring& path, size_t bytes) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    std::string head(bytes, '\0');
    DWORD got = 0;
    const bool ok = ReadFile(file, head.data(), static_cast<DWORD>(head.size()), &got, nullptr) != 0;
    CloseHandle(file);
    head.resize(ok ? got : 0);
    return head;
}

// The first bytes of an image mapped in another process ("" when it cannot be read; `error` says why).
std::string read_process_head(DWORD pid, std::uintptr_t base, size_t bytes, DWORD& error) {
    error = 0;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!process) {
        error = GetLastError();
        return {};
    }
    std::string head(bytes, '\0');
    SIZE_T got = 0;
    const bool ok = ReadProcessMemory(process, reinterpret_cast<const void*>(base), head.data(), head.size(), &got) != 0;
    if (!ok) error = GetLastError();
    CloseHandle(process);
    head.resize(ok ? got : 0);
    return head;
}

}  // namespace

std::wstring win_error(DWORD code) {
    wchar_t* msg = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                   code, 0, reinterpret_cast<LPWSTR>(&msg), 0, nullptr);
    std::wstring s = msg ? msg : L"error";
    if (msg) LocalFree(msg);
    while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r' || s.back() == L' ')) s.pop_back();
    return s + L" (" + std::to_wstring(code) + L")";
}

std::vector<DWORD> find_processes(const std::wstring& exe) {
    std::vector<DWORD> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
        if (_wcsicmp(pe.szExeFile, exe.c_str()) == 0) out.push_back(pe.th32ProcessID);
    CloseHandle(snap);
    return out;
}

std::uint64_t start_time(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return 0;
    FILETIME created{}, exited{}, kernel{}, user{};
    const bool ok = GetProcessTimes(process, &created, &exited, &kernel, &user) != 0;
    CloseHandle(process);
    return ok ? (static_cast<std::uint64_t>(created.dwHighDateTime) << 32) | created.dwLowDateTime : 0;
}

ProcessState inspect(DWORD pid) {
    ProcessState s;
    s.pid = pid;
    s.exe_path = image_path(pid);

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return s;  // ERROR_PARTIAL_COPY while the process starts: next poll
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me)) {
        s.readable = true;
        std::wstring name = lower(me.szModule);
        if (name == L"whgame.dll") {
            s.engine_loaded = true;
            s.engine_path = me.szExePath;
            s.engine_base = reinterpret_cast<std::uintptr_t>(me.modBaseAddr);
            s.engine_size = me.modBaseSize;
        }
        if (is_trainer_module_name(name)) s.trainer_loaded = true;
    }
    CloseHandle(snap);
    return s;
}

InstallCheck verify_game(const ProcessState& state) {
    auto exists = [](const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; };
    InstallCheck check = verify_install(state.exe_path, state.engine_path, exists, resolve_path);
    if (!check.ok) return check;
    auto fail = [&check](bool retry, std::wstring reason) {
        check.ok = false;
        check.retry = retry;
        check.reason = std::move(reason);
        return check;
    };

    // The file the process loaded, by its real path: readable and a 64-bit image.
    const std::string disk = read_file_head(check.engine_path, 4096);
    if (disk.empty()) return fail(true, L"cannot read " + check.engine_path);
    if (!is_pe64(disk)) return fail(false, L"WHGame.dll could not be read as a 64-bit image");

    // And that file is what is mapped in the process: same build, same size as the module list says.
    DWORD error = 0;
    const std::string mapped = read_process_head(state.pid, state.engine_base, 4096, error);
    if (mapped.empty()) return fail(true, L"cannot read WHGame.dll in the game process: " + win_error(error));
    if (!same_build(mapped, disk) || pe_image_size(mapped) != state.engine_size)
        return fail(false, L"the WHGame.dll mapped in the process is not the file " + check.engine_path);
    return check;
}

bool inject(DWORD pid, const std::wstring& dll, std::wstring& error) {
    wchar_t full[MAX_PATH * 4] = {};
    DWORD n = GetFullPathNameW(dll.c_str(), MAX_PATH * 4, full, nullptr);
    if (!n || n >= MAX_PATH * 4) { error = L"bad DLL path"; return false; }
    if (GetFileAttributesW(full) == INVALID_FILE_ATTRIBUTES) { error = std::wstring(L"DLL not found: ") + full; return false; }

    constexpr DWORD kAccess = PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
                              PROCESS_VM_WRITE | PROCESS_VM_READ | SYNCHRONIZE;
    HANDLE process = OpenProcess(kAccess, FALSE, pid);
    if (!process) {
        DWORD e = GetLastError();
        error = L"OpenProcess: " + win_error(e);
        if (e == ERROR_ACCESS_DENIED) error += L" - the game runs as administrator: start the loader as administrator too";
        return false;
    }

    const SIZE_T bytes = (wcslen(full) + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) {
        error = L"VirtualAllocEx: " + win_error(GetLastError());
        CloseHandle(process);
        return false;
    }
    bool finished = false;
    bool ok = false;
    if (!WriteProcessMemory(process, remote, full, bytes, nullptr)) {
        error = L"WriteProcessMemory: " + win_error(GetLastError());
        finished = true;
    } else {
        // kernel32 is mapped at the same address in every process of this boot session.
        auto load = reinterpret_cast<LPTHREAD_START_ROUTINE>(
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW")));
        HANDLE thread = CreateRemoteThread(process, nullptr, 0, load, remote, 0, nullptr);
        if (!thread) {
            error = L"CreateRemoteThread: " + win_error(GetLastError());
            finished = true;
        } else {
            DWORD wait = WaitForSingleObject(thread, 30000);
            DWORD code = 0;
            GetExitCodeThread(thread, &code);
            CloseHandle(thread);
            finished = wait == WAIT_OBJECT_0;
            if (!finished) error = L"LoadLibraryW did not return within 30 s";
            else if (code == 0) error = L"LoadLibraryW failed in the game (antivirus block or missing dependency)";
            else ok = true;  // the exit code is only the low 32 bits of the HMODULE: confirmed below
        }
    }
    // Verify the DLL is in the module list BEFORE unlinking from PEB.
    if (ok && !inspect(pid).trainer_loaded) {
        error = L"LoadLibraryW returned but the DLL is not in the module list";
        ok = false;
    }
    // Stealth: unlink our module from PEB->Ldr so it is invisible to a module-list scan.
    // Suspend the game's threads first to avoid a race with the loader lock.
    if (ok) {
        // Suspend all threads except the remote one (already finished) to serialise the PEB walk.
        HANDLE snap2 = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        std::vector<HANDLE> suspended;
        if (snap2 != INVALID_HANDLE_VALUE) {
            THREADENTRY32 te{};
            te.dwSize = sizeof(te);
            const DWORD self_tid = GetCurrentThreadId();
            for (BOOL t = Thread32First(snap2, &te); t; t = Thread32Next(snap2, &te)) {
                if (te.th32OwnerProcessID != pid || te.th32ThreadID == self_tid) continue;
                HANDLE th = OpenThread(THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
                if (th) {
                    if (SuspendThread(th) != static_cast<DWORD>(-1)) suspended.push_back(th);
                    else CloseHandle(th);
                }
            }
            CloseHandle(snap2);
        }

        using NtQueryInformationProcessFn = NTSTATUS(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
        using NtReadVirtualMemoryFn = NTSTATUS(NTAPI*)(HANDLE, PVOID, PVOID, ULONG, PULONG);
        using NtWriteVirtualMemoryFn = NTSTATUS(NTAPI*)(HANDLE, PVOID, PVOID, ULONG, PULONG);
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        auto qip = reinterpret_cast<NtQueryInformationProcessFn>(GetProcAddress(ntdll, "NtQueryInformationProcess"));
        auto nrm = reinterpret_cast<NtReadVirtualMemoryFn>(GetProcAddress(ntdll, "NtReadVirtualMemory"));
        auto nwm = reinterpret_cast<NtWriteVirtualMemoryFn>(GetProcAddress(ntdll, "NtWriteVirtualMemory"));
        PVOID peb = nullptr;
        if (qip && nrm && nwm && NT_SUCCESS(qip(process, 0 /*ProcessBasicInformation*/, &peb, sizeof(peb), nullptr))) {
            struct Ldr { void* reserved1[2]; void* InLoadOrderLinks; void* InMemoryOrderLinks; void* InInitOrderLinks; };
            Ldr ldr{};
            ULONG got = 0;
            if (NT_SUCCESS(nrm(process, reinterpret_cast<PVOID>(reinterpret_cast<BYTE*>(peb) + 0x18), &ldr, sizeof(ldr), &got))) {
                struct Link { void* flink; void* blink; };
                void* head = ldr.InMemoryOrderLinks;
                Link cur{};
                for (void* node = head; NT_SUCCESS(nrm(process, node, &cur, sizeof(cur), &got)) && node != head;) {
                    void* entry = static_cast<BYTE*>(node) - 0x20;
                    struct Uni { USHORT len; USHORT size; PVOID buf; };
                    Uni name{};
                    if (!NT_SUCCESS(nrm(process, static_cast<BYTE*>(entry) + 0x58, &name, sizeof(name), &got)) ||
                        !name.buf || name.len == 0 || name.len > 512) break;
                    std::wstring mod(name.len / sizeof(wchar_t), L'\0');
                    if (NT_SUCCESS(nrm(process, name.buf, mod.data(), name.len, &got))) {
                        if (_wcsicmp(mod.c_str(), L"KCD2Trainer-V2.dll") == 0) {
                            Link prev{}, next{};
                            if (NT_SUCCESS(nrm(process, cur.blink, &prev, sizeof(prev), &got)) &&
                                NT_SUCCESS(nrm(process, cur.flink, &next, sizeof(next), &got))) {
                                nwm(process, cur.blink, &cur.flink, sizeof(void*), &got);
                                nwm(process, static_cast<BYTE*>(cur.flink) + sizeof(void*), &cur.blink, sizeof(void*), &got);
                            }
                            break;
                        }
                    }
                    node = cur.flink;
                }
            }
        }

        // Resume all suspended threads.
        for (HANDLE th : suspended) { ResumeThread(th); CloseHandle(th); }
    }
    // A thread still inside LoadLibraryW reads this string: then the few bytes are left allocated.
    if (finished) VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(process);
    return ok;
}

}  // namespace kt::injector
