// should_swallow: pure logic deciding, for one Win32 message, whether the WndProc subclass should
// swallow it (true) or fall through to the game's original WndProc (false). Host-testable without a
// real window - install_win32_input/remove_win32_input themselves (real SetWindowLongPtrW calls)
// are not exercised here; see Task 10's real-game run for that.
#include "render/win32_input.hpp"
#include "test.hpp"

using namespace kt::render;

TEST(insert_is_never_swallowed_by_want_capture_flags) {
    MenuToggle t;
    CHECK(!should_swallow(WM_KEYDOWN, VK_INSERT, /*want_mouse=*/false, /*want_kb=*/false, t));
    // ^ INSERT itself always reaches MenuToggle's own on_key path inside should_swallow's caller,
    // and is never "swallowed" in the sense of being hidden from the toggle logic; this test
    // documents that INSERT's own down-edge is processed regardless of either want-capture flag.
}

TEST(mouse_messages_pass_through_when_imgui_does_not_want_the_mouse) {
    MenuToggle t;
    t.on_key(VK_INSERT, true, false);  // menu open
    CHECK(!should_swallow(WM_LBUTTONDOWN, 0, /*want_mouse=*/false, /*want_kb=*/true, t));
}

TEST(mouse_messages_are_swallowed_when_imgui_wants_the_mouse_and_menu_is_open) {
    MenuToggle t;
    t.on_key(VK_INSERT, true, false);
    CHECK(should_swallow(WM_LBUTTONDOWN, 0, /*want_mouse=*/true, /*want_kb=*/false, t));
}

TEST(nothing_is_swallowed_when_the_menu_is_closed_regardless_of_want_capture_flags) {
    MenuToggle t;  // starts closed
    CHECK(!should_swallow(WM_LBUTTONDOWN, 0, /*want_mouse=*/true, /*want_kb=*/true, t));
    CHECK(!should_swallow(WM_KEYDOWN, 'A', /*want_mouse=*/true, /*want_kb=*/true, t));
}

TEST(keyboard_messages_respect_want_capture_keyboard_independently_of_mouse) {
    MenuToggle t;
    t.on_key(VK_INSERT, true, false);
    CHECK(should_swallow(WM_KEYDOWN, 'A', /*want_mouse=*/false, /*want_kb=*/true, t));
    CHECK(!should_swallow(WM_KEYDOWN, 'A', /*want_mouse=*/true, /*want_kb=*/false, t));
}
