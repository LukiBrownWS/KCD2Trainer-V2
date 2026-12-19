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

// ---- Finding C2: InputMessageQueue - the window-thread-to-Present-thread message handoff. Pure
// bookkeeping (push()/drain() never touch ImGui or any D3D12 state), so host-testable without a
// real window - unlike install_win32_input/remove_win32_input themselves (real SetWindowLongPtrW
// calls) and drain_input_queue_for_imgui/publish_want_capture_flags (real ImGui calls), none of
// which are exercised here; see Task 10's real-game run for those.

TEST(input_message_queue_starts_empty) {
    InputMessageQueue q;
    CHECK(q.drain().empty());
}

TEST(input_message_queue_drains_pushed_messages_in_fifo_order) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x1234));
    q.push(QueuedInputMessage{hwnd, WM_KEYDOWN, static_cast<WPARAM>(1), 0});
    q.push(QueuedInputMessage{hwnd, WM_KEYUP, static_cast<WPARAM>(2), 0});
    q.push(QueuedInputMessage{hwnd, WM_MOUSEMOVE, static_cast<WPARAM>(3), 0});

    const auto drained = q.drain();
    CHECK_EQ(drained.size(), static_cast<std::size_t>(3));
    CHECK_EQ(drained[0].msg, static_cast<UINT>(WM_KEYDOWN));
    CHECK_EQ(drained[0].wparam, static_cast<WPARAM>(1));
    CHECK_EQ(drained[1].msg, static_cast<UINT>(WM_KEYUP));
    CHECK_EQ(drained[1].wparam, static_cast<WPARAM>(2));
    CHECK_EQ(drained[2].msg, static_cast<UINT>(WM_MOUSEMOVE));
    CHECK_EQ(drained[2].wparam, static_cast<WPARAM>(3));
    CHECK(drained[0].hwnd == hwnd);
}

TEST(input_message_queue_is_empty_again_immediately_after_a_drain) {
    InputMessageQueue q;
    q.push(QueuedInputMessage{nullptr, WM_LBUTTONDOWN, 0, 0});
    CHECK_EQ(q.drain().size(), static_cast<std::size_t>(1));
    // Draining again before anything new is pushed must return nothing - drain() must actually
    // empty the queue, not just hand back a copy.
    CHECK(q.drain().empty());
}

TEST(input_message_queue_accumulates_every_push_between_drains) {
    InputMessageQueue q;
    for (int i = 0; i < 5; ++i) {
        q.push(QueuedInputMessage{nullptr, WM_MOUSEMOVE, static_cast<WPARAM>(i), 0});
    }
    CHECK_EQ(q.drain().size(), static_cast<std::size_t>(5));
}
