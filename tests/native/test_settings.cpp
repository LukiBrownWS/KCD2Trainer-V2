#include "test.hpp"

#include <map>

#include "config/settings.hpp"

using namespace kt;
namespace {
struct Disk {
    std::map<std::wstring, std::string> files;
    int writes = 0;
    bool fail = false;
    FileAccess access() {
        return {[this](const std::wstring& p, std::string& out) {
                    const auto it = files.find(p);
                    if (it == files.end()) return false;
                    out = it->second;
                    return true;
                },
                [this](const std::wstring& p, const std::string& d) {
                    if (fail) return false;
                    ++writes;
                    files[p] = d;
                    return true;
                }};
    }
};
Settings sample() {
    Settings s;
    s.companion_host = "203.0.113.7";
    s.companion_port = 28000;
    s.presets = {{"Zbroja \"płytowa\"\n", {{"00000000-0000-4000-8000-000000000001", "Hełm", 1, 4, 80},
                                           {"00000000-0000-4000-8000-000000000002", "Bełt", 200, std::nullopt, std::nullopt}}},
                 {"pusty", {}}};
    s.places = {{"Dom", 1234.5, -20.25, 33.125}};
    return s;
}
}  // namespace

TEST(settings_round_trip_through_the_file) {
    Disk disk;
    std::string err;
    SettingsStore a(L"s.json", disk.access());
    a.load(L"");
    a.update([](Settings& s) { s = sample(); });
    CHECK(a.flush(err) && err.empty());
    CHECK(!a.flush(err));  // nothing changed
    a.update([](Settings&) {});
    CHECK(!a.flush(err));
    SettingsStore b(L"s.json", disk.access());
    b.load(L"");
    CHECK(b.get() == sample());
}

TEST(settings_defaults_and_the_old_mp_ini_is_taken_over_once_and_kept) {
    Disk disk;
    std::string err;
    SettingsStore fresh(L"s.json", disk.access());
    fresh.load(L"mp.ini");
    CHECK_EQ(fresh.get().companion_port, kDefaultCompanionPort);
    disk.files[L"mp.ini"] = "companion_port = 28111\ncompanion_host = example.org\n";
    SettingsStore s(L"s.json", disk.access());
    s.load(L"mp.ini");
    CHECK_EQ(s.get().companion_port, 28111);
    CHECK_EQ(s.get().companion_host, std::string("example.org"));
    CHECK(s.flush(err));
    CHECK(disk.files.count(L"mp.ini") == 1);
    disk.files[L"mp.ini"] = "companion_port = 1\n";
    SettingsStore again(L"s.json", disk.access());
    again.load(L"mp.ini");
    CHECK_EQ(again.get().companion_port, 28111);
}

TEST(settings_a_broken_file_is_kept_aside) {
    Disk disk;
    std::string err;
    disk.files[L"s.json"] = "{ my presets";
    SettingsStore s(L"s.json", disk.access());
    CHECK(s.load(L"").find("not readable") != std::string::npos);
    s.update([](Settings& v) { v.places.push_back({"a", 1, 2, 3}); });
    CHECK(s.flush(err));
    CHECK_EQ(disk.files[L"s.json.bad"], std::string("{ my presets"));
}

TEST(settings_invalid_entries_are_dropped_not_fatal) {
    Settings s;
    std::string why;
    CHECK(settings_from_json(
        R"({"companion":{"host":"bad/host","port":99999},"presets":[{"name":"","items":[]},{"name":"p","items":[{"name":"no id"},{"id":"x","amount":-5}]},7],"places":[{"name":"a","x":"1","y":2,"z":3}],"other":1})",
        s, why));
    CHECK(s.companion_host.empty());
    CHECK_EQ(s.companion_port, kDefaultCompanionPort);
    CHECK_EQ(s.presets.size(), std::size_t(1));
    CHECK_EQ(s.presets[0].items.size(), std::size_t(1));
    CHECK_EQ(s.presets[0].items[0].amount, 1);
    CHECK(s.places.empty());
    CHECK(!settings_from_json("[1]", s, why));
}

TEST(settings_failed_write_is_reported) {
    Disk disk;
    std::string err;
    SettingsStore s(L"s.json", disk.access());
    s.load(L"");
    disk.fail = true;
    CHECK(!s.flush(err));
    CHECK(!err.empty());
}

TEST(history_reports_each_new_entry_once) {
    FileAccess files{[](const std::wstring&, std::string& out) {
                         out = R"({"entries":[{"time":"t","result":"ok","text":"old"}]})";
                         return true;
                     },
                     [](const std::wstring&, const std::string&) { return true; }};
    OperationHistory h(L"h", [] { return std::string("now"); }, files);
    h.load();
    std::uint64_t seen = 0;
    CHECK(!h.added_since(seen));  // an entry of an earlier session is not news
    h.add(HistoryResult::Ok, "first");
    h.add(HistoryResult::Failed, "second");
    const auto e = h.added_since(seen);
    CHECK(e && e->text == "second");
    CHECK(!h.added_since(seen));
    h.add(HistoryResult::Ok, "third");
    h.clear();
    CHECK(!h.added_since(seen));
}

TEST(history_is_newest_first_capped_and_survives_a_restart) {
    Disk disk;
    std::string err;
    int n = 0;
    OperationHistory h(L"h.json", [&n] { return "t" + std::to_string(++n); }, disk.access());
    for (int i = 0; i < 510; ++i) h.add(HistoryResult::Ok, "op " + std::to_string(i));
    h.add(HistoryResult::Failed, "ostatnia \"ł\"");
    CHECK_EQ(h.entries().size(), kHistoryMax);
    CHECK(h.flush(err));
    OperationHistory again(L"h.json", [] { return std::string("now"); }, disk.access());
    again.add(HistoryResult::Unsure, "przed odczytem");
    CHECK(again.load().empty());
    const auto e = again.entries();
    CHECK_EQ(e.size(), kHistoryMax);
    CHECK_EQ(e[0].text, std::string("przed odczytem"));
    CHECK_EQ(e[1].text, std::string("ostatnia \"ł\""));
    CHECK(e[1].result == HistoryResult::Failed && e[1].time == "t511");
    again.clear();
    CHECK(again.flush(err) && again.entries().empty());
}
