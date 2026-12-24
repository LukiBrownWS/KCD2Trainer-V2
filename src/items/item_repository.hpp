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

#include "catalog/item_catalog.hpp"
#include "pak/zip_archive.hpp"

namespace kt::items {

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

// Writes `text` as `file_name` somewhere sensible; path_shown is what the UI may display.
using ExportWriter =
    std::function<bool(const std::string& file_name, const std::string& text, std::string& path_shown, std::string& why)>;

class ItemRepository final : public IItemCatalog {
public:
    // `cancelled` is polled between sources; when it returns true the load stops as Failed.
    void load(const ItemLoadPlan& plan, const PakOpener& open, const std::function<bool()>& cancelled = nullptr);
    void fail(std::string reason);  // e.g. the worker caught an exception while loading
    void report_export_error(std::string message);  // an export failed; the loaded data stays usable
    RepoStatus status() const override;
    std::shared_ptr<const LoadedItems> snapshot() const override;
    // Worker side, after load(): reads the icons of the loaded items. Returns one line for the log.
    std::string load_icons(const ItemLoadPlan& plan, const PakOpener& open, const std::function<bool()>& cancelled = nullptr);
    std::shared_ptr<const IconAtlas> icons() const override;

    void request_export(std::vector<std::string> ids, ExportFormat fmt) override;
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
