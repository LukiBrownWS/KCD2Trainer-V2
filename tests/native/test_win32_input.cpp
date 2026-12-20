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
