#include <atomic>
#include <thread>

#include "render/input_toggle.hpp"
#include "test.hpp"

// Virtual-key codes from the documented winuser.h values (VK_INSERT = 0x2D, VK_ESCAPE = 0x1B).
// Spelled out here instead of including <windows.h>: this module is pure, host-testable logic.
constexpr int VK_INSERT = 0x2D;
constexpr int VK_ESCAPE = 0x1B;

TEST(menu_toggle_opens_on_insert_down_edge_only) {
    kt::render::MenuToggle t;
    t.on_key(VK_INSERT, true, false);
    CHECK(t.is_open());
}

TEST(menu_toggle_ignores_insert_auto_repeat) {
    kt::render::MenuToggle t;
    t.on_key(VK_INSERT, true, false);
    t.on_key(VK_INSERT, true, true);
    t.on_key(VK_INSERT, true, true);
    t.on_key(VK_INSERT, false, false);
    CHECK(t.is_open());
    t.on_key(VK_INSERT, false, false);
    CHECK(t.is_open());
}

TEST(menu_toggle_closes_on_escape_but_escape_never_opens_it) {
    kt::render::MenuToggle t;
    t.on_key(VK_ESCAPE, true, false);
    CHECK(!t.is_open());
    t.on_key(VK_INSERT, true, false);
    CHECK(t.is_open());
    t.on_key(VK_ESCAPE, true, false);
    CHECK(!t.is_open());
}

TEST(menu_toggle_disabled_closes_the_menu_and_stays_closed) {
    kt::render::MenuToggle t;
    t.on_key(t.open_key(), true, false);
    CHECK(t.is_open());
    t.disable();  // the overlay can no longer draw: it must not keep the player's mouse
    CHECK(!t.is_open());
    t.on_key(t.open_key(), true, false);
    CHECK(!t.is_open());
}

// The window thread may be inside on_key() while the Present thread disables the menu.
TEST(menu_toggle_stays_closed_when_a_key_press_races_with_disable) {
    int left_open = 0;
    for (int round = 0; round < 3000; ++round) {
        kt::render::MenuToggle t;
        std::atomic<bool> started{false};
        std::thread keys([&] {
            started = true;
            for (int i = 0; i < 200; ++i) t.on_key(t.open_key(), true, false);
        });
        while (!started) {}
        t.disable();
        keys.join();
        left_open += t.is_open() ? 1 : 0;
    }
    CHECK_EQ(left_open, 0);
}
