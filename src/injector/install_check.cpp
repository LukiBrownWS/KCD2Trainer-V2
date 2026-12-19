#include "injector/install_check.hpp"

#include <cstring>
#include <cwctype>
#include <vector>

namespace kt::injector {
namespace {

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

// "C:\Games\KCD2\KingdomCome.exe" -> {"c:", "games", "kcd2"}; the file name is dropped.
std::vector<std::wstring> folder_parts(const std::wstring& path) {
    std::vector<std::wstring> parts;
    std::wstring current;
    for (wchar_t c : path) {
        if (c == L'\\' || c == L'/') {
            if (!current.empty()) parts.push_back(lower(current));
            current.clear();
        } else {
            current += c;
        }
    }
    return parts;  // `current` is the file name
}

// Original-case folder path of `path` without the file name, with the last `up` folders removed;
// empty when there is nothing left.
std::wstring folder_path(const std::wstring& path, int up) {
    std::wstring dir = path;
    for (int i = 0; i <= up; ++i) {
        size_t cut = dir.find_last_of(L"\\/");
        if (cut == std::wstring::npos) return std::wstring();
        dir.resize(cut);
    }
    return dir;
}

bool is_prefix(const std::vector<std::wstring>& shorter, const std::vector<std::wstring>& longer) {
    if (shorter.size() > longer.size()) return false;
    for (size_t i = 0; i < shorter.size(); ++i)
        if (shorter[i] != longer[i]) return false;
    return true;
}

// ---- PE headers
std::uint32_t u16(const std::string& s, size_t o) {
    return static_cast<unsigned char>(s[o]) | (static_cast<std::uint32_t>(static_cast<unsigned char>(s[o + 1])) << 8);
}
std::uint32_t u32(const std::string& s, size_t o) { return u16(s, o) | (u16(s, o + 2) << 16); }

struct Section {
    char name[8];
    std::uint32_t virtual_size;
    std::uint32_t virtual_address;
};
struct Pe {
    bool ok = false;
    std::uint32_t stamp = 0, image_size = 0;
    std::vector<Section> sections;
};

// The fields that identify a build, from the headers at the start of a 64-bit image.
Pe parse_pe64(const std::string& head) {
    Pe pe;
    if (!is_pe64(head)) return pe;
    const size_t nt = u32(head, 0x3C);
    if (nt + 24 > head.size()) return pe;  // is_pe64 only guarantees the signature and the machine field
    const size_t opt = nt + 24;
    const size_t opt_size = u16(head, nt + 20);
    const size_t count = u16(head, nt + 6);
    const size_t table = opt + opt_size;
    if (opt_size < 64 || opt + 64 > head.size() || u16(head, opt) != 0x20B) return pe;  // PE32+
    if (count > 96 || table + count * 40 > head.size()) return pe;
    pe.stamp = u32(head, nt + 8);
    pe.image_size = u32(head, opt + 56);
    for (size_t i = 0; i < count; ++i) {
        Section s{};
        std::memcpy(s.name, head.data() + table + i * 40, 8);
        s.virtual_size = u32(head, table + i * 40 + 8);
        s.virtual_address = u32(head, table + i * 40 + 12);
        pe.sections.push_back(s);
    }
    pe.ok = pe.image_size != 0;
    return pe;
}

}  // namespace

std::wstring strip_extended_prefix(const std::wstring& path) {
    if (path.rfind(L"\\\\?\\UNC\\", 0) == 0) return L"\\\\" + path.substr(8);
    if (path.rfind(L"\\\\?\\", 0) == 0) return path.substr(4);
    return path;
}

InstallCheck verify_install(const std::wstring& exe_path, const std::wstring& whgame_path,
                            const FileLookup& file_exists, const PathResolver& resolve) {
    InstallCheck out;
    if (exe_path.empty()) { out.reason = L"the game's executable path could not be read"; return out; }
    if (whgame_path.empty()) { out.reason = L"WHGame.dll is not loaded in the process"; return out; }

    auto real = [&](const std::wstring& path) { return strip_extended_prefix(resolve ? resolve(path) : path); };
    out.exe_path = real(exe_path);
    out.engine_path = real(whgame_path);
    if (out.exe_path.empty() || out.engine_path.empty()) {
        out.retry = true;
        out.reason = L"cannot resolve " + (out.exe_path.empty() ? exe_path : whgame_path);
        return out;
    }

    // The install is the nearest folder, from the executable's folder upwards, that holds the game data.
    for (int up = 0;; ++up) {
        const std::wstring folder = folder_path(out.exe_path, up);
        if (folder.empty()) break;
        if (file_exists(folder + L"\\Data\\Scripts.pak")) {
            out.root = folder;
            break;
        }
    }
    if (out.root.empty()) {
        out.reason = L"no Data\\Scripts.pak in the executable's folder or in any folder above it";
        return out;
    }
    if (!is_prefix(folder_parts(out.root + L"\\x"), folder_parts(out.engine_path))) {
        out.reason = L"WHGame.dll was loaded from outside the install that holds the executable";
        return out;
    }
    out.ok = true;
    return out;
}

bool is_pe64(const std::string& head) {
    auto u8 = [&](size_t i) { return static_cast<unsigned char>(head[i]); };
    if (head.size() < 0x40 || u8(0) != 'M' || u8(1) != 'Z') return false;
    const size_t pe = u8(0x3C) | (u8(0x3D) << 8) | (u8(0x3E) << 16) | (static_cast<size_t>(u8(0x3F)) << 24);
    if (pe > head.size() || head.size() - pe < 6) return false;
    if (u8(pe) != 'P' || u8(pe + 1) != 'E' || u8(pe + 2) != 0 || u8(pe + 3) != 0) return false;
    return u8(pe + 4) == 0x64 && u8(pe + 5) == 0x86;  // IMAGE_FILE_MACHINE_AMD64 (0x8664), little endian
}

std::uint32_t pe_image_size(const std::string& head) {
    const Pe pe = parse_pe64(head);
    return pe.ok ? pe.image_size : 0;
}

bool same_build(const std::string& mapped_head, const std::string& disk_head) {
    const Pe a = parse_pe64(mapped_head), b = parse_pe64(disk_head);
    if (!a.ok || !b.ok) return false;
    if (a.stamp != b.stamp || a.image_size != b.image_size || a.sections.size() != b.sections.size()) return false;
    for (size_t i = 0; i < a.sections.size(); ++i) {
        const Section &x = a.sections[i], &y = b.sections[i];
        if (std::memcmp(x.name, y.name, 8) != 0 || x.virtual_size != y.virtual_size || x.virtual_address != y.virtual_address)
            return false;
    }
    return true;
}

bool is_trainer_module_name(const std::wstring& module_name) {
    return lower(module_name).rfind(L"kcd2trainer", 0) == 0;
}

}  // namespace kt::injector
