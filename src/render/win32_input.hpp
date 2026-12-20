// WndProc subclass gated on ImGui's own WantCaptureMouse/WantCaptureKeyboard flags (Stage 2A Task
// 6). Consumes kt::render::MenuToggle (Task 5) and the real HWND (from IDXGISwapChain1::GetHwnd(),
// valid for swap chains created via CreateSwapChainForHwnd - which is exactly what Task 2 hooks).
//
// should_swallow() is pure logic, host-testable without a real window: INSERT/ESC are handled by
// `toggle` unconditionally (MenuToggle.on_key, called by the subclass proc before should_swallow is
// ever consulted) - they are never gated on want_capture_mouse/keyboard, which are ImGui's own
// notion of whether ITS widgets want the input, not ours (correction point 5). Mouse messages are
// gated on want_capture_mouse, keyboard/char messages on want_capture_keyboard - independently,
// every message: the menu can be open while the cursor is off any ImGui widget, in which case mouse
// input must still reach the game.
//
// Finding C2 (final whole-branch review): the subclass proc below runs on the game's *window*
// thread, while ImGui::NewFrame()/ImGui::Render() run on the game's *Present* thread - two
// different, unsynchronized threads for a game engine (such as CryEngine/KCD2) that presents from a
// dedicated render thread. The subclass proc therefore never calls any ImGui function directly
// anymore (that used to mean ImGui_ImplWin32_WndProcHandler() pushing into ImGui's own internal
// InputEventsQueue from the window thread, concurrently with NewFrame() draining that same queue on
// the Present thread - an unguarded, continuously-exercised data race). Instead:
//   1. The subclass proc only ever pushes the raw (hwnd, msg, wparam, lparam) tuple into
//      InputMessageQueue, below - a small mutex-guarded FIFO, pure bookkeeping, host-testable
//      without a real window or ImGui.
//   2. drain_input_queue_for_imgui() must be called only from the Present thread, immediately
//      before ImGui::NewFrame(): it drains that queue and replays each message through
//      ImGui_ImplWin32_WndProcHandler() there, so ImGui is only ever touched from the Present
//      thread.
//   3. should_swallow() no longer reads ImGui::GetIO() from the window thread (itself a
//      cross-thread ImGui touch); it is handed want_capture_mouse/want_capture_keyboard, which the
//      subclass proc now reads from std::atomic<bool> state that publish_want_capture_flags() (also
//      Present-thread-only) updates once per frame, right after ImGui::Render().
#pragma once

#include "render/input_toggle.hpp"

#include <chrono>
#include <cstddef>
#include <mutex>
#include <vector>

#include <windows.h>

namespace kt::render {

bool should_swallow(UINT msg, WPARAM wparam, bool want_capture_mouse, bool want_capture_keyboard,
                     MenuToggle& toggle);

// One raw Win32 message, captured on the window thread for later replay on the Present thread.
//
// Fix 1 (final whole-branch re-review): `timestamp` is stamped by InputMessageQueue::push() itself
// (steady_clock::now() at push time, overwriting whatever the caller set) - not by whoever
// constructs this struct. drain() uses it to discard (never replay) a long-stale backlog rather
// than bursting it through ImGui the moment drawing resumes after an outage. See
// InputMessageQueue::kStaleAfter.
struct QueuedInputMessage {
    HWND hwnd = nullptr;
    UINT msg = 0;
    WPARAM wparam = 0;
    LPARAM lparam = 0;
    std::chrono::steady_clock::time_point timestamp{};
};

// Mutex-guarded, BOUNDED FIFO of QueuedInputMessage: the window thread only ever push()es, the
// Present thread only ever drain()s (via drain_input_queue_for_imgui() below) - decoupling the two
// so neither ever touches ImGui from the other's thread. Pure bookkeeping: push()/drain() never
// touch ImGui or any D3D12 state, so this class is host-testable without a real window.
//
// Fix 1 (final whole-branch re-review): before this fix, this queue had no size limit at all. If
// the renderer stops draining - Error status, minimized, repeatedly failing reinit, or any other
// reason draw_frame() stops running - every window message queued forever: unbounded memory growth,
// then a burst replay of a long stale backlog the moment drawing resumed. This class now:
//   - never grows past kCapacity entries (no unbounded allocation, ever);
//   - coalesces consecutive WM_MOUSEMOVE for the same window into one entry in place, so mouse-move
//     spam alone cannot fill the queue;
//   - on overflow, evicts the OLDEST entry (FIFO) to make room - except it never evicts a
//     WM_KEYUP/WM_SYSKEYUP while any other entry can be evicted instead (losing a key-up, not a
//     stale mouse position, is what would leave ImGui believing a key is still held down forever);
//     if literally every queued entry is itself a KEYUP/SYSKEYUP (a pathological case that cannot
//     occur with real input - a key actually held down does not re-send KEYUP), the oldest entry is
//     evicted anyway, since growing unbounded would be strictly worse - documented and tested as
//     that exact edge case;
//   - on drain(), discards (never replays) any entry older than kStaleAfter - except
//     WM_KEYUP/WM_SYSKEYUP, which are ALWAYS replayed regardless of age, for the same stuck-key
//     reason as above: as long as a KEYUP was ever successfully pushed (i.e. not lost to the
//     pathological overflow fallback just described), it will eventually be replayed to ImGui;
//   - tracks dropped/coalesced/stale-discarded counts for diagnostics (test-observable via the
//     accessors below; overflow is also logged, rate-limited, by win32_input.cpp's push()).
class InputMessageQueue {
public:
    // Fixed, bounded capacity. 256 is generous for one frame's worth of real input - even a flood of
    // distinct (non-mouse-move) messages - while keeping worst-case memory to a small, fixed
    // footprint (sizeof(QueuedInputMessage) * 256, a few KB) no matter how long draining stays
    // stopped.
    static constexpr std::size_t kCapacity = 256;

    // An entry still queued this long after it was pushed is discarded (never replayed) on drain()
    // - except WM_KEYUP/WM_SYSKEYUP, see the class comment above. 250ms is several frames even at a
    // low/degraded frame rate: old enough that the input can no longer reflect the user's current
    // intent, young enough that one slow frame does not lose real input.
    static constexpr std::chrono::milliseconds kStaleAfter{250};

    // Stamps `message` with steady_clock::now() (overwriting any timestamp the caller set) and
    // enqueues it, applying coalescing/overflow-eviction as described above.
    void push(const QueuedInputMessage& message);
    // Moves every currently-queued message out (the queue is empty after this call), discarding any
    // entry stale per kStaleAfter (except KEYUP/SYSKEYUP - see above), and returns the rest in the
    // order they were pushed (FIFO).
    std::vector<QueuedInputMessage> drain();

    // Test-only: push()/drain() with an explicit timestamp/"now" instead of the real clock, so a
    // test can deterministically exercise staleness without sleeping. Apply the exact same
    // coalescing/eviction/staleness logic as push()/drain() - just with the clock reading supplied
    // by the caller instead of steady_clock::now().
    void push_for_test(const QueuedInputMessage& message, std::chrono::steady_clock::time_point timestamp);
    std::vector<QueuedInputMessage> drain_for_test(std::chrono::steady_clock::time_point now);

    // Diagnostics (Fix 1 requirement) - test/log-observable counts, each monotonically increasing
    // for this queue's lifetime.
    unsigned long long dropped_count() const;          // evicted for overflow (FIFO/pathological)
    unsigned long long coalesced_count() const;         // WM_MOUSEMOVE merged into an existing entry
    unsigned long long stale_discarded_count() const;   // discarded on drain() for being too old

    // Test-only: current queue depth without draining it (same "_for_test" convention as
    // dx12_renderer.hpp's reinit_count_for_test() etc.).
    std::size_t size_for_test() const;

private:
    static bool is_key_up_message(UINT msg) { return msg == WM_KEYUP || msg == WM_SYSKEYUP; }

    void push_impl(const QueuedInputMessage& message, std::chrono::steady_clock::time_point now);
    std::vector<QueuedInputMessage> drain_impl(std::chrono::steady_clock::time_point now);

    mutable std::mutex mutex_;
    std::vector<QueuedInputMessage> messages_;
    unsigned long long dropped_ = 0;
    unsigned long long coalesced_ = 0;
    unsigned long long stale_discarded_ = 0;
};

// Subclasses hwnd's WndProc (via SetWindowLongPtrW(GWLP_WNDPROC)), saving the original proc. The
// subclass proc calls toggle.on_key() for every WM_KEYDOWN/WM_KEYUP (reading the repeat bit from
// lParam bit 30) before anything else, then pushes the raw message onto this module's
// InputMessageQueue (never calling ImGui directly - see the Finding C2 note above), then
// should_swallow() (reading the want-capture flags most recently published by
// publish_want_capture_flags()) to decide whether to swallow (return without forwarding) or fall
// through via CallWindowProcW to the saved original. Safe to call again for the same hwnd this
// module already owns (just refreshes the stored `toggle` reference); if a different hwnd is
// currently subclassed, that one is cleanly removed first via remove_win32_input(). Returns false
// (and logs) if the WndProc could not be subclassed.
bool install_win32_input(HWND hwnd, MenuToggle& toggle);

// Restores the original WndProc - but only if the live WndProc is still this module's own subclass
// proc; otherwise refuses and logs (same chain-safety contract as dx12_hook.cpp's remove()), rather
// than blindly overwriting whatever another module installed on top. A safe no-op if nothing is
// currently installed.
void remove_win32_input();

// Present-thread-only: drains this module's InputMessageQueue and replays each message through
// ImGui_ImplWin32_WndProcHandler(). Must be called immediately before ImGui::NewFrame() every
// frame, from the same thread that calls NewFrame()/Render() - never from the window thread.
void drain_input_queue_for_imgui();

// Present-thread-only: publishes ImGui's own WantCaptureMouse/WantCaptureKeyboard (as read right
// after ImGui::Render(), once per frame) into the atomics should_swallow() reads from the window
// thread via the subclass proc - so the window thread never reads ImGui::GetIO() itself.
void publish_want_capture_flags(bool want_capture_mouse, bool want_capture_keyboard);

}  // namespace kt::render
