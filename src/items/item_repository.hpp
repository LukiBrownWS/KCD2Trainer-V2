// ItemRepository: loads the item data from disk and hands out immutable snapshots.
//  - load() runs on the repository's own worker thread (started by trainer_entry.cpp), never on
//    the game's threads or in an ImGui callback; snapshot()/status() are cheap and thread-safe.
//  - Sources: the game's Tables.pak (item.xml + item__*.xml + type tables), the localization paks
//    (English_xml.pak / Polish_xml.pak: text_ui_items.xml), and KCD:MP server mods
//    (%LOCALAPPDATA%\KcdMp\servermods\<server>\<NN_mod>\Data\*.pak with Libs/Tables/item/item__*.xml
//    and the mod's own Localization\*_xml.pak) - all local files, read-only; no GameEngine attach.
//  - Exports are queued by the UI and written by the worker (process_exports()).
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "items/item_database.hpp"
#include "items/item_search.hpp"
#include "items/item_templates.hpp"
#include "pak/zip_archive.hpp"

namespace kt::items {

struct IconAtlas;  // items/item_icons.hpp

struct PakRef {
    std::wstring path;    // empty = not available
    std::string display;  // file name only (no user paths in UI or logs)
};

struct ModRef {
    std::string modid;   // from mod.manifest (<modid>), else the folder name
    std::string name;    // from mod.manifest (<name>), may be empty
    std::string folder;  // e.g. 03_aotc_miecze
    std::vector<PakRef> data_paks;
    PakRef loc_en, loc_pl;
};

struct ItemLoadPlan {
    std::string discovery_error;  // non-empty: nothing to load, say why
    PakRef tables, loc_en, loc_pl;
    PakRef icons;                 // IPL_GameData.pak; optional
    std::vector<ModRef> mods;     // load order
    std::string mods_note;        // e.g. why no server mods were found
};

using PakOpener = std::function<std::unique_ptr<pak::IByteSource>(const std::wstring& path, std::string& why)>;

struct LoadedItems {
    LoadedItems() = default;
    // `index` refers to `db` inside this same object: never copy or move it (review M10).
    LoadedItems(const LoadedItems&) = delete;
    LoadedItems& operator=(const LoadedItems&) = delete;
    ItemDatabase db;
    std::unique_ptr<ItemSearchIndex> index;  // over `db` (same object, never moved after construction)
    std::size_t mods_total = 0;
    std::size_t mods_with_items = 0;
    std::vector<std::string> notes;  // non-fatal problems: missing localization, unreadable mod paks, ...
    std::string game_data_label;     // for exports
};

enum class RepoState { Idle, Loading, Ready, Failed };

struct RepoStatus {
    RepoState state = RepoState::Idle;
    std::string message;         // what is happening / why it failed
    std::string export_message;  // result of the last export
};

// Writes `text` as `file_name` somewhere sensible; path_shown is what the UI may display.
using ExportWriter =
    std::function<bool(const std::string& file_name, const std::string& text, std::string& path_shown, std::string& why)>;

class ItemRepository {
public:
    // `cancelled` is polled between sources; when it returns true the load stops as Failed.
    void load(const ItemLoadPlan& plan, const PakOpener& open, const std::function<bool()>& cancelled = nullptr);
    void fail(std::string reason);  // e.g. the worker caught an exception while loading
    void report_export_error(std::string message);  // an export failed; the loaded data stays usable
    RepoStatus status() const;
    std::shared_ptr<const LoadedItems> snapshot() const;
    // Worker side, after load(): reads the icons of the loaded items. Returns one line for the log.
    std::string load_icons(const ItemLoadPlan& plan, const PakOpener& open, const std::function<bool()>& cancelled = nullptr);
    std::shared_ptr<const IconAtlas> icons() const;  // null until loaded, or when there are none

    void request_export(std::vector<std::string> ids, ExportFormat fmt);  // any thread (the UI)
    // Worker side: writes the oldest queued export. false when nothing was queued.
    bool process_exports(const ExportWriter& write, int year, int month, int day, int hour, int minute, int second,
                         int millisecond);

private:
    void set_status(RepoState s, std::string message);

    mutable std::mutex mutex_;
    RepoStatus status_;
    std::shared_ptr<const LoadedItems> loaded_;
    std::shared_ptr<const IconAtlas> icons_;
    struct ExportJob {
        std::vector<std::string> ids;
        ExportFormat fmt;
    };
    std::vector<ExportJob> exports_;
};

}  // namespace kt::items
