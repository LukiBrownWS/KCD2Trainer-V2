// Finding the item data on disk. Pure helpers here; discover_item_sources() (Windows) walks the
// real file system. No path containing the user's name is ever put into a log or the UI - only
// file names (PakRef::display).
#pragma once
#include <string>

#include "items/item_repository.hpp"

namespace kt::items {

struct ModManifest {
    std::string modid, name;
};
// <kcd_mod><info><name>..</name><modid>..</modid>... (KCD2 mod.manifest). Missing fields stay empty.
ModManifest parse_mod_manifest(const std::string& text);

#ifdef _WIN32
// exe_dir: the game executable's folder (Data\ and Localization\ are searched in it and up to four
// parents - Game Pass adds a Content level). kcdmp_dir: %LOCALAPPDATA%\KcdMp (its servermods\ is
// optional). Empty arguments mean "use the running process's exe" / "use %LOCALAPPDATA%\KcdMp".
ItemLoadPlan discover_item_sources(const std::wstring& exe_dir = {}, const std::wstring& kcdmp_dir = {});
// Opens files read-only with full sharing (pak::open_file_source).
PakOpener file_pak_opener();
#endif

}  // namespace kt::items
