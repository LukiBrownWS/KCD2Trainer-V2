// should_swallow: pure logic deciding, for one Win32 message, whether the WndProc subclass should
// swallow it (true) or fall through to the game's original WndProc (false). Host-testable without a
// real window - install_win32_input/remove_win32_input themselves (real SetWindowLongPtrW calls)
// are not exercised here; see Task 10's real-game run for that.
#include "render/win32_input.hpp"
#include "test.hpp"

#include <chrono>
#include <cstdint>

using namespace kt::render;

TEST(insert_is_never_swallowed_by_want_capture_flags) {
    MenuToggle t;
    CHECK(!should_swallow(WM_KEYDOWN, VK_INSERT, /*want_mouse=*/false, /*want_kb=*/false, t));
    // ^ INSERT itself always reaches MenuToggle's own on_key path inside should_swallow's caller,
    // and is never "swallowed" in the sense of being hidden from the toggle logic; this test
    // documents that INSERT's own down-edge is processed regardless of either want-capture flag.
}

// ---- Legacy mouse capture fix (real-game diagnostic round): two actual KCD2 play sessions each
// logged a trainer.log line like "legacy mouse: 339 received, 0 swallowed" /
// "legacy mouse: 134 received, 0 swallowed" when the menu closed, while the user confirmed the
// camera kept turning with the menu open and only stopped once the menu was closed. The previous
// version of is_legacy_mouse_capture_active() gated legacy mouse swallowing on want_capture_mouse
// (ImGui's own hover flag), which apparently never becomes true during real gameplay - almost
// certainly because the game clips/recenters the OS cursor every frame. The tests below (1) pin the
// still-correct "menu closed -> never swallowed" behavior explicitly for WM_MOUSEMOVE, (2) replace
// the old hover-gated assertions with the fixed, menu-open-alone behavior - the exact case that was
// broken (339/134 received, 0 swallowed) - and (3) guard against a stuck mouse button now that
// legacy capture is unconditional while the menu is open.

TEST(legacy_mouse_move_passes_through_when_menu_is_closed_regardless_of_want_capture_mouse) {
    MenuToggle t;  // starts closed
    CHECK(!should_swallow(WM_MOUSEMOVE, 0, /*want_mouse=*/false, /*want_kb=*/false, t));
    CHECK(!should_swallow(WM_MOUSEMOVE, 0, /*want_mouse=*/true, /*want_kb=*/false, t));
    CHECK(!should_swallow(WM_LBUTTONDOWN, 0, /*want_mouse=*/true, /*want_kb=*/false, t));
}

TEST(legacy_mouse_move_is_swallowed_when_menu_is_open_even_if_imgui_does_not_want_the_mouse) {
    // This is the exact case the real-game diagnostics caught: want_capture_mouse never became
    // true in real play even while the camera kept turning with the menu open, so legacy mouse
    // capture must not depend on it.
    MenuToggle t;
    t.on_key(VK_INSERT, true, false);  // menu open
    CHECK(should_swallow(WM_MOUSEMOVE, 0, /*want_mouse=*/false, /*want_kb=*/false, t));
    CHECK(should_swallow(WM_LBUTTONDOWN, 0, /*want_mouse=*/false, /*want_kb=*/false, t));
}

TEST(legacy_mouse_move_is_still_swallowed_when_menu_is_open_and_imgui_does_want_the_mouse) {
    MenuToggle t;
    t.on_key(VK_INSERT, true, false);  // menu open
    CHECK(should_swallow(WM_MOUSEMOVE, 0, /*want_mouse=*/true, /*want_kb=*/false, t));
    CHECK(should_swallow(WM_LBUTTONDOWN, 0, /*want_mouse=*/true, /*want_kb=*/false, t));
}

TEST(legacy_mouse_button_up_is_never_swallowed_while_menu_is_open_regardless_of_want_capture_mouse) {
    // Stuck-button protection: legacy mouse capture is now unconditional while the menu is open, so
    // a button-release must still always pass through - otherwise holding a button, opening the
    // menu, and releasing it while the menu stays open would leave it logically stuck down forever.
    MenuToggle t;
    t.on_key(VK_INSERT, true, false);  // menu open
    CHECK(!should_swallow(WM_LBUTTONUP, 0, /*want_mouse=*/false, /*want_kb=*/false, t));
    CHECK(!should_swallow(WM_LBUTTONUP, 0, /*want_mouse=*/true, /*want_kb=*/false, t));
    CHECK(!should_swallow(WM_RBUTTONUP, 0, /*want_mouse=*/true, /*want_kb=*/false, t));
    CHECK(!should_swallow(WM_MBUTTONUP, 0, /*want_mouse=*/true, /*want_kb=*/false, t));
}

TEST(nothing_is_swallowed_when_the_menu_is_closed_regardless_of_want_capture_flags) {
    MenuToggle t;  // starts closed
    CHECK(!should_swallow(WM_LBUTTONDOWN, 0, /*want_mouse=*/true, /*want_kb=*/true, t));
    CHECK(!should_swallow(WM_KEYDOWN, 'A', /*want_mouse=*/true, /*want_kb=*/true, t));
}

// Integration-style test exercising should_swallow() with a REAL MenuToggle's state transitions
// (open via on_key(VK_INSERT), then close via on_key(VK_INSERT) again) rather than a hand-set bool -
// confirms legacy mouse capture correctly tracks the toggle's actual open/close lifecycle, not just
// a boolean should_swallow() happens to be handed in isolation.
TEST(legacy_mouse_capture_follows_real_menu_toggle_open_then_close_transitions) {
    MenuToggle t;  // starts closed
    CHECK(!should_swallow(WM_MOUSEMOVE, 0, /*want_mouse=*/false, /*want_kb=*/false, t));

    t.on_key(VK_INSERT, true, false);  // INSERT down: menu opens
    CHECK(t.is_open());
    CHECK(should_swallow(WM_MOUSEMOVE, 0, /*want_mouse=*/false, /*want_kb=*/false, t));
    // Keyboard remains gated on want_capture_keyboard independently, unaffected by this fix.
    CHECK(!should_swallow(WM_KEYDOWN, 'A', /*want_mouse=*/false, /*want_kb=*/false, t));
    CHECK(should_swallow(WM_KEYDOWN, 'A', /*want_mouse=*/false, /*want_kb=*/true, t));

    t.on_key(VK_INSERT, true, false);  // INSERT down again: menu closes
    CHECK(!t.is_open());
    CHECK(!should_swallow(WM_MOUSEMOVE, 0, /*want_mouse=*/false, /*want_kb=*/false, t));
    CHECK(!should_swallow(WM_LBUTTONDOWN, 0, /*want_mouse=*/true, /*want_kb=*/false, t));
}

TEST(keyboard_messages_respect_want_capture_keyboard_independently_of_mouse) {
    MenuToggle t;
    t.on_key(VK_INSERT, true, false);
    CHECK(should_swallow(WM_KEYDOWN, 'A', /*want_mouse=*/false, /*want_kb=*/true, t));
    CHECK(!should_swallow(WM_KEYDOWN, 'A', /*want_mouse=*/true, /*want_kb=*/false, t));
}

// ---- Problem A (real-game report): mouse still controlled the game's camera with the menu open.
// is_mouse_message() (this file's own anonymous-namespace classification, used by
// is_queueable_message() to decide what to replay through ImGui) deliberately never covered
// WM_INPUT - CryEngine-family games (KCD2's own engine family) commonly read mouse-look via raw
// input (RegisterRawInputDevices + WM_INPUT + GetRawInputData), which never touches
// WM_MOUSEMOVE/button messages at all. WM_INPUT must never be queued for ImGui replay (confirmed
// by reading third_party/imgui/backends/imgui_impl_win32.cpp's own WndProcHandler switch - it has
// no WM_INPUT case at all, so queueing it would be pure waste, exactly the pre-existing reasoning
// that already excludes it from is_queueable_message()).
//
// Fix-round 2 (independent review): the first round of this fix gated WM_INPUT on
// want_capture_mouse, exactly like a legacy mouse message. Two Important findings corrected that:
//
// Finding 1: WM_INPUT is not mouse-only - it also carries RIM_TYPEKEYBOARD/RIM_TYPEHID. Gating
// every WM_INPUT on mouse-capture state would swallow a keyboard key-up delivered via raw input
// while the cursor happened to be hovering an ImGui window, leaving that key logically stuck down
// in the game. should_swallow() now takes an explicit wm_input_is_mouse_type parameter (resolved
// by the real caller from the message's own RAWINPUTHEADER - see win32_input.cpp) instead of
// inferring it.
//
// Finding 3 (design-level): WM_INPUT carries *relative* motion with no absolute screen position -
// want_capture_mouse is ImGui's own *hover* flag, which a raw-input-driven mouselook game's own
// cursor re-centering/clipping could prevent from ever becoming true while the menu is open, so
// gating on it would silently do nothing. Mouse-type WM_INPUT is therefore swallowed whenever the
// menu is simply OPEN - not hover-gated. Legacy WM_MOUSEMOVE/button/wheel messages used to keep a
// separate hover-based want_capture_mouse gate, but the legacy-mouse-capture-fix round removed that
// too (see is_legacy_mouse_capture_active()'s own doc comment below) - both are now menu-open-alone.

TEST(wm_input_mouse_type_is_swallowed_when_menu_is_open_regardless_of_want_capture_mouse) {
    MenuToggle t;
    t.on_key(VK_INSERT, true, false);  // menu open
    // Finding 3: swallowed whether or not ImGui's own hover flag happens to be true - this is the
    // whole point of not hover-gating raw mouse input.
    CHECK(should_swallow(WM_INPUT, 0, /*want_mouse=*/true, /*want_kb=*/false, t,
                          /*wm_input_is_mouse_type=*/true));
    CHECK(should_swallow(WM_INPUT, 0, /*want_mouse=*/false, /*want_kb=*/false, t,
                          /*wm_input_is_mouse_type=*/true));
}

TEST(wm_input_mouse_type_passes_through_when_the_menu_is_closed) {
    MenuToggle t;  // starts closed
    CHECK(!should_swallow(WM_INPUT, 0, /*want_mouse=*/true, /*want_kb=*/true, t,
                           /*wm_input_is_mouse_type=*/true));
}

// Finding 1: a WM_INPUT message whose own RAWINPUTHEADER says it is NOT mouse-type (keyboard/HID)
// must never be swallowed here, even with the menu open and want_capture_mouse true - otherwise a
// keyboard key-up delivered via raw input could be lost exactly like a legacy WM_KEYUP would be if
// it were wrongly gated the same way.
TEST(wm_input_non_mouse_type_is_never_swallowed_even_when_menu_is_open) {
    MenuToggle t;
    t.on_key(VK_INSERT, true, false);  // menu open
    CHECK(!should_swallow(WM_INPUT, 0, /*want_mouse=*/true, /*want_kb=*/true, t,
                           /*wm_input_is_mouse_type=*/false));
}

// ---- Task 1 (Stage 2A diagnostic/repair round): stuck mouse button via raw input while the menu
// is open. should_swallow() swallows EVERY mouse-type WM_INPUT whenever the menu is open (finding
// 3, tested above) with no exception at all. If KCD2 reads mouse buttons via raw input (not just
// motion), holding a button, opening the menu, and releasing the button while the menu stays open
// would leave that button logically stuck down in the game (RI_MOUSE_*_BUTTON_UP never reaches it)
// until the next real press - a real stuck-input bug, same severity class as is_critical_message()'s
// KEYUP protection in InputMessageQueue. The fix: when a mouse-type WM_INPUT carries a button-release
// transition, let it through even while the menu is open (the bundled motion delta passing through
// too is an accepted, minor trade-off - far better than a permanently stuck button).

TEST(raw_mouse_button_flags_have_button_up_detects_each_up_flag_individually) {
    CHECK(raw_mouse_button_flags_have_button_up(RI_MOUSE_LEFT_BUTTON_UP));
    CHECK(raw_mouse_button_flags_have_button_up(RI_MOUSE_RIGHT_BUTTON_UP));
    CHECK(raw_mouse_button_flags_have_button_up(RI_MOUSE_MIDDLE_BUTTON_UP));
    CHECK(raw_mouse_button_flags_have_button_up(RI_MOUSE_BUTTON_4_UP));
    CHECK(raw_mouse_button_flags_have_button_up(RI_MOUSE_BUTTON_5_UP));
}

TEST(raw_mouse_button_flags_have_button_up_is_false_for_zero) {
    CHECK(!raw_mouse_button_flags_have_button_up(0));
}

TEST(raw_mouse_button_flags_have_button_up_is_false_for_down_flags_only) {
    CHECK(!raw_mouse_button_flags_have_button_up(RI_MOUSE_LEFT_BUTTON_DOWN));
    CHECK(!raw_mouse_button_flags_have_button_up(RI_MOUSE_RIGHT_BUTTON_DOWN));
    CHECK(!raw_mouse_button_flags_have_button_up(RI_MOUSE_MIDDLE_BUTTON_DOWN));
    CHECK(!raw_mouse_button_flags_have_button_up(RI_MOUSE_BUTTON_4_DOWN));
    CHECK(!raw_mouse_button_flags_have_button_up(RI_MOUSE_BUTTON_5_DOWN));
    CHECK(!raw_mouse_button_flags_have_button_up(
        static_cast<USHORT>(RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN)));
}

TEST(raw_mouse_button_flags_have_button_up_is_true_when_mixed_with_a_down_flag_for_another_button) {
    // One sample can carry a down transition on one button and an up transition on another at the
    // same time - any up flag present must still be detected.
    CHECK(raw_mouse_button_flags_have_button_up(
        static_cast<USHORT>(RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_UP)));
}

TEST(should_swallow_lets_wm_input_button_up_through_even_when_menu_is_open) {
    MenuToggle t;
    t.on_key(VK_INSERT, true, false);  // menu open
    CHECK(!should_swallow(WM_INPUT, 0, /*want_mouse=*/true, /*want_kb=*/false, t,
                           /*wm_input_is_mouse_type=*/true, /*wm_input_has_button_up=*/true));
}

TEST(should_swallow_still_swallows_wm_input_mouse_motion_without_button_up_when_menu_is_open) {
    MenuToggle t;
    t.on_key(VK_INSERT, true, false);  // menu open
    // Existing behavior (finding 3) preserved - the new parameter defaults to false so this is
    // unaffected unless a caller explicitly reports a button-up transition.
    CHECK(should_swallow(WM_INPUT, 0, /*want_mouse=*/true, /*want_kb=*/false, t,
                          /*wm_input_is_mouse_type=*/true, /*wm_input_has_button_up=*/false));
    CHECK(should_swallow(WM_INPUT, 0, /*want_mouse=*/true, /*want_kb=*/false, t,
                          /*wm_input_is_mouse_type=*/true));  // default parameter, unchanged call sites
}

// is_mouse_type_raw_input_header(): the pure-logic half of resolving a WM_INPUT message's raw
// device type - the real RAWINPUTHEADER extraction (win32_input.cpp's wm_input_is_mouse_type(),
// which calls the real GetRawInputData()) needs a real lParam/HRAWINPUT and is not host-testable;
// this is.
TEST(is_mouse_type_raw_input_header_is_true_only_for_rim_typemouse) {
    CHECK(is_mouse_type_raw_input_header(RIM_TYPEMOUSE));
    CHECK(!is_mouse_type_raw_input_header(RIM_TYPEKEYBOARD));
    CHECK(!is_mouse_type_raw_input_header(RIM_TYPEHID));
}

// is_queueable_message() must stay exactly as it was for WM_INPUT - replaying it through
// ImGui_ImplWin32_WndProcHandler() would do nothing (confirmed above) and would only waste a queue
// slot. This is the "do NOT add it to is_queueable_message()" half of the fix.
TEST(wm_input_is_never_queued_for_imgui_replay) {
    CHECK(!is_queueable_message(WM_INPUT));
}

// ---- Problem A cursor handling: ImGuiIO::MouseDrawCursor should follow menu-open state, not a
// manual ShowCursor() call (which has a single global, per-process nesting counter shared with the
// game - an unbalanced call there can leave the real OS cursor permanently hidden or visible).
// desired_mouse_draw_cursor() is pure logic over a bool, host-testable without a live ImGui
// context; see dx12_renderer.cpp's draw_frame() for where this is actually wired into the
// Present-thread per-frame flow (alongside the existing menu_toggle_.is_open() read and
// publish_want_capture_flags() call).
TEST(desired_mouse_draw_cursor_follows_menu_open_state) {
    CHECK(desired_mouse_draw_cursor(/*menu_open=*/true) == true);
    CHECK(desired_mouse_draw_cursor(/*menu_open=*/false) == false);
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
    // Distinct WM_LBUTTONDOWN/WM_LBUTTONUP pairs - not WM_MOUSEMOVE - so Fix 1's coalescing does not
    // collapse them (this test predates and is independent of coalescing; it only proves ordinary
    // accumulation still works).
    for (int i = 0; i < 5; ++i) {
        q.push(QueuedInputMessage{nullptr, (i % 2 == 0) ? static_cast<UINT>(WM_LBUTTONDOWN) : static_cast<UINT>(WM_LBUTTONUP),
                                   static_cast<WPARAM>(i), 0});
    }
    CHECK_EQ(q.drain().size(), static_cast<std::size_t>(5));
}

// ---- Fix 1 (final whole-branch re-review): bounded queue - fixed capacity, coalesced WM_MOUSEMOVE,
// FIFO eviction on overflow (never evicting a KEYUP/SYSKEYUP except the documented pathological
// fallback), and staleness-based discard on drain (except KEYUP/SYSKEYUP, always replayed) so a long
// outage never bursts a stale backlog through ImGui nor leaves a key logically stuck down.

TEST(input_message_queue_never_exceeds_capacity_under_sustained_push_with_no_drain) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xAAAA));
    // Push far more than capacity, alternating two non-coalescable message types so coalescing
    // cannot be the reason the bound holds.
    for (std::size_t i = 0; i < InputMessageQueue::kCapacity * 4; ++i) {
        const UINT msg = (i % 2 == 0) ? static_cast<UINT>(WM_LBUTTONDOWN) : static_cast<UINT>(WM_RBUTTONDOWN);
        q.push(QueuedInputMessage{hwnd, msg, static_cast<WPARAM>(i), 0});
        CHECK(q.size_for_test() <= InputMessageQueue::kCapacity);
    }
    CHECK_EQ(q.size_for_test(), InputMessageQueue::kCapacity);
}

TEST(input_message_queue_overflow_evicts_oldest_and_counts_the_drop) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xBBBB));
    for (std::size_t i = 0; i < InputMessageQueue::kCapacity; ++i) {
        q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), static_cast<WPARAM>(i), 0});
    }
    CHECK_EQ(q.size_for_test(), InputMessageQueue::kCapacity);
    CHECK_EQ(q.dropped_count(), 0ull);

    // One more push past capacity: the oldest entry (wparam 0) must be evicted to make room.
    q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), static_cast<WPARAM>(9999), 0});
    CHECK_EQ(q.size_for_test(), InputMessageQueue::kCapacity);
    CHECK_EQ(q.dropped_count(), 1ull);

    const auto drained = q.drain();
    CHECK_EQ(drained.size(), InputMessageQueue::kCapacity);
    CHECK_EQ(drained.front().wparam, static_cast<WPARAM>(1));  // wparam 0 was evicted
    CHECK_EQ(drained.back().wparam, static_cast<WPARAM>(9999));
}

TEST(input_message_queue_coalesces_consecutive_mouse_moves_for_the_same_window) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xCCCC));
    for (int i = 0; i < 10; ++i) {
        q.push(QueuedInputMessage{hwnd, WM_MOUSEMOVE, 0, static_cast<LPARAM>(i)});
    }
    q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), 0, 0});

    CHECK_EQ(q.coalesced_count(), 9ull);  // 10 moves collapsed into 1
    const auto drained = q.drain();
    CHECK_EQ(drained.size(), static_cast<std::size_t>(2));  // one coalesced move + the click
    CHECK_EQ(drained[0].msg, static_cast<UINT>(WM_MOUSEMOVE));
    CHECK_EQ(drained[0].lparam, static_cast<LPARAM>(9));  // last (most recent) move's payload survives
    CHECK_EQ(drained[1].msg, static_cast<UINT>(WM_LBUTTONDOWN));
}

TEST(input_message_queue_does_not_coalesce_mouse_moves_from_different_windows) {
    InputMessageQueue q;
    const HWND hwnd_a = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x1111));
    const HWND hwnd_b = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x2222));
    q.push(QueuedInputMessage{hwnd_a, WM_MOUSEMOVE, 0, 0});
    q.push(QueuedInputMessage{hwnd_b, WM_MOUSEMOVE, 0, 0});
    CHECK_EQ(q.coalesced_count(), 0ull);
    CHECK_EQ(q.drain().size(), static_cast<std::size_t>(2));
}

TEST(input_message_queue_discards_stale_entries_on_drain_but_replays_fresh_ones) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xDDDD));
    const auto t0 = std::chrono::steady_clock::now();

    // Pushed at t0, then drained well past kStaleAfter later - must be discarded, not replayed.
    q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), 1, 0}, t0);
    const auto later = t0 + InputMessageQueue::kStaleAfter + std::chrono::milliseconds(1);
    // A fresh entry pushed right at drain time must still survive.
    q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONUP), 2, 0}, later);

    const auto drained = q.drain_for_test(later);
    CHECK_EQ(drained.size(), static_cast<std::size_t>(1));
    CHECK_EQ(drained[0].wparam, static_cast<WPARAM>(2));
    CHECK_EQ(q.stale_discarded_count(), 1ull);
}

TEST(input_message_queue_never_replays_a_long_stale_backlog_only_the_fresh_entry) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xEEEE));
    const auto t0 = std::chrono::steady_clock::now();
    // A whole backlog pushed at t0 (simulating accumulation during an outage)...
    for (int i = 0; i < 20; ++i) {
        q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), static_cast<WPARAM>(i), 0}, t0);
    }
    const auto much_later = t0 + InputMessageQueue::kStaleAfter * 10;
    // ...then one fresh entry right before the eventual drain.
    q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), static_cast<WPARAM>(999), 0}, much_later);

    const auto drained = q.drain_for_test(much_later);
    CHECK_EQ(drained.size(), static_cast<std::size_t>(1));
    CHECK_EQ(drained[0].wparam, static_cast<WPARAM>(999));
    CHECK_EQ(q.stale_discarded_count(), 20ull);
}

TEST(input_message_queue_never_evicts_a_keyup_for_overflow_when_another_entry_is_evictable) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xF000));
    // Fill with one KEYUP first (the oldest entry), then ordinary mouse-button messages (distinct,
    // non-coalescable) up to capacity.
    q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_KEYUP), static_cast<WPARAM>('A'), 0});
    for (std::size_t i = 1; i < InputMessageQueue::kCapacity; ++i) {
        q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), static_cast<WPARAM>(i), 0});
    }
    CHECK_EQ(q.size_for_test(), InputMessageQueue::kCapacity);

    // Overflow: the KEYUP ('A') must survive - some other (non-KEYUP) entry is evicted instead.
    q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), static_cast<WPARAM>(12345), 0});

    const auto drained = q.drain();
    bool found_keyup = false;
    for (const auto& m : drained) {
        if (m.msg == WM_KEYUP && m.wparam == static_cast<WPARAM>('A')) found_keyup = true;
    }
    CHECK(found_keyup);  // the key-up was never silently dropped - no stuck key
}

TEST(input_message_queue_keyup_is_replayed_even_if_stale) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xF111));
    const auto t0 = std::chrono::steady_clock::now();
    q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_KEYUP), static_cast<WPARAM>('B'), 0}, t0);
    const auto much_later = t0 + InputMessageQueue::kStaleAfter * 10;

    // Drained long after the staleness threshold - an ordinary message would be discarded, but a
    // KEYUP must still be replayed so ImGui is told the key was released (never left logically stuck
    // down just because its key-up arrived late/during an outage).
    const auto drained = q.drain_for_test(much_later);
    CHECK_EQ(drained.size(), static_cast<std::size_t>(1));
    CHECK_EQ(drained[0].msg, static_cast<UINT>(WM_KEYUP));
    CHECK_EQ(q.stale_discarded_count(), 0ull);
}

TEST(input_message_queue_pathological_all_keyup_overflow_still_bounds_the_queue) {
    // Documented, tested edge case: if every single queued entry is itself a KEYUP/SYSKEYUP (a
    // pathological scenario - never happens with real input, since keys that are actually held down
    // do not re-send KEYUP), there is no eviction left that avoids dropping a key-up. The queue must
    // still never grow past capacity - it evicts the oldest entry anyway rather than growing
    // unbounded.
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xF222));
    for (std::size_t i = 0; i < InputMessageQueue::kCapacity; ++i) {
        q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_KEYUP), static_cast<WPARAM>(i), 0});
    }
    CHECK_EQ(q.size_for_test(), InputMessageQueue::kCapacity);
    q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_KEYUP), static_cast<WPARAM>(9999), 0});
    CHECK_EQ(q.size_for_test(), InputMessageQueue::kCapacity);  // bound holds even in this edge case
    CHECK_EQ(q.dropped_count(), 1ull);
}

// ---- I-1/I-2 (independent review, Important): "no logically-stuck input" previously only covered
// KEYUP/SYSKEYUP. ImGui's own mouse-button state (MouseButtonsDown) is tracked purely from
// messages too, so a lost WM_*BUTTONUP is exactly as dangerous as a lost WM_KEYUP; and
// WM_KILLFOCUS/WM_SETFOCUS are what ImGui_ImplWin32_WndProcHandler uses to call
// io.AddFocusEvent(), which is what actually releases ALL key/mouse state on focus loss (confirmed
// by reading third_party/imgui/backends/imgui_impl_win32.cpp's WM_SETFOCUS/WM_KILLFOCUS case) - so
// losing a KILLFOCUS during a minimized/no-draw period is exactly the "stuck LeftAlt after Alt-Tab"
// scenario the reviewer described. is_critical_message() (renamed from the narrower
// is_key_up_message()) now covers *BUTTONUP and KILLFOCUS/SETFOCUS too, both for overflow-eviction
// and for staleness-discard.

TEST(input_message_queue_never_evicts_a_button_up_for_overflow_when_another_entry_is_evictable) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xF300));
    q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONUP), 0, 0});
    for (std::size_t i = 1; i < InputMessageQueue::kCapacity; ++i) {
        q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_RBUTTONDOWN), static_cast<WPARAM>(i), 0});
    }
    CHECK_EQ(q.size_for_test(), InputMessageQueue::kCapacity);
    q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_RBUTTONDOWN), static_cast<WPARAM>(12345), 0});

    const auto drained = q.drain();
    bool found = false;
    for (const auto& m : drained) {
        if (m.msg == WM_LBUTTONUP) found = true;
    }
    CHECK(found);  // the button-up was never silently dropped - no stuck mouse button
}

TEST(input_message_queue_button_up_is_replayed_even_if_stale) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xF301));
    const auto t0 = std::chrono::steady_clock::now();
    q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_RBUTTONUP), 0, 0}, t0);
    const auto much_later = t0 + InputMessageQueue::kStaleAfter * 10;
    const auto drained = q.drain_for_test(much_later);
    CHECK_EQ(drained.size(), static_cast<std::size_t>(1));
    CHECK_EQ(drained[0].msg, static_cast<UINT>(WM_RBUTTONUP));
    CHECK_EQ(q.stale_discarded_count(), 0ull);
}

TEST(input_message_queue_never_evicts_kill_focus_for_overflow_when_another_entry_is_evictable) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xF302));
    q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_KILLFOCUS), 0, 0});
    for (std::size_t i = 1; i < InputMessageQueue::kCapacity; ++i) {
        q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_MOUSEWHEEL), static_cast<WPARAM>(i), 0});
    }
    CHECK_EQ(q.size_for_test(), InputMessageQueue::kCapacity);
    q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_MOUSEWHEEL), static_cast<WPARAM>(12345), 0});

    const auto drained = q.drain();
    bool found = false;
    for (const auto& m : drained) {
        if (m.msg == WM_KILLFOCUS) found = true;
    }
    CHECK(found);  // WM_KILLFOCUS was never silently dropped - the Alt-Tab stuck-key scenario
}

TEST(input_message_queue_kill_focus_is_replayed_even_if_stale) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xF303));
    const auto t0 = std::chrono::steady_clock::now();
    q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_KILLFOCUS), 0, 0}, t0);
    const auto much_later = t0 + InputMessageQueue::kStaleAfter * 10;
    const auto drained = q.drain_for_test(much_later);
    CHECK_EQ(drained.size(), static_cast<std::size_t>(1));
    CHECK_EQ(drained[0].msg, static_cast<UINT>(WM_KILLFOCUS));
    CHECK_EQ(q.stale_discarded_count(), 0ull);
}

// ---- I-1 (recommended, more robust mechanism): an input_lost_ flag, set whenever ANYTHING is
// overflow-evicted or stale-discarded (not just a specific message type), consumed exactly once by
// drain_input_queue_for_imgui() (real ImGui call, not host-testable - see that function's own
// comment) to call ImGui's own ClearInputKeys()/ClearInputMouse() before replaying survivors. This
// bounds stuck state no matter WHICH message type was actually lost, and is what makes I-2's
// "pathological all-critical overflow" case moot: even if a specific KEYUP is lost to that fallback,
// the general clear-all already released every key by the time replay happens.

TEST(input_message_queue_does_not_report_input_lost_when_nothing_was_dropped) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xF400));
    q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), 0, 0});
    q.drain();
    CHECK(!q.consume_input_lost());
}

TEST(input_message_queue_reports_input_lost_after_an_overflow_eviction_and_resets_after_consuming) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xF401));
    for (std::size_t i = 0; i < InputMessageQueue::kCapacity + 1; ++i) {
        q.push(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), static_cast<WPARAM>(i), 0});
    }
    CHECK(q.consume_input_lost());
    CHECK(!q.consume_input_lost());  // consuming clears it - not reported twice for one loss
}

TEST(input_message_queue_reports_input_lost_after_a_stale_discard) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xF402));
    const auto t0 = std::chrono::steady_clock::now();
    q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), 0, 0}, t0);
    const auto much_later = t0 + InputMessageQueue::kStaleAfter * 10;
    q.drain_for_test(much_later);
    CHECK(q.consume_input_lost());
}

// ---- I-3 (independent review, Important): only queue what ImGui/this trainer actually needs -
// WM_NCHITTEST/WM_SETCURSOR/WM_TIMER/etc. are NOT handled by this vendored ImGui_ImplWin32's own
// WndProcHandler at all (confirmed by reading third_party/imgui/backends/imgui_impl_win32.cpp's own
// switch statement - it handles exactly the mouse move/leave/button/wheel, keyboard incl. SYSKEY,
// CHAR, and SETFOCUS/KILLFOCUS cases tested below, nothing else), so queueing them was pure waste
// that also broke WM_MOUSEMOVE coalescing in real traffic (the back of the queue was rarely actually
// a WM_MOUSEMOVE once WM_SETCURSOR/WM_NCHITTEST were interleaved in between). is_queueable_message()
// is exposed as a free function (same pattern as should_swallow()) specifically so this filtering
// decision is host-testable without a real window, even though the actual wiring into
// subclass_wndproc (which calls it) is not - same pre-existing limitation as
// install_win32_input/remove_win32_input (see this file's own header comment).

TEST(is_queueable_message_accepts_the_messages_imgui_win32_backend_actually_handles) {
    CHECK(is_queueable_message(WM_MOUSEMOVE));
    CHECK(is_queueable_message(WM_LBUTTONDOWN));
    CHECK(is_queueable_message(WM_LBUTTONUP));
    CHECK(is_queueable_message(WM_RBUTTONDOWN));
    CHECK(is_queueable_message(WM_MBUTTONDOWN));
    CHECK(is_queueable_message(WM_XBUTTONDOWN));
    CHECK(is_queueable_message(WM_XBUTTONUP));
    CHECK(is_queueable_message(WM_MOUSEWHEEL));
    CHECK(is_queueable_message(WM_MOUSEHWHEEL));
    CHECK(is_queueable_message(WM_KEYDOWN));
    CHECK(is_queueable_message(WM_KEYUP));
    CHECK(is_queueable_message(WM_SYSKEYDOWN));
    CHECK(is_queueable_message(WM_SYSKEYUP));
    CHECK(is_queueable_message(WM_CHAR));
    CHECK(is_queueable_message(WM_SETFOCUS));
    CHECK(is_queueable_message(WM_KILLFOCUS));
}

TEST(is_queueable_message_rejects_messages_this_imgui_backend_does_not_process) {
    // Confirmed absent from imgui_impl_win32.cpp's own WndProcHandler switch (WM_SETCURSOR is
    // handled there, but only for cosmetic cursor-shape updates, not state ImGui tracks across
    // frames - dropping it is a deliberate, documented trade-off, not an oversight).
    CHECK(!is_queueable_message(WM_NCHITTEST));
    CHECK(!is_queueable_message(WM_SETCURSOR));
    CHECK(!is_queueable_message(WM_TIMER));
    CHECK(!is_queueable_message(WM_PAINT));
    CHECK(!is_queueable_message(WM_INPUT));
}

// ---- Task 2 (Stage 2A diagnostic/repair round): explicit, separate mouse-capture state. Before
// this, whether raw-input mouse and legacy hover-based mouse input are each being captured was
// decided purely inline inside should_swallow(). These two free functions make each concept
// explicit, named and independently testable - is_raw_mouse_capture_active() matches finding 3's
// existing design (raw-input capture gated on menu-open alone, not hover);
// is_legacy_mouse_capture_active() originally matched a separate hover-based gate for legacy mouse
// messages, but the legacy-mouse-capture-fix round (real-game diagnostic evidence) changed it to the
// same menu-open-alone rule as raw input - see that function's own doc comment in win32_input.hpp.

TEST(is_raw_mouse_capture_active_follows_menu_open_state_alone) {
    CHECK(is_raw_mouse_capture_active(/*menu_open=*/true));
    CHECK(!is_raw_mouse_capture_active(/*menu_open=*/false));
}

// Legacy mouse capture fix (real-game diagnostic round): is_legacy_mouse_capture_active() now
// follows menu-open state ALONE, matching is_raw_mouse_capture_active() above - want_capture_mouse
// no longer affects the result either way (it is retained purely as a parameter for signature
// stability). See this function's own doc comment in win32_input.hpp for the real-game evidence.
TEST(is_legacy_mouse_capture_active_follows_menu_open_state_alone_want_capture_mouse_has_no_effect) {
    CHECK(is_legacy_mouse_capture_active(/*menu_open=*/true, /*want_capture_mouse=*/true));
    CHECK(is_legacy_mouse_capture_active(/*menu_open=*/true, /*want_capture_mouse=*/false));
    CHECK(!is_legacy_mouse_capture_active(/*menu_open=*/false, /*want_capture_mouse=*/true));
    CHECK(!is_legacy_mouse_capture_active(/*menu_open=*/false, /*want_capture_mouse=*/false));
}

// is_legacy_mouse_button_up(): true for exactly the three legacy button-release messages
// is_mouse_message() covers (WM_LBUTTONUP/WM_RBUTTONUP/WM_MBUTTONUP) - false for move, the
// corresponding button-DOWN messages, and the wheel message. should_swallow() checks this before
// is_legacy_mouse_capture_active() above, to guarantee a button-release is never swallowed
// regardless of menu-open state (stuck-button protection).
TEST(is_legacy_mouse_button_up_is_true_only_for_the_three_covered_button_up_messages) {
    CHECK(is_legacy_mouse_button_up(WM_LBUTTONUP));
    CHECK(is_legacy_mouse_button_up(WM_RBUTTONUP));
    CHECK(is_legacy_mouse_button_up(WM_MBUTTONUP));
}

TEST(is_legacy_mouse_button_up_is_false_for_move_down_and_wheel_messages) {
    CHECK(!is_legacy_mouse_button_up(WM_MOUSEMOVE));
    CHECK(!is_legacy_mouse_button_up(WM_LBUTTONDOWN));
    CHECK(!is_legacy_mouse_button_up(WM_RBUTTONDOWN));
    CHECK(!is_legacy_mouse_button_up(WM_MBUTTONDOWN));
    CHECK(!is_legacy_mouse_button_up(WM_MOUSEWHEEL));
}

// ---- Task 3 (Stage 2A diagnostic/repair round): MouseCaptureDiagnostics - pure bookkeeping (no
// logging, no Win32 calls) so a real-game test's trainer.log summary can show concretely whether
// raw input / legacy mouse messages reached this hook at all while the camera kept turning -
// evidence for or against the hypothesis that KCD2 reads the camera through a channel outside this
// hook's reach entirely (DirectInput polling, or buffered raw input via GetRawInputBuffer).

TEST(mouse_capture_diagnostics_starts_at_zero) {
    MouseCaptureDiagnostics d;
    CHECK_EQ(d.raw_mouse_received(), 0ull);
    CHECK_EQ(d.raw_mouse_swallowed(), 0ull);
    CHECK_EQ(d.raw_mouse_button_up_passthrough(), 0ull);
    CHECK_EQ(d.legacy_mouse_received(), 0ull);
    CHECK_EQ(d.legacy_mouse_swallowed(), 0ull);
}

TEST(mouse_capture_diagnostics_record_raw_mouse_counts_received_and_swallowed_independently) {
    MouseCaptureDiagnostics d;
    d.record_raw_mouse(/*swallowed=*/true, /*button_up_passthrough=*/false);
    d.record_raw_mouse(/*swallowed=*/false, /*button_up_passthrough=*/false);
    d.record_raw_mouse(/*swallowed=*/false, /*button_up_passthrough=*/true);
    CHECK_EQ(d.raw_mouse_received(), 3ull);
    CHECK_EQ(d.raw_mouse_swallowed(), 1ull);
    CHECK_EQ(d.raw_mouse_button_up_passthrough(), 1ull);
}

TEST(mouse_capture_diagnostics_record_legacy_mouse_counts_received_and_swallowed_independently) {
    MouseCaptureDiagnostics d;
    d.record_legacy_mouse(/*swallowed=*/true);
    d.record_legacy_mouse(/*swallowed=*/true);
    d.record_legacy_mouse(/*swallowed=*/false);
    CHECK_EQ(d.legacy_mouse_received(), 3ull);
    CHECK_EQ(d.legacy_mouse_swallowed(), 2ull);
}

TEST(mouse_capture_diagnostics_raw_and_legacy_counters_are_independent_of_each_other) {
    MouseCaptureDiagnostics d;
    d.record_raw_mouse(/*swallowed=*/true, /*button_up_passthrough=*/false);
    CHECK_EQ(d.legacy_mouse_received(), 0ull);
    CHECK_EQ(d.legacy_mouse_swallowed(), 0ull);
    d.record_legacy_mouse(/*swallowed=*/false);
    CHECK_EQ(d.raw_mouse_received(), 1ull);
    CHECK_EQ(d.raw_mouse_swallowed(), 1ull);
}

TEST(mouse_capture_diagnostics_reset_zeroes_every_counter) {
    MouseCaptureDiagnostics d;
    d.record_raw_mouse(/*swallowed=*/true, /*button_up_passthrough=*/true);
    d.record_legacy_mouse(/*swallowed=*/true);
    d.reset();
    CHECK_EQ(d.raw_mouse_received(), 0ull);
    CHECK_EQ(d.raw_mouse_swallowed(), 0ull);
    CHECK_EQ(d.raw_mouse_button_up_passthrough(), 0ull);
    CHECK_EQ(d.legacy_mouse_received(), 0ull);
    CHECK_EQ(d.legacy_mouse_swallowed(), 0ull);
}

// ---- I-3 (time-based log rate limit, verified via the exposed event counter rather than real log
// text - this project's kt::log has no in-memory capture facility for tests, and write() is a
// silent no-op when kt::log::open() was never called, which it never is in this test binary) ----

// ---- V1 focus-steal port (V1-audit task): V1 (KCD2Trainer-SP, read-only reference project)
// stops the camera from turning while its menu is open by calling SetForegroundWindow() to steal
// OS window activation away from the game, not by classifying any particular Win32 message. See
// win32_input.hpp's own header comment for the full citation (KCD2Trainer-SP/src/trainer/overlay/
// overlay.cpp, thread_main(), lines ~255-265) and why every previous V2 fix round - all at the
// Win32-message level, on a window that never actually lost OS activation - could not have worked.
// The actual SetForegroundWindow()/ClipCursor() calls are not host-testable (same pre-existing
// boundary as install_win32_input/remove_win32_input) - these tests cover the pure decision logic
// only, exactly like should_swallow() above.

TEST(should_steal_foreground_on_open_is_true_only_when_not_exclusive_fullscreen) {
    CHECK(should_steal_foreground_on_open(/*fullscreen_exclusive=*/false));
    CHECK(!should_steal_foreground_on_open(/*fullscreen_exclusive=*/true));
}

namespace {
// Raw function-pointer fakes for IsExclusiveFullscreenFn - a function pointer cannot capture, so
// these use file-scope state instead of a lambda capture. Each test resets the counter/result
// explicitly before use.
int g_fake_fullscreen_query_calls = 0;
bool g_fake_fullscreen_query_result = false;

bool fake_is_exclusive_fullscreen_not_exclusive() {
    ++g_fake_fullscreen_query_calls;
    return g_fake_fullscreen_query_result;
}
}  // namespace

TEST(foreground_action_steals_on_open_transition_when_not_exclusive_fullscreen) {
    g_fake_fullscreen_query_calls = 0;
    g_fake_fullscreen_query_result = false;  // not exclusive fullscreen - safe to steal
    CHECK(foreground_action_on_menu_transition(/*was_open=*/false, /*is_open_now=*/true,
                                                &fake_is_exclusive_fullscreen_not_exclusive) ==
          ForegroundStealAction::kSteal);
    CHECK_EQ(g_fake_fullscreen_query_calls, 1);  // consulted exactly once, for this one transition
}

TEST(foreground_action_skips_steal_on_open_transition_when_exclusive_fullscreen) {
    g_fake_fullscreen_query_calls = 0;
    g_fake_fullscreen_query_result = true;  // exclusive fullscreen - unsafe to call SetForegroundWindow
    CHECK(foreground_action_on_menu_transition(/*was_open=*/false, /*is_open_now=*/true,
                                                &fake_is_exclusive_fullscreen_not_exclusive) ==
          ForegroundStealAction::kSkipExclusiveFullscreen);
    CHECK_EQ(g_fake_fullscreen_query_calls, 1);
}

TEST(foreground_action_returns_to_game_on_close_transition_without_consulting_fullscreen_state) {
    g_fake_fullscreen_query_calls = 0;
    g_fake_fullscreen_query_result = false;
    CHECK(foreground_action_on_menu_transition(/*was_open=*/true, /*is_open_now=*/false,
                                                &fake_is_exclusive_fullscreen_not_exclusive) ==
          ForegroundStealAction::kReturnToGame);
    // V1 itself calls SetForegroundWindow(game) unconditionally on close, with no fullscreen check -
    // this callback must never be consulted for the close transition.
    CHECK_EQ(g_fake_fullscreen_query_calls, 0);
}

TEST(foreground_action_is_none_when_there_is_no_open_close_transition) {
    g_fake_fullscreen_query_calls = 0;
    CHECK(foreground_action_on_menu_transition(/*was_open=*/true, /*is_open_now=*/true,
                                                &fake_is_exclusive_fullscreen_not_exclusive) ==
          ForegroundStealAction::kNone);
    CHECK(foreground_action_on_menu_transition(/*was_open=*/false, /*is_open_now=*/false,
                                                &fake_is_exclusive_fullscreen_not_exclusive) ==
          ForegroundStealAction::kNone);
    CHECK_EQ(g_fake_fullscreen_query_calls, 0);  // never consulted when nothing changed
}

TEST(foreground_action_treats_a_missing_fullscreen_callback_as_the_conservative_unsafe_case) {
    // nullptr (no renderer wired one up) must default to NOT stealing - see IsExclusiveFullscreenFn's
    // own doc comment in win32_input.hpp: this is now the SAME conservative direction as
    // Dx12Renderer::is_exclusive_fullscreen()'s own "nothing bound yet" case (fix-loop round 1
    // aligned both), not an opposite default.
    CHECK(foreground_action_on_menu_transition(/*was_open=*/false, /*is_open_now=*/true,
                                                /*is_exclusive_fullscreen=*/nullptr) ==
          ForegroundStealAction::kSkipExclusiveFullscreen);
}

// Integration-style test exercising foreground_action_on_menu_transition() with a REAL MenuToggle's
// state transitions (same pattern as legacy_mouse_capture_follows_real_menu_toggle_open_then_close_
// transitions above) - confirms the open/close transition logic consults the fullscreen-exclusive
// decision at the right moments across a real open-then-close cycle, not just for hand-set bools.
TEST(foreground_action_follows_real_menu_toggle_open_then_close_transitions) {
    MenuToggle t;  // starts closed
    g_fake_fullscreen_query_calls = 0;
    g_fake_fullscreen_query_result = false;

    bool was_open = t.is_open();
    t.on_key(VK_INSERT, true, false);  // INSERT down: menu opens
    bool is_open_now = t.is_open();
    CHECK(!was_open && is_open_now);
    CHECK(foreground_action_on_menu_transition(was_open, is_open_now,
                                                &fake_is_exclusive_fullscreen_not_exclusive) ==
          ForegroundStealAction::kSteal);
    CHECK_EQ(g_fake_fullscreen_query_calls, 1);

    was_open = t.is_open();
    t.on_key(VK_INSERT, true, false);  // INSERT down again: menu closes
    is_open_now = t.is_open();
    CHECK(was_open && !is_open_now);
    CHECK(foreground_action_on_menu_transition(was_open, is_open_now,
                                                &fake_is_exclusive_fullscreen_not_exclusive) ==
          ForegroundStealAction::kReturnToGame);
    CHECK_EQ(g_fake_fullscreen_query_calls, 1);  // still 1 - the close transition never consults it
}

// ---- FIX-INPUT-FOCUS: re-assert the foreground steal when the game window is re-activated from
// outside WHILE the menu is still open (Alt+Tab back to the game, taskbar click). The open-menu
// steal only establishes the "menu open => trap window holds foreground" invariant once; any
// external re-activation (which arrives as WM_ACTIVATE/WM_ACTIVATEAPP, NOT WM_MOUSEACTIVATE, so the
// existing click-suppression does not cover it) silently broke that invariant and the camera began
// turning again under the visibly-open menu (KNOWN_ISSUES.md, "Alt+Tab z otwartym menu"). This is
// the pure decision half; subclass_wndproc() makes the real SetForegroundWindow() call, same
// pre-existing boundary as the open/close path.

TEST(foreground_action_reasserts_steal_on_game_reactivation_while_menu_open_when_not_exclusive) {
    g_fake_fullscreen_query_calls = 0;
    g_fake_fullscreen_query_result = false;  // not exclusive fullscreen - safe to steal
    CHECK(foreground_action_on_game_reactivated(/*menu_open=*/true,
                                                &fake_is_exclusive_fullscreen_not_exclusive) ==
          ForegroundStealAction::kSteal);
    CHECK_EQ(g_fake_fullscreen_query_calls, 1);  // same safety gate as the open transition
}

TEST(foreground_action_skips_reassert_on_game_reactivation_while_menu_open_when_exclusive) {
    g_fake_fullscreen_query_calls = 0;
    g_fake_fullscreen_query_result = true;  // exclusive fullscreen - unsafe to call SetForegroundWindow
    CHECK(foreground_action_on_game_reactivated(/*menu_open=*/true,
                                                &fake_is_exclusive_fullscreen_not_exclusive) ==
          ForegroundStealAction::kSkipExclusiveFullscreen);
    CHECK_EQ(g_fake_fullscreen_query_calls, 1);
}

TEST(foreground_action_does_nothing_on_game_reactivation_when_menu_is_closed) {
    // Menu closed: the game legitimately holds foreground, nothing to re-assert, and the
    // fullscreen state must not even be queried (no transition worth paying for).
    g_fake_fullscreen_query_calls = 0;
    CHECK(foreground_action_on_game_reactivated(/*menu_open=*/false,
                                                &fake_is_exclusive_fullscreen_not_exclusive) ==
          ForegroundStealAction::kNone);
    CHECK_EQ(g_fake_fullscreen_query_calls, 0);
}

TEST(foreground_action_on_reactivation_treats_a_missing_fullscreen_callback_as_unsafe) {
    // nullptr (no renderer wired one up) defaults to NOT stealing - the SAME conservative direction
    // as the open transition, see IsExclusiveFullscreenFn's own doc comment in win32_input.hpp.
    CHECK(foreground_action_on_game_reactivated(/*menu_open=*/true,
                                                /*is_exclusive_fullscreen=*/nullptr) ==
          ForegroundStealAction::kSkipExclusiveFullscreen);
}

// Pure decision over a raw WM_ACTIVATE/WM_ACTIVATEAPP wparam: is this message telling us the window
// is being ACTIVATED (as opposed to deactivated)? WM_ACTIVATE encodes the state in LOWORD(wparam)
// (WA_INACTIVE vs WA_ACTIVE/WA_CLICKACTIVE); WM_ACTIVATEAPP uses wparam == TRUE. Kept separate and
// host-testable so subclass_wndproc() only wires the real messages to this, not re-derives it.
TEST(activation_message_is_activating_distinguishes_activate_from_deactivate) {
    CHECK(activation_message_is_activating(WM_ACTIVATE, WA_ACTIVE, 0));
    CHECK(activation_message_is_activating(WM_ACTIVATE, WA_CLICKACTIVE, 0));
    CHECK(!activation_message_is_activating(WM_ACTIVATE, WA_INACTIVE, 0));
    // WM_ACTIVATE packs minimized-state in HIWORD - a non-zero HIWORD must not change the decision.
    CHECK(activation_message_is_activating(WM_ACTIVATE, MAKEWPARAM(WA_ACTIVE, 1), 0));
    CHECK(!activation_message_is_activating(WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 1), 0));
    CHECK(activation_message_is_activating(WM_ACTIVATEAPP, TRUE, 0));
    CHECK(!activation_message_is_activating(WM_ACTIVATEAPP, FALSE, 0));
    // Any other message type is never an activation gain.
    CHECK(!activation_message_is_activating(WM_SETFOCUS, 0, 0));
}

// ---- V1 focus-steal port, Important review finding (fix-loop round 1): WM_MOUSEACTIVATE. Mouse
// messages go to whatever window is physically under the cursor regardless of which window
// currently holds OS foreground - the focus-trap window is 0x0 and never shown, so every click on
// the trainer's own menu still lands on the game's window, which receives WM_MOUSEACTIVATE first.
// Its default handling (almost certainly MA_ACTIVATE) would hand foreground straight back to the
// game on the very first click, silently defeating the whole port. subclass_wndproc() itself (the
// real WM_MOUSEACTIVATE interception) is not host-testable (same pre-existing boundary as install_
// win32_input) - this is the pure decision half.

TEST(should_suppress_activation_on_click_is_true_only_while_the_menu_is_open) {
    CHECK(should_suppress_activation_on_click(/*menu_open=*/true));
    CHECK(!should_suppress_activation_on_click(/*menu_open=*/false));
}

// Fix-loop round 2 (Important finding): diagnostics_action_for_transition() is the pure decision
// that replaced reusing ForegroundStealAction's own was_open/is_open_now pair for the
// MouseCaptureDiagnostics summary log/reset - see its own doc comment in win32_input.hpp for why
// that reuse broke once the foreground-steal switch actually works (the close transition then
// typically happens on the focus-trap thread, not on the call that would have reused that pair).
TEST(diagnostics_action_is_log_and_reset_only_on_a_last_seen_open_to_now_closed_transition) {
    CHECK(diagnostics_action_for_transition(/*last_seen_menu_open=*/true, /*menu_open_now=*/false) ==
          DiagnosticsAction::kLogSummaryAndReset);
}

TEST(diagnostics_action_is_reset_only_on_a_last_seen_closed_to_now_open_transition) {
    CHECK(diagnostics_action_for_transition(/*last_seen_menu_open=*/false, /*menu_open_now=*/true) ==
          DiagnosticsAction::kResetForNewSession);
}

TEST(diagnostics_action_is_none_when_last_seen_state_matches_the_current_state) {
    CHECK(diagnostics_action_for_transition(/*last_seen_menu_open=*/true, /*menu_open_now=*/true) ==
          DiagnosticsAction::kNone);
    CHECK(diagnostics_action_for_transition(/*last_seen_menu_open=*/false, /*menu_open_now=*/false) ==
          DiagnosticsAction::kNone);
}

TEST(input_message_queue_rate_limits_overflow_log_events_by_elapsed_time_not_count) {
    InputMessageQueue q;
    const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0xF500));
    const auto t0 = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < InputMessageQueue::kCapacity; ++i) {
        q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), static_cast<WPARAM>(i), 0}, t0);
    }
    // First overflow past capacity logs immediately.
    q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), 9001, 0}, t0);
    CHECK_EQ(q.overflow_log_events_for_test(), 1ull);

    // Many more overflow-causing pushes within the same rate-limit interval must NOT log again,
    // however many of them there are (this is the count-vs-time distinction I-3 asked for).
    for (int i = 0; i < 500; ++i) {
        q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), static_cast<WPARAM>(9002 + i), 0},
                         t0);
    }
    CHECK_EQ(q.overflow_log_events_for_test(), 1ull);

    // Once kOverflowLogInterval has actually elapsed, the next overflow logs again.
    const auto later = t0 + InputMessageQueue::kOverflowLogInterval + std::chrono::milliseconds(1);
    q.push_for_test(QueuedInputMessage{hwnd, static_cast<UINT>(WM_LBUTTONDOWN), 9999, 0}, later);
    CHECK_EQ(q.overflow_log_events_for_test(), 2ull);
}
