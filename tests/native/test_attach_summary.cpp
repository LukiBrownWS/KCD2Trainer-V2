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
