// UI-3: the Status page's entire drawn content is exactly three short lines - version, trainer state,
// session - and nothing else (no diagnostics table, no "Funkcje" table, no companion card, no server data,
// no player read). status_page_lines() is that content as plain data, so this test can insist on exactly
// three lines and on the absence of every string the removed sections used to show.
#include "test.hpp"

#include <string>
#include <vector>

#include "contracts/multiplayer_state.hpp"
#include "render/renderer.hpp"
#include "render/status_page_model.hpp"

using namespace kt;
using namespace kt::render;

namespace {
// Everything the removed sections (diagnostics, the feature table, the companion card, the session panel)
// used to put on the Status page. None of it may come back, under any session state.
const char* kForbidden[] = {"Diagnostyka", "Companion",     "companion", "Port TCP",      "przewagi",
                            "blokuje skrypty", "niezaimplementowana", "Single Player", "Multiplayer", "w trybie",
                            "Renderer D3D12",  "Klatki",       "Funkcje",   "kt_vitals"};

void check_clean(const std::vector<std::string>& lines) {
    for (const std::string& l : lines)
        for (const char* bad : kForbidden)
            if (l.find(bad) != std::string::npos)
                kt_test::fail(__FILE__, __LINE__, "Status line \"" + l + "\" contains forbidden text \"" + bad + "\"");
}
}  // namespace

TEST(status_page_shows_exactly_three_lines_outside_a_kcdmp_session) {
    const std::vector<std::string> lines = status_page_lines("9.9.9", RendererStatus::Active, nullptr);
    CHECK_EQ(lines.size(), static_cast<std::size_t>(3));
    CHECK(lines[0].find("Wersja") != std::string::npos);
    CHECK(lines[0].find("9.9.9") != std::string::npos);
    CHECK(lines[1].find("Stan trainera") != std::string::npos);
    CHECK(lines[1].find("działa") != std::string::npos);
    CHECK(lines[2].find("Sesja") != std::string::npos);
    CHECK(lines[2].find("gra podstawowa") != std::string::npos);
    check_clean(lines);
}

TEST(status_page_session_line_names_kcdmp_and_the_client_build) {
    MultiplayerState s;
    s.is_multiplayer = true;
    s.client_version = "0.54.0";
    const std::vector<std::string> lines = status_page_lines("1.2.3", RendererStatus::Active, &s);
    CHECK_EQ(lines.size(), static_cast<std::size_t>(3));
    CHECK(lines[2].find("KCD:MP") != std::string::npos);
    CHECK(lines[2].find("0.54.0") != std::string::npos);
    check_clean(lines);
}

TEST(status_page_is_still_three_clean_lines_in_a_kcdmp_session_without_a_client_version) {
    MultiplayerState s;
    s.is_multiplayer = true;  // detected session, client build not read yet
    const std::vector<std::string> lines = status_page_lines("1.2.3", RendererStatus::Active, &s);
    CHECK_EQ(lines.size(), static_cast<std::size_t>(3));
    CHECK(lines[2].find("KCD:MP") != std::string::npos);
    check_clean(lines);
}

TEST(status_page_trainer_state_reflects_an_error_without_naming_the_renderer) {
    const std::vector<std::string> lines = status_page_lines("1.0.0", RendererStatus::Error, nullptr);
    CHECK_EQ(lines.size(), static_cast<std::size_t>(3));
    CHECK(lines[1].find("Stan trainera") != std::string::npos);
    CHECK(lines[1].find("błąd") != std::string::npos);
    check_clean(lines);
}
