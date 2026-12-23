#include "items/item_repository.hpp"

#include <algorithm>

#include "items/item_icons.hpp"

namespace kt::items {
namespace {

constexpr const char* kItemDir = "libs/tables/item/";
// Server mods are downloaded from whichever server the player joined: untrusted input. Bounded.
constexpr std::uint64_t kModEntryCap = 16ull << 20;   // one item table file
constexpr std::uint64_t kModTotalCap = 256ull << 20;  // all server-mod item tables together

// The game's own type tables used for classification (Libs/Tables/item/<name>.xml, KCD2 1.5.6).
constexpr std::string_view kTypeTables[] = {
    "weapon_class", "weapon_sub_class", "food_type", "food_subtype", "ammo_class", "crafting_material_type",
    "document_class", "misc_type", "dice_badge_type", "ointment_item_type", "npc_tool_type", "armor_type"};

std::string file_part(const std::string& lower_path) {
    const auto slash = lower_path.rfind('/');
    return slash == std::string::npos ? lower_path : lower_path.substr(slash + 1);
}

bool in_item_dir(const pak::ZipEntry& e) {
    return e.lower_name.rfind(kItemDir, 0) == 0 && e.lower_name.find('/', std::string(kItemDir).size()) == std::string::npos &&
           e.lower_name.size() > 4 && e.lower_name.compare(e.lower_name.size() - 4, 4, ".xml") == 0;
}

bool is_item_table(const std::string& file) { return file == "item.xml" || file.rfind("item__", 0) == 0; }

bool is_type_table(const std::string& file) {
    for (auto t : kTypeTables) {
        const std::string base = std::string(t);
        if (file == base + ".xml" || (file.rfind(base + "__", 0) == 0)) return true;
    }
    return false;
}

bool open_archive(const PakRef& ref, const PakOpener& open, pak::ZipArchive& zip, std::string& why) {
    if (ref.path.empty()) {
        why = "not found";
        return false;
    }
    std::string open_why;
    auto src = open(ref.path, open_why);
    if (!src) {
        why = open_why;
        return false;
    }
    return zip.open(std::move(src), why);
}

// Reads every *.xml entry of a localization pak whose name starts with `prefix` into `table`.
// Later entries win (a mod's text overrides the base game's).
std::size_t merge_localization(const PakRef& ref, const PakOpener& open, const std::string& prefix_a,
                               const std::string& prefix_b, LocalizationTable& table, std::vector<std::string>& notes,
                               const std::string& who, std::uint64_t entry_cap = 64ull << 20,
                               std::uint64_t* budget_used = nullptr, std::uint64_t budget = 0) {
    if (ref.path.empty()) return 0;
    pak::ZipArchive zip;
    std::string why;
    if (!open_archive(ref, open, zip, why)) {
        notes.push_back(who + ref.display + " unreadable (" + why + ") - names fall back to internal names");
        return 0;
    }
    std::size_t files = 0;
    for (const auto& e : zip.entries()) {
        const std::string f = file_part(e.lower_name);
        if (f.size() < 5 || f.compare(f.size() - 4, 4, ".xml") != 0) continue;
        if (f != prefix_a && (prefix_b.empty() || f.rfind(prefix_b, 0) != 0)) continue;
        if (budget_used && *budget_used + e.size > budget) {
            notes.push_back(who + e.name + " skipped - server-mod data over the " + std::to_string(budget >> 20) +
                            " MiB budget");
            continue;
        }
        std::string text;
        if (!zip.read_text(e, text, why, entry_cap)) {
            notes.push_back(who + ref.display + ": " + why);
            continue;
        }
        if (budget_used) *budget_used += text.size();
        for (auto& [k, v] : parse_localization_table(text)) table[k] = std::move(v);
        ++files;
    }
    return files;
}

}  // namespace

void ItemRepository::set_status(RepoState s, std::string message) {
    std::lock_guard<std::mutex> lock(mutex_);
    status_.state = s;
    status_.message = std::move(message);
}

RepoStatus ItemRepository::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

std::shared_ptr<const LoadedItems> ItemRepository::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return loaded_;
}

std::shared_ptr<const IconAtlas> ItemRepository::icons() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return icons_;
}

std::string ItemRepository::load_icons(const ItemLoadPlan& plan, const PakOpener& open, const std::function<bool()>& cancelled) {
    const auto items = snapshot();
    if (!items) return "no items loaded - no icons";
    std::string summary;
    auto atlas = build_icon_atlas(plan, items->db, open, cancelled, summary);
    std::lock_guard<std::mutex> lock(mutex_);
    icons_ = std::move(atlas);
    return summary;
}

void ItemRepository::fail(std::string reason) { set_status(RepoState::Failed, std::move(reason)); }

void ItemRepository::report_export_error(std::string message) {
    std::lock_guard<std::mutex> lock(mutex_);
    status_.export_message = std::move(message);
}

void ItemRepository::load(const ItemLoadPlan& plan, const PakOpener& open, const std::function<bool()>& cancelled) {
    auto is_cancelled = [&] { return cancelled && cancelled(); };
    if (!plan.discovery_error.empty()) {
        set_status(RepoState::Failed, "item data not found: " + plan.discovery_error);
        return;
    }
    set_status(RepoState::Loading, "reading " + plan.tables.display);
    auto out = std::make_shared<LoadedItems>();
    std::vector<ItemSourceFile> files;
    ItemTypeTables tables;

    // 1. the base game's Tables.pak
    {
        pak::ZipArchive zip;
        std::string why;
        if (!open_archive(plan.tables, open, zip, why)) {
            set_status(RepoState::Failed, "cannot read " + plan.tables.display + ": " + why);
            return;
        }
        std::vector<const pak::ZipEntry*> items;
        for (const auto& e : zip.entries()) {
            if (!in_item_dir(e)) continue;
            const std::string f = file_part(e.lower_name);
            if (is_item_table(f)) items.push_back(&e);
            else if (is_type_table(f)) {
                std::string text;
                if (zip.read_text(e, text, why)) tables.add_table_xml(f, text);
                else out->notes.push_back(plan.tables.display + ": " + why);
            }
        }
        // item.xml first, then item__*.xml in name order (as V1 and the game's own patch naming do)
        std::sort(items.begin(), items.end(), [](const pak::ZipEntry* a, const pak::ZipEntry* b) {
            const bool am = file_part(a->lower_name) == "item.xml", bm = file_part(b->lower_name) == "item.xml";
            if (am != bm) return am;
            return a->lower_name < b->lower_name;
        });
        for (const pak::ZipEntry* e : items) {
            ItemSourceFile f;
            f.name = file_part(e->lower_name);
            f.archive_path = plan.tables.display + "/" + e->name;
            if (!zip.read_text(*e, f.text, why)) {
                out->notes.push_back(plan.tables.display + ": " + why);
                continue;
            }
            files.push_back(std::move(f));
        }
        if (files.empty()) {
            set_status(RepoState::Failed, plan.tables.display + " has no readable Libs/Tables/item/item*.xml");
            return;
        }
    }

    // 2. localization (base game, then each mod's own text overrides)
    LocalizationTable en, pl;
    if (plan.loc_en.path.empty()) out->notes.push_back("English_xml.pak not found - English names unavailable");
    if (plan.loc_pl.path.empty()) out->notes.push_back("Polish_xml.pak not found - Polish names unavailable");
    merge_localization(plan.loc_en, open, "text_ui_items.xml", "", en, out->notes, "");
    merge_localization(plan.loc_pl, open, "text_ui_items.xml", "", pl, out->notes, "");

    // 3. KCD:MP server mods, in load order
    out->mods_total = plan.mods.size();
    std::uint64_t mod_bytes = 0;
    for (const ModRef& mod : plan.mods) {
        if (is_cancelled()) {
            set_status(RepoState::Failed, "loading cancelled (trainer unloading)");
            return;
        }
        set_status(RepoState::Loading, "reading server mod " + mod.modid);
        const std::string origin = "server mod " + mod.modid;
        std::size_t mod_items = 0;
        for (const PakRef& pref : mod.data_paks) {
            pak::ZipArchive zip;
            std::string why;
            if (!open_archive(pref, open, zip, why)) {
                out->notes.push_back(origin + ": " + pref.display + " unreadable (" + why + ")");
                continue;
            }
            std::vector<const pak::ZipEntry*> items;
            for (const auto& e : zip.entries()) {
                if (!in_item_dir(e)) continue;
                const std::string f = file_part(e.lower_name);
                if (f.rfind("item__", 0) == 0) {
                    items.push_back(&e);
                } else if (f == "item.xml") {
                    out->notes.push_back(origin + ": " + pref.display + " ships a full item.xml (not an item__ patch) - "
                                         "not loaded");
                } else if (is_type_table(f)) {
                    std::string text;
                    if (mod_bytes + e.size > kModTotalCap) {
                        out->notes.push_back(origin + ": " + e.name + " skipped - over the server-mod budget");
                    } else if (zip.read_text(e, text, why, kModEntryCap)) {
                        mod_bytes += text.size();
                        tables.add_table_xml(f, text, true);
                    } else {
                        out->notes.push_back(origin + ": type table unreadable - " + why);
                    }
                }
            }
            std::sort(items.begin(), items.end(),
                      [](const pak::ZipEntry* a, const pak::ZipEntry* b) { return a->lower_name < b->lower_name; });
            for (const pak::ZipEntry* e : items) {
                ItemSourceFile f;
                f.name = file_part(e->lower_name);
                f.origin = origin;
                f.is_mod = true;
                f.archive_path = pref.display + "/" + e->name;
                if (mod_bytes + e->size > kModTotalCap) {
                    out->notes.push_back(origin + ": " + e->name + " skipped - server-mod item data over the " +
                                         std::to_string(kModTotalCap >> 20) + " MiB budget");
                    continue;
                }
                if (!zip.read_text(*e, f.text, why, kModEntryCap)) {
                    out->notes.push_back(origin + ": " + why);
                    continue;
                }
                mod_bytes += f.text.size();
                files.push_back(std::move(f));
                ++mod_items;
            }
        }
        merge_localization(mod.loc_en, open, "", "text", en, out->notes, origin + ": ", kModEntryCap, &mod_bytes, kModTotalCap);
        merge_localization(mod.loc_pl, open, "", "text", pl, out->notes, origin + ": ", kModEntryCap, &mod_bytes, kModTotalCap);
        out->mods_with_items += mod_items > 0;
    }
    if (!plan.mods_note.empty()) out->notes.push_back(plan.mods_note);

    if (is_cancelled()) {
        set_status(RepoState::Failed, "loading cancelled (trainer unloading)");
        return;
    }
    set_status(RepoState::Loading, "building the item index");
    out->db = build_item_database(files, tables, en.empty() ? nullptr : &en, pl.empty() ? nullptr : &pl);
    out->index = std::make_unique<ItemSearchIndex>(out->db);
    out->game_data_label = "KCD2 " + plan.tables.display +
                           (out->mods_with_items ? " + " + std::to_string(out->mods_with_items) + " KCD:MP server mod(s)" : "");
    const ItemLoadStats& s = out->db.stats();
    const std::string msg = std::to_string(out->db.records().size()) + " items from " + std::to_string(s.files_read) +
                            " table files" +
                            (s.mod_records ? " (" + std::to_string(s.mod_records) + " from " +
                                                 std::to_string(out->mods_with_items) + " server mods, " +
                                                 std::to_string(s.mod_overrides) + " overriding base items)"
                                           : std::string());
    {
        std::lock_guard<std::mutex> lock(mutex_);
        loaded_ = std::move(out);
        status_.state = RepoState::Ready;
        status_.message = msg;
    }
}

void ItemRepository::request_export(std::vector<std::string> ids, ExportFormat fmt) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (exports_.size() >= 8) {
        status_.export_message = "export queue full - wait for the previous export to finish";
        return;
    }
    exports_.push_back({std::move(ids), fmt});
    status_.export_message = "export queued";
}

bool ItemRepository::process_exports(const ExportWriter& write, int year, int month, int day, int hour, int minute,
                                     int second, int millisecond) {
    ExportJob job;
    std::shared_ptr<const LoadedItems> snap;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (exports_.empty()) return false;
        job = std::move(exports_.front());
        exports_.erase(exports_.begin());
        snap = loaded_;
    }
    std::string message;
    if (!snap) {
        message = "export failed: item data not loaded";
    } else {
        std::vector<const ItemRecord*> recs;
        std::size_t missing = 0;
        for (const auto& id : job.ids) {
            if (const ItemRecord* r = snap->db.find(id)) recs.push_back(r);
            else ++missing;
        }
        const std::string name = export_file_name(job.fmt, year, month, day, hour, minute, second, millisecond);
        std::string shown, why;
        if (recs.empty()) {
            message = "export skipped: none of the selected ids exist in the loaded data";
        } else if (write(name, export_items(recs, job.fmt, snap->game_data_label), shown, why)) {
            message = "exported " + std::to_string(recs.size()) + " item(s) to " + shown;
            if (missing) message += " (" + std::to_string(missing) + " id(s) not found, skipped)";
        } else {
            message = "export failed: " + why;
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    status_.export_message = message;
    return true;
}

}  // namespace kt::items
