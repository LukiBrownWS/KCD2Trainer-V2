#include "dll/attach_summary.hpp"
#include "test.hpp"

using namespace kt;

namespace {
bool contains(const std::string& text, const char* needle) { return text.find(needle) != std::string::npos; }
}  // namespace

TEST(attach_summary_reports_engine_not_found_honestly) {
    AttachSummary s;
    s.engine_found = false;
    const std::string text = build_attach_summary(s);
    CHECK(contains(text, "engine: not found"));
}

TEST(attach_summary_reports_feature_counts) {
    AttachSummary s;
    s.feature_count = 105;
    s.implemented_count = 0;
    s.tested_count = 0;
    s.not_implemented_count = 88;
    s.unavailable_count = 17;
    const std::string text = build_attach_summary(s);
    CHECK(contains(text, "105 total"));
    CHECK(contains(text, "0 implemented"));
    CHECK(contains(text, "88 not implemented"));
    CHECK(contains(text, "17 unavailable"));
}

TEST(attach_summary_reports_stub_data_source_and_renderer_as_not_implemented) {
    AttachSummary s;
    s.data_source_status = DataSourceStatus::NotImplemented;
    s.renderer_status = RendererStatus::NotImplemented;
    const std::string text = build_attach_summary(s);
    CHECK(contains(text, "data source: not implemented"));
    CHECK(contains(text, "renderer: not implemented"));
}

// ---- Problem C (real-game report): build_attach_summary() used to render Active
// (`"active"`) and NotImplemented (`"not implemented"`) distinctly but collapsed Error into the
// exact same text as NotImplemented - an Error state is a real failure, not simply "not
// implemented yet", and conflating them is user-confusing right where the user is most likely to
// actually read this line (immediately after attach). This must be fixed without touching Feature
// Registry status text at all (features genuinely not implemented must keep reporting as such).

TEST(attach_summary_reports_renderer_active_distinctly) {
    AttachSummary s;
    s.renderer_status = RendererStatus::Active;
    const std::string text = build_attach_summary(s);
    CHECK(contains(text, "renderer: active"));
}

TEST(attach_summary_renderer_error_text_differs_from_not_implemented_text) {
    AttachSummary error_summary;
    error_summary.renderer_status = RendererStatus::Error;
    AttachSummary not_implemented_summary;
    not_implemented_summary.renderer_status = RendererStatus::NotImplemented;

    const std::string error_text = build_attach_summary(error_summary);
    const std::string not_implemented_text = build_attach_summary(not_implemented_summary);

    CHECK(error_text != not_implemented_text);
    // Error must be visibly distinct - not reported as the ambiguous "not implemented" the
    // NotImplemented case uses.
    CHECK(!contains(error_text, "renderer: not implemented"));
}

// The attach-time renderer-status line is an honest snapshot taken right after try_install()
// succeeds (hooks armed), genuinely before the game's engine has necessarily created a swap chain
// or presented even once - it is not stale data, just an early one. Real-time status transitions
// (NotImplemented -> Error -> Active) are already logged separately, as they happen, by
// set_status()'s own transition-only logging (untouched by this fix). This line should say plainly
// that it is a snapshot, so a reader does not mistake it for a live status.
TEST(attach_summary_notes_the_renderer_line_is_an_attach_time_snapshot) {
    AttachSummary s;
    s.renderer_status = RendererStatus::NotImplemented;
    const std::string text = build_attach_summary(s);
    CHECK(contains(text, "snapshot"));
}

TEST(attach_summary_reports_game_mode_and_engine_role) {
    AttachSummary s;
    s.game_mode = "multiplayer (KCD:MP)";
    s.engine_note = "diagnostic only in multiplayer: no tick hook, no client Lua";
    const std::string text = build_attach_summary(s);
    CHECK(contains(text, "game mode: multiplayer (KCD:MP)"));
    CHECK(contains(text, "diagnostic only in multiplayer"));
    AttachSummary sp;
    CHECK(contains(build_attach_summary(sp), "game mode: single-player"));
}
