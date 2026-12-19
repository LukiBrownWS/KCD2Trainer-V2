#include "render/renderer.hpp"
#include "test.hpp"

using namespace kt;

TEST(null_renderer_honestly_reports_not_implemented) {
    NullRenderer renderer;
    const IRenderer& r = renderer;
    CHECK(r.status() == RendererStatus::NotImplemented);
    CHECK(!r.unavailable_reason().empty());
}
