// docs/FEATURE_MATRIX.md and build_default_registry() must say the same: every id once, with the same
// provider and status (the spec: "docs/FEATURE_MATRIX.md i rejestr mówią to samo"). There is one
// program and one registry - no per-mode profile; the "Dostawca" column names what a feature depends
// on (UNIFY-1).
#include "features/registry.hpp"
#include "test.hpp"

#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace kt;

namespace {
std::string trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r')) s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}
const char* provider_text(FeatureProvider p) {
    switch (p) {
        case FeatureProvider::ClientLocal: return "Lokalny";
        case FeatureProvider::GameRuntime: return "Gra";
        case FeatureProvider::LocalData: return "Dane";
        case FeatureProvider::ServerService: return "Serwer";
    }
    return "?";
}
const char* category_text(Category c) {
    static const char* const k[] = {"Sword", "Ranged", "Damage",     "Visuals", "Player", "Items",  "World",
                                    "Horse", "Dog",    "Activities", "Trade",   "System", "Combat"};
    const auto i = static_cast<std::size_t>(c);
    return i < sizeof(k) / sizeof(k[0]) ? k[i] : "?";
}
const char* status_text(FeatureStatus s) {
    switch (s) {
        case FeatureStatus::Implemented: return "Implemented";
        case FeatureStatus::Tested: return "Tested";
        case FeatureStatus::RealGameVerified: return "RealGameVerified";
        case FeatureStatus::Unavailable: return "Unavailable";
        case FeatureStatus::NotImplemented: return "NotImplemented";
    }
    return "?";
}
}  // namespace

TEST(feature_matrix_matches_the_registry) {
    std::ifstream in(std::string(KT_SOURCE_DIR) + "/docs/FEATURE_MATRIX.md", std::ios::binary);
    CHECK(in.good());
    if (!in) return;
    std::map<std::string, std::vector<std::string>> rows;  // id -> (category, provider, status)
    std::map<std::string, int> counted, stated;  // first words of the status -> rows / the "Zliczenie" section
    static const char* const kStatuses[] = {"do zbadania", "wymaga testu w grze", "wymaga zależności",
                                            "przetestowana w grze", "nie realizowana"};
    std::string line;
    int duplicates = 0;
    while (std::getline(in, line)) {
        for (const char* s : kStatuses)
            if (line.rfind(std::string("- ") + s, 0) == 0) stated[s] = std::atoi(line.substr(line.rfind(':') + 1).c_str());
        if (line.rfind("| `", 0) != 0) continue;
        std::vector<std::string> cells;
        std::stringstream ss(line.substr(1));
        for (std::string c; std::getline(ss, c, '|');) cells.push_back(trim(c));
        if (cells.size() < 4 || cells[0].size() < 2) continue;
        const std::string id = cells[0].substr(1, cells[0].size() - 2);
        duplicates += rows.count(id) ? 1 : 0;
        rows[id] = {cells[1], cells[2], cells[3]};
        CHECK(cells.size() >= 8);
        if (cells.size() < 8) continue;
        // "tested in the game" is one claim, made in both places or in neither (audit A-05)
        const bool verified = cells[7].rfind("przetestowana w grze", 0) == 0;
        if (verified != (cells[3] == "RealGameVerified")) {
            std::printf("    %s: status \"%s\" but the registry says %s\n", id.c_str(), cells[7].c_str(), cells[3].c_str());
            CHECK(false);
        }
        int known = 0;
        for (const char* s : kStatuses)
            if (cells[7].rfind(s, 0) == 0) ++counted[s], ++known;
        CHECK_EQ(known, 1);
    }
    for (const char* s : kStatuses) {
        if (stated[s] != counted[s]) std::printf("    Zliczenie: \"%s\" says %d, the table has %d\n", s, stated[s], counted[s]);
        CHECK_EQ(stated[s], counted[s]);
    }
    CHECK_EQ(duplicates, 0);
    const FeatureRegistry reg = build_default_registry();
    CHECK_EQ(rows.size(), reg.all().size());
    for (const FeatureDescriptor& f : reg.all()) {
        const auto it = rows.find(f.id);
        if (it == rows.end()) {
            std::printf("    FEATURE_MATRIX.md has no row for %s\n", f.id.c_str());
            CHECK(false);
            continue;
        }
        const std::vector<std::string>& r = it->second;
        if (r[0] != category_text(f.category) || r[1] != provider_text(f.provider) || r[2] != status_text(f.status)) {
            std::printf("    %s: matrix %s/%s/%s, registry %s/%s/%s\n", f.id.c_str(), r[0].c_str(), r[1].c_str(),
                        r[2].c_str(), category_text(f.category), provider_text(f.provider), status_text(f.status));
            CHECK(false);
        }
    }
}
