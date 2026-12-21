// WndProc subclass gated on ImGui's own WantCaptureMouse/WantCaptureKeyboard flags (Stage 2A Task
// 6). Consumes kt::render::MenuToggle (Task 5) and the real HWND (from IDXGISwapChain1::GetHwnd(),
// valid for swap chains created via CreateSwapChainForHwnd - which is exactly what Task 2 hooks).
//
// should_swallow() is pure logic, host-testable without a real window: INSERT/ESC are handled by
// `toggle` unconditionally (MenuToggle.on_key, called by the subclass proc before should_swallow is
// ever consulted) - they are never gated on want_capture_mouse/keyboard, which are ImGui's own
// notion of whether ITS widgets want the input, not ours (correction point 5). Keyboard/char
// messages are gated on want_capture_keyboard. Legacy mouse messages (WM_MOUSEMOVE/button/wheel) are
// gated on menu-open state ALONE, not on want_capture_mouse - see is_legacy_mouse_capture_active()'s
// own doc comment below for the real-game evidence that made this change (want_capture_mouse, an
// ImGui hover flag, apparently never becomes true during actual gameplay) - except a button-release,
// which is never swallowed regardless of menu state (is_legacy_mouse_button_up() below).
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

// `wm_input_is_mouse_type` is only consulted when msg == WM_INPUT (ignored otherwise - every
// existing non-WM_INPUT call site is unaffected and may omit it, hence the default) - see the
// WM_INPUT branch's own comment in win32_input.cpp for why WM_INPUT needs a dedicated parameter
// instead of being folded into is_mouse_message()'s want_capture_mouse gate.
//
// Task 1 (Stage 2A diagnostic/repair round, stuck mouse button while menu open, raw input):
// `wm_input_has_button_up`, like `wm_input_is_mouse_type`, is only consulted when msg == WM_INPUT
// and is ignored otherwise - every existing call site is unaffected and may omit it, hence the
// default. When a mouse-type WM_INPUT message carries a button-release transition (resolved by the
// caller via raw_mouse_button_flags_have_button_up()/the real wm_input_has_button_up() wrapper in
// win32_input.cpp), should_swallow() lets it through even while the menu is open - otherwise
// holding a mouse button, opening the menu, and releasing it while the menu stays open would leave
// that button logically stuck down in the game forever (KCD2 never sees the release), exactly the
// same severity class as InputMessageQueue::is_critical_message()'s existing KEYUP/BUTTONUP
// protection. The small, bundled motion delta passing through in the same message is an accepted,
// minor trade-off.
bool should_swallow(UINT msg, WPARAM wparam, bool want_capture_mouse, bool want_capture_keyboard,
                     MenuToggle& toggle, bool wm_input_is_mouse_type = false,
                     bool wm_input_has_button_up = false);

// Task 1: pure bitmask logic over a RAWMOUSE::usButtonFlags value - true iff `button_flags` has any
// of the five RI_MOUSE_*_BUTTON_UP bits set (left/right/middle/4/5). A single raw-mouse sample can
// carry a down transition on one button and an up transition on another at the same time, so this
// only ever asks "is ANY button-up bit present", never tries to attribute it to a specific button -
// should_swallow() does not need to know which button, only that letting this message through
// cannot leave anything stuck down. Pure logic over a USHORT, host-testable without a real raw-input
// device or window - unlike the real extraction (win32_input.cpp's anonymous-namespace
// wm_input_has_button_up(LPARAM), which calls the real GetRawInputData(RID_INPUT) against a real
// lParam/HRAWINPUT), which is not (same pre-existing boundary as wm_input_is_mouse_type()).
bool raw_mouse_button_flags_have_button_up(USHORT button_flags);

// Independent-review finding 1 (Problem A fix-round 2): true iff `dw_type` (a RAWINPUTHEADER's own
// dwType field) is RIM_TYPEMOUSE - the only raw-input device type should_swallow() means to treat
// as mouse-capture-relevant. WM_INPUT is not mouse-only - it also carries
// RIM_TYPEKEYBOARD/RIM_TYPEHID - so gating every WM_INPUT message on mouse-capture state without
// checking this would swallow a keyboard key-up delivered via raw input while the cursor happened
// to be hovering an ImGui window, leaving that key logically stuck down in the game (e.g. a held W
// that never releases). Pure logic over a DWORD, host-testable without a real raw-input device -
// unlike the actual RAWINPUTHEADER extraction (win32_input.cpp's anonymous-namespace
// wm_input_is_mouse_type(LPARAM), which calls the real GetRawInputData(RID_HEADER) against a real
// lParam/HRAWINPUT), which is not.
bool is_mouse_type_raw_input_header(DWORD dw_type);

// Problem A (real-game report, Stage 2A): decides ImGuiIO::MouseDrawCursor purely from menu-open
// state - true (ImGui draws its own software mouse cursor) while the menu is open, false while
// closed. Deliberately NOT ShowCursor(): ShowCursor() has a single global, per-process nesting
// counter shared with the game itself, so an unbalanced call there can leave the real OS cursor
// permanently hidden or visible - that specific failure mode is what routing the decision through
// ImGui's own flag avoids. (Independent-review minor finding, fix-round 2: this does NOT mean this
// renderer never touches the OS cursor's visible shape at all - ImGui's own Win32 backend calls
// ::SetCursor() internally while MouseDrawCursor is on, which has no nesting counter and is not the
// mechanism this comment warns against.) Pure logic over a bool, host-testable without a live
// ImGui context (same pattern as should_swallow() above). Wired into production by
// Dx12Renderer::draw_frame() (dx12_renderer.cpp), in the same Present-thread per-frame flow that
// already reads menu_toggle_.is_open() (for draw_proof_of_life()) and calls
// publish_want_capture_flags() right after ImGui::Render().
bool desired_mouse_draw_cursor(bool menu_open);

// I-3 (independent review, Important): true iff `msg` is one this vendored ImGui_ImplWin32's own
// WndProcHandler actually processes (confirmed by reading third_party/imgui/backends/
// imgui_impl_win32.cpp's own switch statement: mouse move/leave/button-down-incl-dblclk/button-up/
// wheel, keyboard incl. WM_SYSKEYDOWN/UP, WM_CHAR, and WM_SETFOCUS/WM_KILLFOCUS - nothing else).
// Exposed as a free function (same pattern as should_swallow()) so subclass_wndproc() can filter
// what it queues to exactly this set - every other message a window receives (WM_NCHITTEST,
// WM_SETCURSOR, WM_TIMER, WM_PAINT, WM_INPUT, ...) is pure waste to queue: it does nothing once
// replayed, and in real game traffic several of those (WM_NCHITTEST/WM_SETCURSOR in particular)
// precede almost every WM_MOUSEMOVE, which meant the back of the queue was rarely actually a
// WM_MOUSEMOVE and Fix 1's coalescing rarely fired. Host-testable without a real window, unlike the
// actual wiring into subclass_wndproc (which calls it) - same pre-existing limitation as
// install_win32_input/remove_win32_input, see this file's own header comment.
bool is_queueable_message(UINT msg);

// Task 2 (Stage 2A diagnostic/repair round): an explicit, separate, independently-queryable concept
// for "mouse capture is active right now", distinct from menu-open state and from each other.
// Previously this was decided purely inline inside should_swallow(); pulling it out into named,
// pure, host-testable functions makes the two capture mechanisms (raw-input vs. legacy) visibly
// separate rather than two branches of the same inline condition. should_swallow()'s own
// toggle.is_open() early-return for the fully-closed case stays as-is in should_swallow() itself -
// these two functions model what happens once the caller already knows the menu is open.

// True iff raw-input (WM_INPUT) mouse motion/buttons are being captured by the menu right now.
// Matches finding 3's existing design decision: raw-input capture is gated on menu-open alone, not
// on ImGui's own hover flag (want_capture_mouse) - see should_swallow()'s own WM_INPUT comment for
// why hover-gating raw input cannot be relied on.
bool is_raw_mouse_capture_active(bool menu_open);

// True iff legacy (WM_MOUSEMOVE/button/wheel) mouse input is being captured by the menu right now.
//
// Legacy-mouse real-game diagnostic round (trainer.log mouse-capture counters, two actual KCD2 play
// sessions, user-confirmed camera behavior): both sessions logged
// "legacy mouse: 339 received, 0 swallowed" and "legacy mouse: 134 received, 0 swallowed"
// respectively when the menu closed, while raw-input (WM_INPUT) mouse counters were 0 received in
// both - so this hook saw legacy WM_MOUSEMOVE traffic and no WM_INPUT traffic at all. That is
// consistent with KCD2's camera reading movement through legacy WM_MOUSEMOVE, but it does not prove
// it: a zero WM_INPUT count is equally consistent with the game draining raw input itself via
// GetRawInputBuffer (which the OS documents as removing WM_INPUT from the queue before any WndProc
// ever sees it), with DirectInput polling, or with plain GetCursorPos/SetCursorPos-based cursor-delta
// polling - none of which this diagnostic can tell apart from each other. Independent-review finding
// (legacy-mouse-capture-fix round): this file's own prior wording overstated this as settled fact;
// it is not - and the
// user confirmed the camera kept turning the whole time the menu was open, returning to normal only
// once the menu was closed. Every single one of those 339/134 legacy messages was let through,
// because the previous version of this function (`menu_open && want_capture_mouse`) gated legacy
// capture on ImGui's own hover flag (want_capture_mouse is true only while the OS cursor position
// happens to be over an ImGui widget). That flag apparently never becomes true during real
// gameplay - almost certainly because the game clips/recenters the OS cursor every frame regardless
// of this trainer's own menu, pinning ImGui's notion of cursor position somewhere that never
// registers as "over the menu".
//
// Fix: this function now matches is_raw_mouse_capture_active() above exactly, and for the same
// reason should_swallow()'s own WM_INPUT comment in win32_input.cpp already gives (finding 3,
// applied to raw input in the previous round): capture is decided purely from menu-open state.
// `want_capture_mouse` is intentionally no longer consulted by this function's returned value - it
// stays a parameter only for call-site/signature stability (should_swallow() still receives and
// passes it through unchanged); the body now ignores it via an explicit `(void)` cast, documented at
// the definition in win32_input.cpp. Accepted trade-off, same as the existing raw-input behavior:
// clicking the game world through a menu that only covers part of the screen no longer works while
// the menu is open (every legacy mouse message is swallowed unconditionally) - correctness (the
// camera must stop turning) outweighs that convenience, and clicking through still works the instant
// the menu closes.
bool is_legacy_mouse_capture_active(bool menu_open, bool want_capture_mouse);

// True iff `msg` is a legacy mouse BUTTON-RELEASE message - WM_LBUTTONUP/WM_RBUTTONUP/WM_MBUTTONUP
// only (not WM_XBUTTONUP, which is_mouse_message() in win32_input.cpp does not cover either, and
// this function does not expand that scope). should_swallow() checks this FIRST, before consulting
// is_legacy_mouse_capture_active() above at all, and never swallows a button-up regardless of
// menu-open state or want_capture_mouse: now that legacy mouse capture above is unconditional while
// the menu is open, without this exception holding a mouse button, opening the menu, and releasing
// it while the menu stays open would leave that button logically stuck down in the game forever
// (KCD2 would never see the release) - the same severity class as
// InputMessageQueue::is_critical_message()'s existing KEYUP/BUTTONUP protection, and the same
// stuck-button failure mode already fixed for raw-input mouse capture in the previous round
// (should_swallow()'s own wm_input_has_button_up parameter, above). Pure logic over a UINT,
// host-testable without a real window - same pattern as is_mouse_type_raw_input_header() above.
bool is_legacy_mouse_button_up(UINT msg);

// Task 3 (Stage 2A diagnostic/repair round): pure bookkeeping (no logging, no Win32 calls) that
// counts what subclass_wndproc() observed during one "menu open" session, so a real-game test can
// show concretely whether raw input / legacy mouse messages reached this hook at all while the
// camera kept turning - evidence for or against the hypothesis that KCD2 reads the camera through a
// channel outside this hook's reach entirely (DirectInput polling, or buffered raw input via
// GetRawInputBuffer, both of which bypass the Windows message queue and WM_INPUT/WM_MOUSEMOVE
// dispatch altogether - see should_swallow()'s own WM_INPUT comment for the hover-vs-menu-open
// design rationale this diagnostic exists to test). This does NOT fix or claim to fix the
// camera-rotation bug; it only gives the next real-game trainer.log something concrete to read.
//
// Single-thread assumption, deliberately undocumented with a mutex: this is only ever touched from
// the window thread (same thread subclass_wndproc() already runs on), never from the Present
// thread - so, unlike InputMessageQueue above (which IS shared across those two threads), nothing
// here needs synchronization.
class MouseCaptureDiagnostics {
public:
    void record_raw_mouse(bool swallowed, bool button_up_passthrough);
    void record_legacy_mouse(bool swallowed);
    void reset();

    unsigned long long raw_mouse_received() const;
    unsigned long long raw_mouse_swallowed() const;
    unsigned long long raw_mouse_button_up_passthrough() const;
    unsigned long long legacy_mouse_received() const;
    unsigned long long legacy_mouse_swallowed() const;

private:
    unsigned long long raw_mouse_received_ = 0;
    unsigned long long raw_mouse_swallowed_ = 0;
    unsigned long long raw_mouse_button_up_passthrough_ = 0;
    unsigned long long legacy_mouse_received_ = 0;
    unsigned long long legacy_mouse_swallowed_ = 0;
};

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
//   - on overflow, evicts the OLDEST entry (FIFO) to make room - except it never evicts a "critical"
//     message (is_critical_message() below) while any other entry can be evicted instead; if
//     literally every queued entry is itself critical (a pathological case - see is_critical_message()),
//     the oldest entry is evicted anyway, since growing unbounded would be strictly worse -
//     documented and tested as that exact edge case;
//   - on drain(), discards (never replays) any entry older than kStaleAfter - except a critical
//     message, which is ALWAYS replayed regardless of age;
//   - tracks dropped/coalesced/stale-discarded counts for diagnostics (test-observable via the
//     accessors below; overflow is also logged - rate-limited by elapsed time, not call count, and
//     after releasing the queue mutex - by win32_input.cpp's push());
//   - I-1/I-2 (independent review, Important): sets input_lost_ whenever ANYTHING is overflow-evicted
//     or stale-discarded, consumed exactly once by drain_input_queue_for_imgui() to call ImGui's own
//     ClearInputKeys()/ClearInputMouse() before replaying survivors - this bounds stuck state no
//     matter which specific message type was actually lost (see consume_input_lost() below).
//
// I-1 (independent review, Important): "critical" (never evicted/stale-discarded unless nothing
// else is evictable) originally meant only WM_KEYUP/WM_SYSKEYUP. That missed two real stuck-input
// risks: ImGui's own mouse-button state (io.MouseDown[]) is tracked purely from
// WM_LBUTTONUP/RBUTTONUP/MBUTTONUP/XBUTTONUP messages, so losing one of those is exactly as
// dangerous as losing a KEYUP; and WM_KILLFOCUS/WM_SETFOCUS are what
// ImGui_ImplWin32_WndProcHandler uses to call io.AddFocusEvent(), which per imgui.h's own doc
// comment on ConfigDebugIgnoreFocusLoss is what actually calls ClearInputKeys()/ClearInputMouse() on
// real focus loss - losing a KILLFOCUS during an extended minimized/no-draw period (the realistic
// Alt-Tab-on-a-fullscreen-game case) is exactly the "stuck LeftAlt forever" scenario. Deliberately
// NOT included: WM_ACTIVATEAPP/WM_CAPTURECHANGED (suggested by the review, but confirmed absent
// from this vendored imgui_impl_win32.cpp's own WndProcHandler switch entirely - protecting them
// would cost queue slots for messages that have zero effect on ImGui state in this ImGui version).
class InputMessageQueue {
public:
    // Fixed, bounded capacity. 256 is generous for one frame's worth of real input - even a flood of
    // distinct (non-mouse-move) messages - while keeping worst-case memory to a small, fixed
    // footprint (sizeof(QueuedInputMessage) * 256, a few KB) no matter how long draining stays
    // stopped.
    static constexpr std::size_t kCapacity = 256;

    // An entry still queued this long after it was pushed is discarded (never replayed) on drain()
    // - except a critical message (is_critical_message() above). 250ms is several frames even at a
    // low/degraded frame rate: old enough that the input can no longer reflect the user's current
    // intent, young enough that one slow frame does not lose real input.
    static constexpr std::chrono::milliseconds kStaleAfter{250};

    // I-3 (independent review, Important): minimum elapsed time between overflow log lines - replaces
    // the previous "every 50th drop" count-based limiter, which under sustained overflow (no
    // consumer draining at all) could still log many lines per second since messages can arrive far
    // faster than 50 per second. 2 seconds keeps trainer.log informative without flooding it, while
    // still logging promptly (immediately) on the very first overflow.
    static constexpr std::chrono::milliseconds kOverflowLogInterval{2000};

    // Stamps `message` with steady_clock::now() (overwriting any timestamp the caller set) and
    // enqueues it, applying coalescing/overflow-eviction as described above.
    void push(const QueuedInputMessage& message);
    // Moves every currently-queued message out (the queue is empty after this call), discarding any
    // entry stale per kStaleAfter (except a critical message - see above), and returns the rest in
    // the order they were pushed (FIFO).
    std::vector<QueuedInputMessage> drain();

    // Test-only: push()/drain() with an explicit timestamp/"now" instead of the real clock, so a
    // test can deterministically exercise staleness/log-rate-limiting without sleeping. Apply the
    // exact same coalescing/eviction/staleness logic as push()/drain() - just with the clock reading
    // supplied by the caller instead of steady_clock::now().
    void push_for_test(const QueuedInputMessage& message, std::chrono::steady_clock::time_point timestamp);
    std::vector<QueuedInputMessage> drain_for_test(std::chrono::steady_clock::time_point now);

    // Diagnostics (Fix 1 requirement) - test/log-observable counts, each monotonically increasing
    // for this queue's lifetime.
    unsigned long long dropped_count() const;          // evicted for overflow (FIFO/pathological)
    unsigned long long coalesced_count() const;         // WM_MOUSEMOVE merged into an existing entry
    unsigned long long stale_discarded_count() const;   // discarded on drain() for being too old

    // I-1: returns whether anything has been lost (overflow-evicted or stale-discarded) since the
    // last call to this method, and clears that flag as a side effect (so it is reported exactly
    // once per loss, not repeatedly). Present-thread-only in production (called from
    // drain_input_queue_for_imgui(), immediately before replaying drain()'s own result) - but pure
    // bookkeeping, like the rest of this class, so host-testable without a real window or ImGui.
    bool consume_input_lost();

    // Test-only: current queue depth without draining it (same "_for_test" convention as
    // dx12_renderer.hpp's reinit_count_for_test() etc.).
    std::size_t size_for_test() const;

    // Test-only: how many times push() actually decided to log an overflow (i.e. how many real
    // kt::log::warn() calls the production code path would have made) - lets a test prove the
    // elapsed-time rate limit without capturing real log output (kt::log has no in-memory capture
    // facility, and write() is a silent no-op when kt::log::open() was never called, which it never
    // is in this test binary).
    unsigned long long overflow_log_events_for_test() const;

private:
    // I-1: broadened from the original "is_key_up_message" (WM_KEYUP/WM_SYSKEYUP only) - see the
    // class comment above for exactly which messages this covers and why.
    static bool is_critical_message(UINT msg) {
        switch (msg) {
            case WM_KEYUP:
            case WM_SYSKEYUP:
            case WM_LBUTTONUP:
            case WM_RBUTTONUP:
            case WM_MBUTTONUP:
            case WM_XBUTTONUP:
            case WM_KILLFOCUS:
            case WM_SETFOCUS:
                return true;
            default:
                return false;
        }
    }

    void push_impl(const QueuedInputMessage& message, std::chrono::steady_clock::time_point now);
    std::vector<QueuedInputMessage> drain_impl(std::chrono::steady_clock::time_point now);

    mutable std::mutex mutex_;
    std::vector<QueuedInputMessage> messages_;
    unsigned long long dropped_ = 0;
    unsigned long long coalesced_ = 0;
    unsigned long long stale_discarded_ = 0;
    unsigned long long overflow_log_events_ = 0;
    // I-3: elapsed-time (not call-count) rate limit for the overflow log line.
    bool has_logged_overflow_ = false;
    std::chrono::steady_clock::time_point last_overflow_log_time_{};
    // I-1: set whenever push_impl() overflow-evicts or drain_impl() stale-discards anything; cleared
    // only by consume_input_lost().
    bool input_lost_ = false;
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
