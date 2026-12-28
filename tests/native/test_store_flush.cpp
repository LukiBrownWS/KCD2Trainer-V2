// INDEP-3 PROBLEM 1: the real settings/key-bind/history save path (kt::flush_both_stores, the unit both
// stores_worker and this test run) writes to disk independently of item-catalogue loading, and a single
// failed write neither ends saving nor blocks the other store. These tests use the real SettingsStore and
// OperationHistory classes writing real files into their own temp directory - never %LOCALAPPDATA% - with
// a separate thread standing in for the (blocked, then throwing) item-catalogue worker. They use timed
// waits so a bug cannot hang the suite, and clean up only their own temp directory.
#include "test.hpp"

#include <windows.h>

#include <atomic>
#include <string>
#include <thread>

#include "config/settings.hpp"
#include "config/store_flush.hpp"
#include "core/guard.hpp"
#include "core/paths.hpp"

using namespace kt;

namespace {

std::wstring make_temp_dir() {
    wchar_t base[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, base);
    static std::atomic<unsigned> seq{0};
    std::wstring dir = std::wstring(base) + L"kt_store_flush_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
                       std::to_wstring(GetTickCount64()) + L"_" + std::to_wstring(seq.fetch_add(1));
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

// Deletes the files these tests may leave behind and the directories, innermost first. Best effort.
void remove_tree(const std::wstring& dir) {
    for (const wchar_t* name : {L"\\settings.json", L"\\settings.json.tmp", L"\\settings.json.bad", L"\\history.json",
                                L"\\history.json.tmp", L"\\sub\\settings.json", L"\\sub\\settings.json.tmp"})
        DeleteFileW((dir + name).c_str());
    RemoveDirectoryW((dir + L"\\sub").c_str());
    RemoveDirectoryW(dir.c_str());
}

std::string clock_stub() { return "2026-12-28 00:00:00"; }

}  // namespace

TEST(stores_real_save_path_writes_settings_keybind_and_history_while_the_catalogue_is_blocked) {
    const std::wstring dir = make_temp_dir();
    const std::wstring settings_path = dir + L"\\settings.json";
    const std::wstring history_path = dir + L"\\history.json";

    SettingsStore settings(settings_path);
    OperationHistory history(history_path, clock_stub);
    settings.load(L"");
    history.load();

    // A separate thread stands in for the item-catalogue worker and is blocked for the whole save/verify.
    HANDLE unblock = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::atomic<bool> catalogue_entered{false}, catalogue_finished{false};
    std::thread catalogue([&] {
        catalogue_entered = true;
        WaitForSingleObject(unblock, 4000);  // "loading" - blocked until the test releases it
        catalogue_finished = true;
    });
    while (!catalogue_entered.load()) std::this_thread::yield();

    // A setting, a key binding and a history entry all change.
    settings.update([](Settings& s) {
        s.companion_host = "203.0.113.9";
        s.companion_port = 28777;
        s.profiles[0].keys["esp.enabled"] = 0x70;  // bind ESP to F1
    });
    history.add(HistoryResult::Ok, "grant: Hełm x1");

    // The real save path the worker runs.
    flush_both_stores(settings, history);

    // Read everything back with fresh objects - BEFORE the catalogue thread is ever released.
    CHECK(!catalogue_finished.load());  // still blocked: the save did not wait on it
    SettingsStore read_settings(settings_path);
    OperationHistory read_history(history_path, clock_stub);
    read_settings.load(L"");
    read_history.load();
    CHECK_EQ(read_settings.get().companion_host, std::string("203.0.113.9"));
    CHECK_EQ(read_settings.get().companion_port, static_cast<std::uint16_t>(28777));
    const auto keys = read_settings.get().profiles[0].keys;
    const auto it = keys.find("esp.enabled");
    CHECK(it != keys.end() && it->second == 0x70);
    bool found = false;
    for (const HistoryEntry& e : read_history.entries())
        if (e.text == "grant: Hełm x1") found = true;
    CHECK(found);

    SetEvent(unblock);
    catalogue.join();
    CloseHandle(unblock);
    remove_tree(dir);
}

TEST(stores_real_save_path_runs_when_the_catalogue_load_throws) {
    const std::wstring dir = make_temp_dir();
    const std::wstring settings_path = dir + L"\\settings.json";
    const std::wstring history_path = dir + L"\\history.json";

    SettingsStore settings(settings_path);
    OperationHistory history(history_path, clock_stub);
    settings.load(L"");
    history.load();

    // The item-catalogue worker ends with an exception (its own barrier contains it, like items_worker).
    std::atomic<bool> load_contained{true};
    std::thread catalogue([&] {
        load_contained = run_guarded("items: worker (test)", [] { throw std::runtime_error("catalogue boom"); });
    });
    catalogue.join();
    CHECK(!load_contained.load());  // the load failed...

    settings.update([](Settings& s) { s.companion_host = "198.51.100.4"; });
    history.add(HistoryResult::Failed, "po wyjątku");
    flush_both_stores(settings, history);  // ...but the stores still save

    SettingsStore read_settings(settings_path);
    read_settings.load(L"");
    CHECK_EQ(read_settings.get().companion_host, std::string("198.51.100.4"));
    OperationHistory read_history(history_path, clock_stub);
    read_history.load();
    bool found = false;
    for (const HistoryEntry& e : read_history.entries())
        if (e.text == "po wyjątku") found = true;
    CHECK(found);
    remove_tree(dir);
}

TEST(stores_a_failed_write_is_retried_and_does_not_block_the_other_store) {
    const std::wstring dir = make_temp_dir();
    const std::wstring sub = dir + L"\\sub";  // does not exist yet -> settings writes fail
    const std::wstring settings_path = sub + L"\\settings.json";
    const std::wstring history_path = dir + L"\\history.json";

    SettingsStore settings(settings_path);  // real_files: write_file_atomic into a missing directory fails
    OperationHistory history(history_path, clock_stub);
    settings.load(L"");  // no file -> defaults, marked dirty
    history.load();

    settings.update([](Settings& s) { s.companion_host = "192.0.2.50"; });
    history.add(HistoryResult::Ok, "obok błędu");

    flush_both_stores(settings, history);  // settings write fails; history must still be written

    // One store's failure did not block the other: the history file exists with its entry.
    {
        OperationHistory read_history(history_path, clock_stub);
        read_history.load();
        bool found = false;
        for (const HistoryEntry& e : read_history.entries())
            if (e.text == "obok błędu") found = true;
        CHECK(found);
    }
    // The settings file could not be written, so there is nothing to read back yet.
    std::string probe;
    CHECK(!paths::read_file(settings_path, probe));

    // The directory now exists: the SAME dirty settings value is retried and the next flush saves it.
    CreateDirectoryW(sub.c_str(), nullptr);
    flush_both_stores(settings, history);
    SettingsStore read_settings(settings_path);
    read_settings.load(L"");
    CHECK_EQ(read_settings.get().companion_host, std::string("192.0.2.50"));

    remove_tree(dir);
}
