#include "items/item_sources.hpp"

#include <algorithm>

#ifdef _WIN32
#include <windows.h>

#include <filesystem>
#endif

namespace kt::items {
namespace {
std::string between(const std::string& text, const std::string& open, const std::string& close) {
    const auto a = text.find(open);
    if (a == std::string::npos) return {};
    const auto b = text.find(close, a + open.size());
    if (b == std::string::npos) return {};
    std::string v = xml_unescape(text.substr(a + open.size(), b - a - open.size()));
    while (!v.empty() && (v.front() == ' ' || v.front() == '\n' || v.front() == '\r' || v.front() == '\t')) v.erase(0, 1);
    while (!v.empty() && (v.back() == ' ' || v.back() == '\n' || v.back() == '\r' || v.back() == '\t')) v.pop_back();
    return v;
}
}  // namespace

ModManifest parse_mod_manifest(const std::string& text) {
    return ModManifest{between(text, "<modid>", "</modid>"), between(text, "<name>", "</name>")};
}

#ifdef _WIN32
namespace fs = std::filesystem;
namespace {

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

PakRef ref_if_file(const fs::path& p) {
    std::error_code ec;
    if (fs::is_regular_file(p, ec)) return {p.wstring(), narrow(p.filename().wstring())};
    return {};
}

std::wstring exe_folder() {
    wchar_t exe[MAX_PATH * 2] = {};
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
    return n ? fs::path(std::wstring(exe, n)).parent_path().wstring() : std::wstring();
}

std::wstring local_app_data() {
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH * 2);
    return (n && n < MAX_PATH * 2) ? std::wstring(buf, n) : std::wstring();
}

}  // namespace

ItemLoadPlan discover_item_sources(const std::wstring& exe_dir_in, const std::wstring& kcdmp_dir_in) {
    ItemLoadPlan plan;
    std::error_code ec;
    fs::path dir = exe_dir_in.empty() ? fs::path(exe_folder()) : fs::path(exe_dir_in);
    fs::path data;
    for (int up = 0; up < 5 && !dir.empty(); ++up) {
        if (fs::is_regular_file(dir / L"Data" / L"Tables.pak", ec)) {
            data = dir / L"Data";
            break;
        }
        if (dir == dir.parent_path()) break;
        dir = dir.parent_path();
    }
    if (data.empty()) {
        plan.discovery_error = "Data\\Tables.pak not found next to the game executable (or up to four folders above it)";
        return plan;
    }
    plan.tables = ref_if_file(data / L"Tables.pak");
    plan.icons = ref_if_file(data / L"IPL_GameData.pak");
    const fs::path loc = data.parent_path() / L"Localization";
    plan.loc_en = ref_if_file(loc / L"English_xml.pak");
    plan.loc_pl = ref_if_file(loc / L"Polish_xml.pak");

    // KCD:MP server mods: the most recently updated server folder (servermods\<server>\), its mods in
    // folder-name order (the "NN_" prefixes KCD:MP gives them). cache\ holds raw downloads - skipped.
    const fs::path kcdmp = kcdmp_dir_in.empty() ? fs::path(local_app_data()) / L"KcdMp" : fs::path(kcdmp_dir_in);
    const fs::path servermods = kcdmp / L"servermods";
    if (!fs::is_directory(servermods, ec)) {
        plan.mods_note = "no KCD:MP server mods folder - base game items only";
        return plan;
    }
    fs::path best;
    fs::file_time_type best_time{};
    std::size_t servers = 0;
    // explicit increment(ec) loops: a range-for's operator++ throws on enumeration errors (a server
    // folder being replaced by KCD:MP while we list it), which would terminate the game (review I1)
    for (fs::directory_iterator it(servermods, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& e = *it;
        std::error_code ec2;
        if (!e.is_directory(ec2) || e.path().filename() == L"cache") continue;
        ++servers;
        const auto t = fs::last_write_time(e.path(), ec2);
        if (best.empty() || t > best_time) {
            best = e.path();
            best_time = t;
        }
    }
    if (best.empty()) {
        plan.mods_note = "KCD:MP server mods folder is empty - base game items only";
        return plan;
    }
    plan.mods_note = servers > 1 ? "server mods of " + std::to_string(servers) +
                                       " KCD:MP servers are on disk - showing the most recently updated folder, which "
                                       "may not be the server you are playing on"
                                 : "server mods: the KCD:MP server folder on disk (applies only on that server)";
    std::vector<fs::path> mod_dirs;
    for (fs::directory_iterator it(best, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (it->is_directory(ec2)) mod_dirs.push_back(it->path());
    }
    std::sort(mod_dirs.begin(), mod_dirs.end());
    for (const fs::path& md : mod_dirs) {
        ModRef m;
        m.folder = narrow(md.filename().wstring());
        std::string manifest;
        {
            std::string why;
            if (auto src = pak::open_file_source((md / L"mod.manifest").wstring(), why)) {
                const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(src->size(), 1u << 20));
                manifest.resize(n);
                if (n && !src->read(0, n, reinterpret_cast<std::uint8_t*>(manifest.data()))) manifest.clear();
            }
        }
        const ModManifest mf = parse_mod_manifest(manifest);
        m.modid = mf.modid.empty() ? m.folder : mf.modid;
        m.name = mf.name;
        const fs::path mdata = md / L"Data";
        if (fs::is_directory(mdata, ec)) {
            for (auto it = fs::recursive_directory_iterator(mdata, ec); it != fs::recursive_directory_iterator();
                 it.increment(ec)) {
                if (ec) break;
                std::wstring ext = it->path().extension().wstring();
                for (auto& c : ext)
                    if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + 32);
                std::error_code ec2;
                if (it->is_regular_file(ec2) && ext == L".pak") m.data_paks.push_back(ref_if_file(it->path()));
            }
            std::sort(m.data_paks.begin(), m.data_paks.end(), [](const PakRef& a, const PakRef& b) { return a.path < b.path; });
        }
        m.loc_en = ref_if_file(md / L"Localization" / L"English_xml.pak");
        m.loc_pl = ref_if_file(md / L"Localization" / L"Polish_xml.pak");
        plan.mods.push_back(std::move(m));
    }
    return plan;
}

PakOpener file_pak_opener() {
    return [](const std::wstring& path, std::string& why) { return pak::open_file_source(path, why); };
}
#endif

}  // namespace kt::items
