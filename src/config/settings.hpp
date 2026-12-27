// The trainer's one configuration: %LOCALAPPDATA%\KCD2Trainer-V2\settings.json (companion address, item
// presets, saved places) and the operation history next to it (history.json).
//
// Both stores are thread-safe values in memory; files are touched only by load() at start and flush()
// on a worker thread - never by the UI, the render thread or the game's main thread.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/options.hpp"
#include "contracts/companion_config.hpp"

namespace kt {

struct PresetItem {
    std::string id;    // class GUID
    std::string name;  // shown when the item is not in the current catalogue
    int amount = 1;
    std::optional<int> quality, health;
    bool operator==(const PresetItem&) const = default;
};
struct ItemPreset {
    std::string name;
    std::vector<PresetItem> items;
    bool operator==(const ItemPreset&) const = default;
};
struct SavedPlace {
    std::string name;
    double x = 0, y = 0, z = 0;
    bool operator==(const SavedPlace&) const = default;
};

constexpr int kOptionProfiles = 3;

struct Settings {
    std::string companion_host;  // empty = no companion configured (CLIENT-1: the probe stays off, no fallback)
    std::uint16_t companion_port = kDefaultCompanionPort;
    std::vector<ItemPreset> presets;
    std::vector<SavedPlace> places;
    std::array<OptionProfile, kOptionProfiles> profiles = {default_profile(), default_profile(), default_profile()};
    int profile = 0;  // the one in use
    bool operator==(const Settings&) const = default;
    MpConfig mp_config() const;
};

std::string settings_to_json(const Settings& s);
// Unknown keys are ignored, invalid entries dropped. False (with the reason) only when `text` is not a
// JSON object at all.
bool settings_from_json(std::string_view text, Settings& out, std::string& why);

struct FileAccess {  // what load()/flush() use; the defaults are kt::paths' functions
    std::function<bool(const std::wstring&, std::string&)> read;
    std::function<bool(const std::wstring&, const std::string&)> write;
};
FileAccess real_files();

class SettingsStore {
public:
    SettingsStore(std::wstring path, FileAccess files = real_files()) : path_(std::move(path)), files_(std::move(files)) {}

    // Reads the file once. Without one, the older mp.ini (`legacy_mp_ini`, may be empty) is taken over.
    // A file that cannot be understood is copied aside (…\settings.json.bad), never lost. Returns a log line.
    std::string load(const std::wstring& legacy_mp_ini);
    Settings get() const;
    void update(const std::function<void(Settings&)>& change);
    // Writes when something changed since the last write. True when it wrote; `error` says why it could not.
    bool flush(std::string& error);

private:
    std::wstring path_;
    FileAccess files_;
    mutable std::mutex mutex_;
    Settings value_;
    bool dirty_ = false;
};

enum class HistoryResult { Ok, Unsure, Failed };
struct HistoryEntry {
    std::string time;  // "2026-12-22 14:03:07", local
    HistoryResult result = HistoryResult::Ok;
    std::string text;
    bool operator==(const HistoryEntry&) const = default;
};
constexpr std::size_t kHistoryMax = 500;

std::string history_to_json(const std::vector<HistoryEntry>& entries);
bool history_from_json(std::string_view text, std::vector<HistoryEntry>& out, std::string& why);

class OperationHistory {
public:
    OperationHistory(std::wstring path, std::function<std::string()> clock, FileAccess files = real_files())
        : path_(std::move(path)), clock_(std::move(clock)), files_(std::move(files)) {}
    std::string load();  // returns a log line ("" = nothing to say)
    void add(HistoryResult result, std::string text);
    std::vector<HistoryEntry> entries() const;  // newest first
    // The newest entry added since `seen` (which is brought up to date), if any. Loading a file adds none.
    std::optional<HistoryEntry> added_since(std::uint64_t& seen) const;
    void clear();
    bool flush(std::string& error);

private:
    std::wstring path_;
    std::function<std::string()> clock_;
    FileAccess files_;
    mutable std::mutex mutex_;
    std::vector<HistoryEntry> entries_;
    std::uint64_t added_ = 0;
    bool dirty_ = false;
};

}  // namespace kt
