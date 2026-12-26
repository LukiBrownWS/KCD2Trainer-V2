#include "test.hpp"

#include "data/link_store.hpp"
#include "data/link_code.hpp"

#include <string>

#ifdef _WIN32
#include <windows.h>
#include "core/paths.hpp"
#endif

using kt::format_link_record;
using kt::is_valid_link_code;
using kt::link_store_filename;
using kt::link_store_key;
using kt::parse_link_record;

TEST(link_store_key_is_lower_case_host_and_port) {
    CHECK_EQ(link_store_key("Example.COM", 7777), std::string("example.com:7777"));
    CHECK_EQ(link_store_key("203.0.113.7", 1), std::string("203.0.113.7:1"));
    CHECK(link_store_key("", 7777).empty());
}

TEST(link_store_filename_is_safe_and_stable_per_server) {
    const std::string a = link_store_filename("example.com:7777");
    const std::string b = link_store_filename("example.com:7778");
    CHECK(a != b);                                   // different server -> different file
    CHECK_EQ(a, link_store_filename("example.com:7777"));  // stable
    CHECK(a.ends_with(".code"));
    for (char c : a) {
        const bool safe = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '.';
        CHECK(safe);  // nothing a file system would reject or that could escape the directory
    }
}

TEST(parse_link_record_round_trips_a_good_record) {
    const std::string key = "example.com:7777";
    const std::string code = "ABCDEFGHJK";
    CHECK(is_valid_link_code(code));
    const std::string record = format_link_record(key, code);
    CHECK_EQ(parse_link_record(record, key), code);
}

TEST(parse_link_record_rejects_a_record_for_another_server) {
    const std::string record = format_link_record("example.com:7777", "ABCDEFGHJK");
    CHECK(parse_link_record(record, "example.com:7778").empty());  // filename collision guard
}

TEST(parse_link_record_treats_corruption_as_no_code) {
    const std::string key = "example.com:7777";
    CHECK(parse_link_record("", key).empty());
    CHECK(parse_link_record("garbage", key).empty());
    CHECK(parse_link_record("KT-LINK v1\n" + key + "\nTOO_SHORT\n", key).empty());
    CHECK(parse_link_record("KT-LINK v1\n" + key + "\nABCDEFGHIL\n", key).empty());  // I and L not in alphabet
    CHECK(parse_link_record("WRONG HEADER\n" + key + "\nABCDEFGHJK\n", key).empty());
}

#ifdef _WIN32
namespace {
// Points %LOCALAPPDATA%\KCD2Trainer-V2 at a fresh temp directory for the duration of a test.
struct TempAppData {
    std::wstring dir;
    TempAppData() {
        wchar_t tmp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, tmp);
        dir = std::wstring(tmp) + L"kt_link_store_test_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
              std::to_wstring(GetTickCount64());
        CreateDirectoryW(dir.c_str(), nullptr);
        SetEnvironmentVariableW(L"KT_APPDATA", dir.c_str());
    }
    ~TempAppData() {
        SetEnvironmentVariableW(L"KT_APPDATA", nullptr);
        // best-effort recursive delete
        std::wstring cmd = L"cmd /c rmdir /s /q \"" + dir + L"\"";
        _wsystem(cmd.c_str());
    }
};
}  // namespace

TEST(remembered_link_code_persists_and_is_reused_for_the_same_server) {
    TempAppData t;
    const std::string first = kt::remembered_link_code("example.com", 7777);
    CHECK(is_valid_link_code(first));
    // A second call (a restart) must return the very same code, so the companion keeps the link.
    const std::string again = kt::remembered_link_code("example.com", 7777);
    CHECK_EQ(again, first);
}

TEST(remembered_link_code_is_separate_per_server) {
    TempAppData t;
    const std::string a = kt::remembered_link_code("example.com", 7777);
    (void)kt::remembered_link_code("other.example", 7777);
    // The first server's code is untouched by a different server's call.
    CHECK_EQ(kt::remembered_link_code("example.com", 7777), a);
}

TEST(remembered_link_code_makes_a_fresh_code_when_the_file_is_corrupt) {
    TempAppData t;
    const std::string first = kt::remembered_link_code("example.com", 7777);
    CHECK(is_valid_link_code(first));
    // Corrupt the stored file.
    // One string, so begin() and end() belong to the same object (two temporaries made a random-length range).
    const std::string name = link_store_filename("example.com:7777");
    const std::wstring path = kt::paths::app_dir() + L"\\links\\" + std::wstring(name.begin(), name.end());
    CHECK(kt::paths::write_file_atomic(path, "corrupt not a record"));
    const std::string after = kt::remembered_link_code("example.com", 7777);
    CHECK(is_valid_link_code(after));                 // a usable code despite the corruption
    CHECK_EQ(kt::remembered_link_code("example.com", 7777), after);  // and it now persists
}

TEST(remember_link_code_stores_an_explicit_code_for_reuse) {
    TempAppData t;
    const std::string code = "ABCDEFGHJK";
    kt::remember_link_code("example.com", 7777, code);
    CHECK_EQ(kt::remembered_link_code("example.com", 7777), code);
}
#endif
