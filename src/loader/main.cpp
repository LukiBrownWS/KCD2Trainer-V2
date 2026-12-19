// KCD2Trainer-V2.exe: waits for the game and loads KCD2Trainer-V2.dll from its own folder into it,
// with no input from the user. For every KingdomCome.exe it finds (any store build, any install
// folder) it first checks that the process is a real Kingdom Come: Deliverance II install (paths
// resolved through the file system, Data\Scripts.pak above the executable, the loaded WHGame.dll
// inside that install and the very file that is mapped in the process), and only then injects. When
// the game closes it drops everything it knew about it and waits for the next start. The DLL waits
// for the engine to finish starting by itself, so no delays are needed here. Injection is in
// src/injector. Nothing is written to the game folder. A tray icon shows the state.
//
// This is the KCD2Trainer-V2 loader: its window class, data folder and autostart registry value
// (src/loader/loader_paths.hpp, kt::loader::window_class_base/app_dir) are distinct from
// KCD2Trainer-SP's, so both can be installed and run side by side without colliding.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <string>

#include "injector/injector.hpp"
#include "loader/loader_paths.hpp"

namespace {

constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT ID_TIMER = 1;
enum : UINT { CMD_INJECT = 100, CMD_FOLDER, CMD_AUTOSTART, CMD_LOG, CMD_TRAINER_LOG, CMD_EXIT };

struct Options {
    bool once = false;
    bool tray = true;
    std::wstring launch;  // URI or executable started before watching
    int autostart = -1;   // -1 unchanged, 0 off, 1 on
    std::wstring dll;
    std::wstring process = L"KingdomCome.exe";
};

// What the loader knows about one running game process. Everything but Starting is final: the
// process is left alone until it exits (the tray command "Load into the running game now" resets it).
enum class Phase {
    Starting,  // the engine is not loaded yet, or injection is being retried
    Active,    // the trainer is loaded
    Rejected,  // not a verified Kingdom Come: Deliverance II install
    Failed,    // injection failed kMaxAttempts times
};

struct GameState {
    Phase phase = Phase::Starting;
    int attempts = 0;
    bool verified = false;
    std::uint64_t started = 0;  // process creation time: tells a new game from a reused process id
    ULONGLONG seen = 0;         // GetTickCount64() when the loader first saw the process
};

constexpr int kMaxAttempts = 20;  // one per second: a game that is still starting may refuse a thread

Options g_opt;
HWND g_wnd = nullptr;
NOTIFYICONDATAW g_nid{};
std::map<DWORD, GameState> g_games;
std::wstring g_status;
FILE* g_log = nullptr;

std::string utf8(const std::wstring& text) {
    int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), n, nullptr, nullptr);
    out.pop_back();
    return out;
}

std::wstring env(const wchar_t* name) {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH * 2);
    return n && n < MAX_PATH * 2 ? std::wstring(buf, n) : std::wstring();
}

std::wstring window_class() { return kt::loader::window_class_base(); }
std::wstring app_dir() { return kt::loader::app_dir(); }

void log_line(const std::wstring& text) {
    if (!g_log) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(g_log, "%02u:%02u:%02u %s\n", t.wHour, t.wMinute, t.wSecond, utf8(text).c_str());
    fflush(g_log);
}

void set_status(const std::wstring& s, bool balloon = false) {
    if (s == g_status && !balloon) return;
    g_status = s;
    log_line(s);
    if (!g_opt.tray || !g_wnd) return;
    g_nid.uFlags = NIF_TIP | (balloon ? NIF_INFO : 0);
    wcsncpy(g_nid.szTip, (L"KCD2 Trainer V2: " + s).substr(0, 127).c_str(), 127);
    if (balloon) {
        wcsncpy(g_nid.szInfoTitle, L"KCD2 Trainer V2", 63);
        wcsncpy(g_nid.szInfo, s.substr(0, 255).c_str(), 255);
        g_nid.dwInfoFlags = NIIF_INFO;
    }
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

std::wstring exe_path() {
    wchar_t b[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, b, MAX_PATH * 2);
    return b;
}

const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool autostart_enabled() {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
    bool on = RegQueryValueExW(k, L"KCD2Trainer-V2", nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
    RegCloseKey(k);
    return on;
}

void set_autostart(bool on) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
    if (on) {
        std::wstring cmd = L"\"" + exe_path() + L"\"";
        if (g_opt.process != L"KingdomCome.exe") cmd += L" --process \"" + g_opt.process + L"\"";
        RegSetValueExW(k, L"KCD2Trainer-V2", 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                       static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, L"KCD2Trainer-V2");
    }
    RegCloseKey(k);
    log_line(on ? L"autostart on" : L"autostart off");
}

// ---------------------------------------------------------------- watching the game
// One step for a game process that is not final yet: read it, verify it, inject.
void advance(DWORD pid, GameState& st) {
    namespace inj = kt::injector;
    const inj::ProcessState ps = inj::inspect(pid);
    if (!ps.readable) {
        set_status(L"Game starting");
        return;
    }
    if (ps.trainer_loaded) {
        st.phase = Phase::Active;
        set_status(L"Trainer active in the game (INSERT opens the menu)");
        return;
    }
    if (!ps.engine_loaded) {
        set_status(L"Game starting");
        return;
    }
    const inj::InstallCheck check = inj::verify_game(ps);
    if (check.retry) {  // something could not be read yet: not a verdict, look again next second
        set_status(L"Game starting (" + check.reason + L")");
        return;
    }
    if (!check.ok) {
        st.phase = Phase::Rejected;
        log_line(L"not accepted: " + ps.exe_path + L" -> " + check.exe_path + L"; WHGame.dll " + ps.engine_path + L" -> " +
                 check.engine_path);
        set_status(L"Not a verified Kingdom Come: Deliverance II install: " + check.reason, true);
        if (g_opt.once) PostQuitMessage(3);
        return;
    }
    if (!st.verified) {
        st.verified = true;
        log_line(L"verified install: " + check.root);
        log_line(L"  executable " + check.exe_path);
        log_line(L"  WHGame.dll " + check.engine_path + (ps.engine_path == check.engine_path ? L"" : L" (module list: " + ps.engine_path + L")"));
    }
    std::wstring err;
    if (inj::inject(pid, g_opt.dll, err)) {
        st.phase = Phase::Active;
        set_status(L"Trainer loaded. Press INSERT in the game.", true);
        if (g_opt.once) PostQuitMessage(0);
    } else if (++st.attempts >= kMaxAttempts) {
        st.phase = Phase::Failed;
        set_status(L"Injection failed: " + err, true);
        if (g_opt.once) PostQuitMessage(1);
    } else {
        log_line(L"attempt " + std::to_wstring(st.attempts) + L" failed: " + err);
    }
}

void poll() {
    namespace inj = kt::injector;
    std::set<DWORD> alive;
    for (DWORD pid : inj::find_processes(g_opt.process)) {
        alive.insert(pid);
        GameState& st = g_games[pid];
        const std::uint64_t born = inj::start_time(pid);
        if (st.started && born && born != st.started) {
            log_line(L"process id " + std::to_wstring(pid) + L" now belongs to a new game");
            st = GameState{};
        }
        if (born) st.started = born;
        if (!st.seen) {
            st.seen = GetTickCount64();
            log_line(L"found " + g_opt.process + L" (pid " + std::to_wstring(pid) + L")");
        }
        if (st.phase == Phase::Starting) advance(pid, st);
    }
    for (auto it = g_games.begin(); it != g_games.end();) {
        if (alive.count(it->first)) {
            ++it;
            continue;
        }
        log_line(L"game closed (pid " + std::to_wstring(it->first) + L", seen for " +
                 std::to_wstring((GetTickCount64() - it->second.seen) / 1000) + L" s)");
        it = g_games.erase(it);
    }
    if (g_games.empty()) set_status(L"Waiting for Kingdom Come: Deliverance II");
}

// ---------------------------------------------------------------- tray window
void show_menu(HWND h) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | MF_GRAYED, 0, g_status.c_str());
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, CMD_INJECT, L"Load into the running game now");
    AppendMenuW(m, MF_STRING, CMD_FOLDER, L"Open data folder");
    AppendMenuW(m, MF_STRING, CMD_LOG, L"Open loader log");
    AppendMenuW(m, MF_STRING, CMD_TRAINER_LOG, L"Open trainer log");
    AppendMenuW(m, MF_STRING | (autostart_enabled() ? MF_CHECKED : 0), CMD_AUTOSTART, L"Start with Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, CMD_EXIT, L"Exit");
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(h);
    TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, h, nullptr);
    DestroyMenu(m);
}

void open_path(const std::wstring& path) { ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_TIMER:
            poll();
            return 0;
        case WM_TRAY:
            if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_LBUTTONUP) show_menu(h);
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case CMD_INJECT:
                    g_games.clear();  // retry every running game, including one that failed before
                    poll();
                    break;
                case CMD_FOLDER:
                    CreateDirectoryW(app_dir().c_str(), nullptr);
                    open_path(app_dir());
                    break;
                case CMD_TRAINER_LOG: {
                    std::wstring f = app_dir() + L"\\logs\\trainer.log";
                    if (GetFileAttributesW(f.c_str()) != INVALID_FILE_ATTRIBUTES) {
                        open_path(f);
                    } else {
                        MessageBoxW(h, L"trainer.log does not exist yet: the trainer has not been loaded into a game. "
                                       L"See loader.log for the reason.", L"KCD2 Trainer V2", MB_ICONINFORMATION);
                        open_path(app_dir() + L"\\logs");
                    }
                    break;
                }
                case CMD_LOG:
                    open_path(app_dir() + L"\\logs\\loader.log");
                    break;
                case CMD_AUTOSTART:
                    set_autostart(!autostart_enabled());
                    break;
                case CMD_EXIT:
                    PostQuitMessage(0);
                    break;
            }
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// A newer loader can take over from one still in the tray.
bool close_running_loader(HANDLE mutex) {
    HWND other = FindWindowExW(HWND_MESSAGE, nullptr, window_class().c_str(), nullptr);
    if (other) PostMessageW(other, WM_CLOSE, 0, 0);
    DWORD wait = WaitForSingleObject(mutex, 5000);
    return wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
}

void parse_args() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--once") g_opt.once = true;
        else if (a == L"--no-tray") g_opt.tray = false;
        else if (a == L"--launch-steam") g_opt.launch = L"steam://rungameid/1771300";
        else if (a == L"--launch" && i + 1 < argc) g_opt.launch = argv[++i];
        else if (a == L"--dll" && i + 1 < argc) g_opt.dll = argv[++i];
        else if (a == L"--process" && i + 1 < argc) g_opt.process = argv[++i];
        else if (a == L"--autostart" && i + 1 < argc) g_opt.autostart = std::wstring(argv[++i]) == L"on" ? 1 : 0;
    }
    LocalFree(argv);
    if (g_opt.dll.empty()) {
        std::wstring exe = exe_path();
        g_opt.dll = exe.substr(0, exe.find_last_of(L"\\/") + 1) + L"KCD2Trainer-V2.dll";
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    parse_args();
    CreateDirectoryW(app_dir().c_str(), nullptr);
    CreateDirectoryW((app_dir() + L"\\logs").c_str(), nullptr);
    g_log = _wfopen((app_dir() + L"\\logs\\loader.log").c_str(), L"a");
    log_line(L"KCD2Trainer-V2 loader " + std::wstring(KT_VERSION_W));

    if (g_opt.autostart >= 0) {
        set_autostart(g_opt.autostart == 1);
        return 0;
    }
    HANDLE mutex = CreateMutexW(nullptr, TRUE, (L"Local\\KCD2Trainer-V2.Loader" + env(L"KT_LOADER_INSTANCE")).c_str());
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        log_line(L"another loader is already running");
        if (!g_opt.tray) return 0;
        if (MessageBoxW(nullptr, L"KCD2 Trainer V2 is already running (see the tray icon).\n\nClose it and start this one instead?",
                        L"KCD2 Trainer V2", MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) != IDYES)
            return 0;
        if (!close_running_loader(mutex)) {
            MessageBoxW(nullptr, L"The running KCD2 Trainer V2 did not close. Choose Exit in its tray icon menu, then start this one.",
                        L"KCD2 Trainer V2", MB_ICONWARNING);
            return 0;
        }
        log_line(L"took over from the running loader");
    }
    if (GetFileAttributesW(g_opt.dll.c_str()) == INVALID_FILE_ATTRIBUTES) {
        log_line(L"missing " + g_opt.dll);
        MessageBoxW(nullptr, (L"KCD2Trainer-V2.dll not found next to the loader:\n" + g_opt.dll).c_str(), L"KCD2 Trainer V2", MB_ICONERROR);
        return 1;
    }
    if (!g_opt.launch.empty()) open_path(g_opt.launch);

    const std::wstring class_name = window_class();
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.lpszClassName = class_name.c_str();
    RegisterClassExW(&wc);
    g_wnd = CreateWindowExW(0, wc.lpszClassName, L"KCD2 Trainer V2", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, inst, nullptr);
    if (g_opt.tray) {
        g_nid.cbSize = sizeof(g_nid);
        g_nid.hWnd = g_wnd;
        g_nid.uID = 1;
        g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        g_nid.uCallbackMessage = WM_TRAY;
        g_nid.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
        if (!g_nid.hIcon) g_nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wcsncpy(g_nid.szTip, L"KCD2 Trainer V2", 127);
        Shell_NotifyIconW(NIM_ADD, &g_nid);
    }
    set_status(L"Waiting for Kingdom Come: Deliverance II", g_opt.tray);
    SetTimer(g_wnd, ID_TIMER, 1000, nullptr);
    poll();
    MSG msg;
    int code = 0;
    BOOL got;
    while ((got = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (got == 0) code = static_cast<int>(msg.wParam);
    if (g_opt.tray) Shell_NotifyIconW(NIM_DELETE, &g_nid);
    log_line(L"exit");
    if (g_log) fclose(g_log);
    ReleaseMutex(mutex);
    return code;
}
