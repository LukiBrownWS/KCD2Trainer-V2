// OVERLAY-1: the crosshair is a local (ClientLocal) overlay element drawn with ImGui primitives only - no
// game memory, no camera, no companion. crosshair_geometry resolves the options into the geometry the
// overlay draws, so the position (offset), size, thickness, style, colour and visibility can be pinned
// without a GPU backend. Position and thickness are the capabilities OVERLAY-1 added to the existing
// crosshair; the rest guards against regressions in the other crosshair options.
#include "test.hpp"

#include "config/options.hpp"
#include "render/overlay.hpp"

using namespace kt;
using namespace kt::render;

TEST(crosshair_geometry_follows_visibility_and_centres_with_no_offset) {
    LiveOptions o;
    // Default profile: the crosshair is off.
    CHECK(!crosshair_geometry(o, 1280, 720).visible);
    o.set("cross.enabled", 1);
    const CrosshairGeometry g = crosshair_geometry(o, 1280, 720);
    CHECK(g.visible);
    CHECK_EQ(g.cx, 640.0);  // screen centre, no offset
    CHECK_EQ(g.cy, 360.0);
    CHECK_EQ(g.size, 8.0);        // cross.size preset
    CHECK_EQ(g.thickness, 2.0);   // cross.thickness preset
    CHECK_EQ(g.style, 0);
    CHECK_EQ(g.colour, 0xF27321u);
}

TEST(crosshair_geometry_applies_and_clamps_the_offset) {
    LiveOptions o;
    o.set("cross.enabled", 1);
    o.set("cross.offset_x", 100);
    o.set("cross.offset_y", -50);
    const CrosshairGeometry g = crosshair_geometry(o, 1280, 720);
    CHECK_EQ(g.cx, 740.0);  // 640 + 100
    CHECK_EQ(g.cy, 310.0);  // 360 - 50

    // The offset is a Number option: LiveOptions clamps it to [-400, 400].
    o.set("cross.offset_x", 9999);
    o.set("cross.offset_y", -9999);
    const CrosshairGeometry c = crosshair_geometry(o, 1280, 720);
    CHECK_EQ(c.cx, 1040.0);  // 640 + 400
    CHECK_EQ(c.cy, -40.0);   // 360 - 400
}

TEST(crosshair_geometry_carries_thickness_size_and_style_clamped) {
    LiveOptions o;
    o.set("cross.enabled", 1);
    o.set("cross.thickness", 5);
    o.set("cross.size", 24);
    o.set("cross.style", 2);
    const CrosshairGeometry g = crosshair_geometry(o, 1280, 720);
    CHECK_EQ(g.thickness, 5.0);
    CHECK_EQ(g.size, 24.0);
    CHECK_EQ(g.style, 2);

    // thickness is clamped to [1, 8].
    o.set("cross.thickness", 999);
    CHECK_EQ(crosshair_geometry(o, 1280, 720).thickness, 8.0);
    o.set("cross.thickness", 0);
    CHECK_EQ(crosshair_geometry(o, 1280, 720).thickness, 1.0);
}
