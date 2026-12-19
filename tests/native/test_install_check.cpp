#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "injector/install_check.hpp"
#include "test.hpp"

using kt::injector::is_pe64;
using kt::injector::is_trainer_module_name;
using kt::injector::pe_image_size;
using kt::injector::same_build;
using kt::injector::strip_extended_prefix;
using kt::injector::verify_install;

namespace {

// A file system with exactly these files.
auto files(std::set<std::wstring> present) {
    return [present = std::move(present)](const std::wstring& path) { return present.count(path) > 0; };
}

// A path resolver that follows these links (folder prefix -> target), the way a junction does.
auto links(std::map<std::wstring, std::wstring> table) {
    return [table = std::move(table)](const std::wstring& path) -> std::wstring {
        for (const auto& [from, to] : table)
            if (path.rfind(from, 0) == 0) return to + path.substr(from.size());
        return path;
    };
}

struct Sec {
    const char* name;
    std::uint32_t va, size;
};

// The headers of a 64-bit image: machine AMD64, the given time stamp, size of image, image base and sections.
std::string make_pe(std::uint32_t stamp, std::uint32_t image_size, std::uint64_t image_base, const std::vector<Sec>& sections,
                    std::uint16_t magic = 0x20B) {
    std::string h(0x400, '\0');
    auto put = [&](size_t at, std::uint64_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) h[at + i] = static_cast<char>((v >> (8 * i)) & 0xFF);
    };
    h[0] = 'M';
    h[1] = 'Z';
    put(0x3C, 0x80, 4);               // e_lfanew
    std::memcpy(&h[0x80], "PE\0\0", 4);
    put(0x84, 0x8664, 2);             // machine
    put(0x86, sections.size(), 2);    // NumberOfSections
    put(0x88, stamp, 4);              // TimeDateStamp
    put(0x94, 0xF0, 2);               // SizeOfOptionalHeader
    const size_t opt = 0x98;
    put(opt, magic, 2);
    put(opt + 24, image_base, 8);
    put(opt + 56, image_size, 4);
    const size_t table = opt + 0xF0;
    for (size_t i = 0; i < sections.size(); ++i) {
        std::strncpy(&h[table + i * 40], sections[i].name, 8);
        put(table + i * 40 + 8, sections[i].size, 4);
        put(table + i * 40 + 12, sections[i].va, 4);
    }
    return h;
}

const std::vector<Sec> kSections = {{".text", 0x1000, 0x3a9bbaa}, {".rdata", 0x3a9d000, 0xef86e0}, {".data", 0x4996000, 0xdb0940}};

std::string pe_header(unsigned char machine_lo, unsigned char machine_hi) {
    std::string h(0x100, '\0');
    h[0] = 'M';
    h[1] = 'Z';
    h[0x3C] = static_cast<char>(0x80);  // e_lfanew
    h[0x80] = 'P';
    h[0x81] = 'E';
    h[0x84] = static_cast<char>(machine_lo);
    h[0x85] = static_cast<char>(machine_hi);
    return h;
}

}  // namespace

TEST(game_pass_layout_is_accepted) {
    const std::wstring root = L"C:\\XboxGames\\Kingdom Come- Deliverance II\\Content";
    auto r = verify_install(root + L"\\KingdomCome.exe", root + L"\\WHGame.dll", files({root + L"\\Data\\Scripts.pak"}));
    CHECK(r.ok);
    CHECK(r.root == root);
}

TEST(any_drive_and_folder_is_accepted) {
    const std::wstring root = L"D:\\Games\\KCD2";
    auto r = verify_install(root + L"\\KingdomCome.exe", root + L"\\WHGame.dll", files({root + L"\\Data\\Scripts.pak"}));
    CHECK(r.ok);
    CHECK(r.root == root);
}

TEST(steam_style_layout_with_data_two_folders_up_is_accepted) {
    const std::wstring root = L"E:\\SteamLibrary\\steamapps\\common\\KingdomComeDeliverance2";
    const std::wstring bin = root + L"\\Bin\\Win64MasterMasterSteamPGO";
    auto r = verify_install(bin + L"\\KingdomCome.exe", bin + L"\\WHGame.dll", files({root + L"\\Data\\Scripts.pak"}));
    CHECK(r.ok);
    CHECK(r.root == root);
}

TEST(paths_compare_case_insensitively_and_with_forward_slashes) {
    auto r = verify_install(L"c:/games/kcd2/KINGDOMCOME.EXE", L"C:\\Games\\KCD2\\whgame.dll", files({L"c:/games/kcd2\\Data\\Scripts.pak"}));
    CHECK(r.ok);
}

TEST(whgame_in_a_child_folder_of_the_exe_is_accepted) {
    const std::wstring root = L"C:\\Game";
    auto r = verify_install(root + L"\\KingdomCome.exe", root + L"\\Assets\\WHGame.dll", files({root + L"\\Data\\Scripts.pak"}));
    CHECK(r.ok);
}

TEST(a_process_without_whgame_is_rejected) {
    auto r = verify_install(L"C:\\Game\\KingdomCome.exe", L"", files({L"C:\\Game\\Data\\Scripts.pak"}));
    CHECK(!r.ok);
    CHECK(!r.reason.empty());
}

TEST(a_process_without_a_path_is_rejected) {
    auto r = verify_install(L"", L"C:\\Game\\WHGame.dll", files({L"C:\\Game\\Data\\Scripts.pak"}));
    CHECK(!r.ok);
}

TEST(whgame_from_another_folder_is_rejected) {
    auto r = verify_install(L"C:\\Game\\KingdomCome.exe", L"C:\\Other\\Place\\WHGame.dll", files({L"C:\\Game\\Data\\Scripts.pak"}));
    CHECK(!r.ok);
    CHECK(!r.retry);
    CHECK(!r.reason.empty());
}

TEST(an_install_without_game_data_is_rejected) {
    auto r = verify_install(L"C:\\Fake\\KingdomCome.exe", L"C:\\Fake\\WHGame.dll", files({}));
    CHECK(!r.ok);
    CHECK(r.root.empty());
}

TEST(game_data_found_only_below_the_exe_does_not_count) {
    auto r = verify_install(L"C:\\Fake\\KingdomCome.exe", L"C:\\Fake\\WHGame.dll", files({L"C:\\Fake\\Sub\\Data\\Scripts.pak"}));
    CHECK(!r.ok);
}

TEST(an_exe_at_the_drive_root_does_not_walk_off_the_path) {
    auto r = verify_install(L"C:\\KingdomCome.exe", L"C:\\WHGame.dll", files({}));
    CHECK(!r.ok);
    r = verify_install(L"C:\\KingdomCome.exe", L"C:\\WHGame.dll", files({L"C:\\Data\\Scripts.pak"}));
    CHECK(r.ok);
}

TEST(is_pe64_accepts_only_a_64_bit_image) {
    CHECK(is_pe64(pe_header(0x64, 0x86)));
    CHECK(!is_pe64(pe_header(0x4C, 0x01)));  // 32-bit x86
    CHECK(!is_pe64(std::string("not an executable at all, just text bytes padded out to be long enough......")));
    CHECK(!is_pe64(std::string()));
    std::string no_pe = pe_header(0x64, 0x86);
    no_pe[0x80] = 'X';
    CHECK(!is_pe64(no_pe));
    std::string truncated = pe_header(0x64, 0x86).substr(0, 0x83);
    CHECK(!is_pe64(truncated));
    std::string far_pointer = pe_header(0x64, 0x86);
    far_pointer[0x3F] = static_cast<char>(0x7F);  // e_lfanew far outside the bytes we have
    CHECK(!is_pe64(far_pointer));
}

// ---- where WHGame.dll may be: anywhere inside the install that holds the executable

TEST(whgame_in_a_sibling_folder_of_the_exe_is_accepted) {
    const std::wstring root = L"D:\\Games\\KCD2";
    auto r = verify_install(root + L"\\Bin\\Win64\\KingdomCome.exe", root + L"\\Engine\\WHGame.dll", files({root + L"\\Data\\Scripts.pak"}));
    CHECK(r.ok);
    CHECK(r.root == root);
}

TEST(whgame_in_the_install_root_while_the_exe_is_deep_is_accepted) {
    const std::wstring root = L"C:\\Game";
    auto r = verify_install(root + L"\\Bin\\A\\B\\C\\D\\KingdomCome.exe", root + L"\\WHGame.dll", files({root + L"\\Data\\Scripts.pak"}));
    CHECK(r.ok);  // five folders apart: no distance limit
    CHECK(r.root == root);
}

TEST(whgame_deep_inside_the_install_is_accepted) {
    const std::wstring root = L"C:\\Game";
    auto r = verify_install(root + L"\\KingdomCome.exe", root + L"\\a\\b\\c\\d\\e\\f\\WHGame.dll", files({root + L"\\Data\\Scripts.pak"}));
    CHECK(r.ok);
}

TEST(game_data_many_folders_above_the_exe_is_found) {
    const std::wstring root = L"F:\\Library\\KCD2";
    auto r = verify_install(root + L"\\x\\y\\z\\u\\v\\w\\KingdomCome.exe", root + L"\\x\\y\\z\\u\\v\\w\\WHGame.dll", files({root + L"\\Data\\Scripts.pak"}));
    CHECK(r.ok);
    CHECK(r.root == root);
}

TEST(the_nearest_install_wins_over_a_marker_higher_up) {
    // Data\Scripts.pak at C:\ too: the install is still C:\Games\KCD2, so a DLL elsewhere on C:\ does not belong to it.
    auto data = files({L"C:\\Games\\KCD2\\Data\\Scripts.pak", L"C:\\Data\\Scripts.pak"});
    auto r = verify_install(L"C:\\Games\\KCD2\\Bin\\KingdomCome.exe", L"C:\\Other\\WHGame.dll", data);
    CHECK(!r.ok);
    r = verify_install(L"C:\\Games\\KCD2\\Bin\\KingdomCome.exe", L"C:\\Games\\KCD2\\Engine\\WHGame.dll", data);
    CHECK(r.ok);
    CHECK(r.root == L"C:\\Games\\KCD2");
}

TEST(a_folder_that_only_shares_the_name_start_is_not_inside_the_install) {
    auto r = verify_install(L"C:\\Games\\KCD2\\KingdomCome.exe", L"C:\\Games\\KCD2-copy\\WHGame.dll", files({L"C:\\Games\\KCD2\\Data\\Scripts.pak"}));
    CHECK(!r.ok);
    r = verify_install(L"C:\\Games\\KCD2\\KingdomCome.exe", L"C:\\Games\\KCD2.old\\WHGame.dll", files({L"C:\\Games\\KCD2\\Data\\Scripts.pak"}));
    CHECK(!r.ok);
}

TEST(whgame_of_another_install_is_rejected) {
    auto data = files({L"C:\\A\\Data\\Scripts.pak", L"C:\\B\\Data\\Scripts.pak"});
    auto r = verify_install(L"C:\\A\\KingdomCome.exe", L"C:\\B\\WHGame.dll", data);
    CHECK(!r.ok);
    CHECK(!r.retry);
}

// ---- the real Game Pass case, from the loader log of the first test in the game

TEST(game_pass_package_junction_spelling_is_accepted) {
    // The kernel reports the process image with the resolved path; the module list spells the package
    // folder through a junction (C:\Program Files\WindowsApps\<package> -> the XboxGames folder).
    const std::wstring content = L"C:\\XboxGames\\Kingdom Come- Deliverance II\\Content";
    const std::wstring package = L"C:\\Program Files\\WindowsApps\\DeepSilver.77536C3FE941_1.5.6.0_x64__hmv7qcest37me";
    auto resolve = links({{package, content}});
    auto r = verify_install(content + L"\\KingdomCome.exe", package + L"\\WHGame.dll", files({content + L"\\Data\\Scripts.pak"}), resolve);
    CHECK(r.ok);
    CHECK(r.root == content);
    CHECK(r.engine_path == content + L"\\WHGame.dll");  // what the loader then reads and logs
    CHECK(r.exe_path == content + L"\\KingdomCome.exe");
}

TEST(the_same_game_without_resolving_the_junction_is_the_original_defect) {
    const std::wstring content = L"C:\\XboxGames\\Kingdom Come- Deliverance II\\Content";
    const std::wstring package = L"C:\\Program Files\\WindowsApps\\DeepSilver.77536C3FE941_1.5.6.0_x64__hmv7qcest37me";
    auto r = verify_install(content + L"\\KingdomCome.exe", package + L"\\WHGame.dll", files({content + L"\\Data\\Scripts.pak"}));
    CHECK(!r.ok);  // two spellings of one folder look like two folders: why the loader resolves paths first
}

TEST(the_exe_spelled_through_the_junction_and_the_dll_resolved_is_accepted) {
    const std::wstring content = L"C:\\XboxGames\\KCD2\\Content";
    const std::wstring package = L"C:\\Program Files\\WindowsApps\\Pkg";
    auto r = verify_install(package + L"\\KingdomCome.exe", package + L"\\Assets\\WHGame.dll", files({content + L"\\Data\\Scripts.pak"}),
                            links({{package, content}}));
    CHECK(r.ok);
    CHECK(r.root == content);
}

TEST(a_dll_behind_a_link_to_another_install_is_rejected) {
    auto resolve = links({{L"C:\\Link", L"C:\\Elsewhere"}});
    auto r = verify_install(L"C:\\Game\\KingdomCome.exe", L"C:\\Link\\WHGame.dll", files({L"C:\\Game\\Data\\Scripts.pak"}), resolve);
    CHECK(!r.ok);
}

TEST(the_extended_path_prefix_from_the_system_is_ignored) {
    auto resolve = [](const std::wstring& path) { return L"\\\\?\\" + path; };
    auto r = verify_install(L"C:\\Game\\KingdomCome.exe", L"C:\\Game\\WHGame.dll", files({L"C:\\Game\\Data\\Scripts.pak"}), resolve);
    CHECK(r.ok);
    CHECK(r.root == L"C:\\Game");
    CHECK(r.engine_path == L"C:\\Game\\WHGame.dll");
}

TEST(a_path_that_cannot_be_resolved_leaves_the_check_undecided) {
    auto unresolved = [](const std::wstring& path) { return path.find(L"WHGame") != std::wstring::npos ? std::wstring() : path; };
    auto r = verify_install(L"C:\\Game\\KingdomCome.exe", L"C:\\Game\\WHGame.dll", files({L"C:\\Game\\Data\\Scripts.pak"}), unresolved);
    CHECK(!r.ok);
    CHECK(r.retry);  // not a verdict: the loader asks again instead of giving up on the process
    CHECK(!r.reason.empty());
}

TEST(strip_extended_prefix_handles_drive_and_network_paths) {
    CHECK(strip_extended_prefix(L"\\\\?\\C:\\Games\\x.dll") == L"C:\\Games\\x.dll");
    CHECK(strip_extended_prefix(L"\\\\?\\UNC\\host\\share\\x.dll") == L"\\\\host\\share\\x.dll");
    CHECK(strip_extended_prefix(L"C:\\Games\\x.dll") == L"C:\\Games\\x.dll");
    CHECK(strip_extended_prefix(L"") == L"");
}

// ---- tying the file on disk to the image mapped in the process

TEST(the_same_build_is_recognised_although_the_system_moved_the_image) {
    const std::string disk = make_pe(0x6a391f7b, 0x5bf2000, 0x180000000, kSections);
    const std::string mapped = make_pe(0x6a391f7b, 0x5bf2000, 0x7ffabba10000, kSections);  // relocated: another ImageBase
    CHECK(same_build(mapped, disk));
    CHECK(pe_image_size(mapped) == 0x5bf2000);
}

TEST(a_different_build_is_not_the_same_image) {
    const std::string disk = make_pe(0x6a391f7b, 0x5bf2000, 0x180000000, kSections);
    CHECK(!same_build(make_pe(0x6a391f7c, 0x5bf2000, 0x180000000, kSections), disk));  // time stamp
    CHECK(!same_build(make_pe(0x6a391f7b, 0x5bf3000, 0x180000000, kSections), disk));  // size of image
    std::vector<Sec> moved = kSections;
    moved[1].va += 0x1000;
    CHECK(!same_build(make_pe(0x6a391f7b, 0x5bf2000, 0x180000000, moved), disk));  // section address
    std::vector<Sec> renamed = kSections;
    renamed[2].name = ".bss";
    CHECK(!same_build(make_pe(0x6a391f7b, 0x5bf2000, 0x180000000, renamed), disk));  // section name
    std::vector<Sec> fewer(kSections.begin(), kSections.begin() + 2);
    CHECK(!same_build(make_pe(0x6a391f7b, 0x5bf2000, 0x180000000, fewer), disk));  // section count
}

TEST(headers_that_are_not_a_readable_64_bit_image_are_never_the_same_build) {
    const std::string good = make_pe(1, 0x1000, 0x180000000, kSections);
    CHECK(!same_build(good, std::string()));
    CHECK(!same_build(std::string(), good));
    CHECK(!same_build(std::string(0x400, 'x'), std::string(0x400, 'x')));  // equal garbage is still garbage
    CHECK(!same_build(make_pe(1, 0x1000, 0x180000000, kSections, 0x10B), make_pe(1, 0x1000, 0x180000000, kSections, 0x10B)));  // PE32
    CHECK(!same_build(good.substr(0, 0x190), good));  // the section table is cut off
    CHECK(!same_build(make_pe(1, 0, 0x180000000, kSections), make_pe(1, 0, 0x180000000, kSections)));  // no size of image
    CHECK(pe_image_size(std::string(0x400, 'x')) == 0);
    CHECK(pe_image_size(std::string()) == 0);
}

// ---- V2 addition: the "a trainer is already loaded" guard must recognize both v1 and v2 DLL names

TEST(is_trainer_module_name_recognizes_both_v1_and_v2_dll_names) {
    CHECK(is_trainer_module_name(L"KCD2Trainer.dll"));
    CHECK(is_trainer_module_name(L"KCD2Trainer-V2.dll"));
    CHECK(is_trainer_module_name(L"kcd2trainer-v2.dll"));
    CHECK(!is_trainer_module_name(L"WHGame.dll"));
}
