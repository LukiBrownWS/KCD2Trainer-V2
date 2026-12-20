#include "render/win32_input.hpp"

#include "core/log.hpp"

#include <atomic>

#include <imgui.h>
#include <imgui_impl_win32.h>

// imgui_impl_win32.h intentionally comments this declaration out (in a #if 0 block) to avoid
// dragging a <windows.h> dependency into that header; its own doc comment there says to copy this
// forward declaration into the including .cpp - which is already including <windows.h> via
// win32_input.hpp - and call it directly, which is what drain_input_queue_for_imgui() below does
// (never subclass_wndproc() - see the Finding C2 note in win32_input.hpp: the window thread must
// never call into ImGui directly).
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace kt::render {

namespace {

// Documented winuser.h virtual-key codes (see the matching note in input_toggle.cpp/test_input_toggle.cpp).
constexpr int kVkInsert = 0x2D;
constexpr int kVkEscape = 0x1B;

// Published only from the Present thread (publish_want_capture_flags(), called right after
// ImGui::Render()); read from the window thread by subclass_wndproc()/should_swallow(). This is
// what lets the window thread decide whether to swallow a message without ever reading
// ImGui::GetIO() itself (Finding C2).
std::atomic<bool> g_want_capture_mouse{false};
std::atomic<bool> g_want_capture_keyboard{false};

// Window-thread-to-Present-thread handoff for raw input messages (Finding C2). Module-level, same
// single-installation assumption as g_hwnd/g_toggle below.
InputMessageQueue g_input_queue;

bool is_mouse_message(UINT msg) {
    switch (msg) {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MOUSEWHEEL:
            return true;
        default:
            return false;
    }
}

bool is_keyboard_message(UINT msg) {
    switch (msg) {
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_CHAR:
            return true;
        default:
            return false;
    }
}

// Problem A (real-game report): should_swallow()'s own mouse-message classification - deliberately
// separate from is_mouse_message() above. is_mouse_message() stays scoped to exactly what
// is_queueable_message() needs (the legacy mouse messages ImGui's own vendored backend actually
// processes - confirmed by reading third_party/imgui/backends/imgui_impl_win32.cpp's own
// WndProcHandler switch statement, which has no WM_INPUT case at all, so queueing WM_INPUT for
// replay would be pure waste). should_swallow()'s job is different: it decides whether a message
// reaches the GAME at all while the menu has mouse capture, and CryEngine-family games (KCD2's own
// engine family) commonly read mouse-look via raw input (RegisterRawInputDevices + WM_INPUT +
// GetRawInputData) rather than legacy WM_MOUSEMOVE - never touching any message is_mouse_message()
// covers. Before this fix, should_swallow() fell through to `return false` for WM_INPUT
// unconditionally, so a WM_INPUT message was always forwarded to the game regardless of menu state
// or want_capture_mouse - letting the mouse keep turning the camera the whole time.
bool is_swallow_gated_mouse_message(UINT msg) { return is_mouse_message(msg) || msg == WM_INPUT; }

}  // namespace

// I-3 (independent review, Important): see win32_input.hpp's own doc comment. Not in the anonymous
// namespace - declared in win32_input.hpp so it is directly testable, same pattern as
// should_swallow().
bool is_queueable_message(UINT msg) {
    if (is_mouse_message(msg)) return true;
    switch (msg) {
        case WM_NCMOUSEMOVE:
        case WM_MOUSELEAVE:
        case WM_NCMOUSELEAVE:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
        case WM_XBUTTONDBLCLK:
        case WM_MOUSEHWHEEL:
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            return true;
        default:
            return is_keyboard_message(msg);  // WM_KEYDOWN/WM_KEYUP/WM_CHAR
    }
}

namespace {

// ---- module state: single live subclass, matching dx12_hook.cpp's single-controlling-thread/
// single-installation assumption. ----
HWND g_hwnd = nullptr;
WNDPROC g_original_wndproc = nullptr;
MenuToggle* g_toggle = nullptr;

LRESULT CALLBACK subclass_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

void remove_win32_input_impl();

LRESULT CALLBACK subclass_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    // Every WM_KEYDOWN/WM_KEYUP reaches MenuToggle's own on_key path first, before anything else -
    // so INSERT/ESC are never affected by should_swallow()'s gating below. Bit 30 of lParam is the
    // "previous key state" bit: 1 means this is an auto-repeat, which MenuToggle treats as a no-op.
    if ((msg == WM_KEYDOWN || msg == WM_KEYUP) && g_toggle) {
        const bool down = (msg == WM_KEYDOWN);
        const bool repeat = down && ((lparam & (1 << 30)) != 0);
        g_toggle->on_key(static_cast<int>(wparam), down, repeat);
    }

    // Finding C2: never call ImGui_ImplWin32_WndProcHandler() (or any other ImGui function) from
    // this thread - this is the game's own window thread, which for an engine that presents from a
    // dedicated render thread (e.g. CryEngine/KCD2) is a different, unsynchronized thread from the
    // one that calls ImGui::NewFrame()/Render(). Queue the raw message instead; the Present thread
    // replays it through ImGui_ImplWin32_WndProcHandler() via drain_input_queue_for_imgui(),
    // immediately before its own NewFrame() call.
    //
    // I-3 (independent review, Important): only queue what is_queueable_message() says this ImGui
    // backend actually processes - a real window receives many more messages per frame
    // (WM_NCHITTEST/WM_SETCURSOR typically precede every WM_MOUSEMOVE, plus WM_TIMER, WM_INPUT,
    // WM_PAINT, ...) that do nothing once replayed through ImGui_ImplWin32_WndProcHandler(), and
    // queueing them anyway both wasted capacity and meant WM_MOUSEMOVE was rarely actually at the
    // back of the queue for Fix 1's coalescing to find.
    if (is_queueable_message(msg)) {
        g_input_queue.push(QueuedInputMessage{hwnd, msg, wparam, lparam});
    }

    if (g_toggle) {
        const bool want_mouse = g_want_capture_mouse.load(std::memory_order_acquire);
        const bool want_keyboard = g_want_capture_keyboard.load(std::memory_order_acquire);
        if (should_swallow(msg, wparam, want_mouse, want_keyboard, *g_toggle)) {
            return 0;  // swallowed - never forwarded to the original WndProc
        }
    }

    return CallWindowProcW(g_original_wndproc, hwnd, msg, wparam, lparam);
}

void remove_win32_input_impl() {
    if (!g_hwnd) return;  // nothing installed - safe no-op
    auto live = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(g_hwnd, GWLP_WNDPROC));
    if (live != &subclass_wndproc) {
        kt::log::warn("win32_input: refused to restore WndProc - live proc is no longer our "
                       "subclass (another module chained on top of us); leaving it installed");
        return;
    }
    SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_original_wndproc));
    g_hwnd = nullptr;
    g_original_wndproc = nullptr;
    g_toggle = nullptr;
}

}  // namespace

bool should_swallow(UINT msg, WPARAM wparam, bool want_capture_mouse, bool want_capture_keyboard,
                     MenuToggle& toggle) {
    if (!toggle.is_open()) return false;  // menu closed: always click-through
    // Problem A: gated on is_swallow_gated_mouse_message() (is_mouse_message() plus WM_INPUT), not
    // is_mouse_message() alone - see that function's own comment above for why WM_INPUT must be
    // gated here but never queued for ImGui replay.
    if (is_swallow_gated_mouse_message(msg)) return want_capture_mouse;
    if (is_keyboard_message(msg)) {
        if (wparam == static_cast<WPARAM>(kVkInsert) || wparam == static_cast<WPARAM>(kVkEscape)) {
            return false;  // INSERT/ESC are MenuToggle's own, never ImGui-want-capture-gated
        }
        return want_capture_keyboard;
    }
    return false;
}

// Problem A cursor handling: see win32_input.hpp's own doc comment on this function.
bool desired_mouse_draw_cursor(bool menu_open) { return menu_open; }

bool install_win32_input(HWND hwnd, MenuToggle& toggle) {
    if (!hwnd) return false;

    if (g_hwnd == hwnd && g_original_wndproc) {
        g_toggle = &toggle;  // already subclassed for this hwnd; just refresh the toggle reference
        return true;
    }
    if (g_hwnd) {
        // A different hwnd was subclassed before (e.g. device-loss reinit onto a new window) -
        // clean that one up first rather than leaking it or double-subclassing.
        remove_win32_input_impl();
    }

    auto original = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&subclass_wndproc)));
    if (!original) {
        kt::log::error("win32_input: SetWindowLongPtrW failed to install the WndProc subclass");
        return false;
    }

    g_hwnd = hwnd;
    g_original_wndproc = original;
    g_toggle = &toggle;
    return true;
}

void remove_win32_input() { remove_win32_input_impl(); }

void InputMessageQueue::push(const QueuedInputMessage& message) {
    push_impl(message, std::chrono::steady_clock::now());
}

void InputMessageQueue::push_for_test(const QueuedInputMessage& message,
                                       std::chrono::steady_clock::time_point timestamp) {
    push_impl(message, timestamp);
}

std::vector<QueuedInputMessage> InputMessageQueue::drain() {
    return drain_impl(std::chrono::steady_clock::now());
}

std::vector<QueuedInputMessage> InputMessageQueue::drain_for_test(std::chrono::steady_clock::time_point now) {
    return drain_impl(now);
}

void InputMessageQueue::push_impl(const QueuedInputMessage& message, std::chrono::steady_clock::time_point now) {
    QueuedInputMessage stamped = message;
    stamped.timestamp = now;

    // I-3 (independent review, Important): compute whether/what to log while the lock is held (the
    // decision itself depends on dropped_/last_overflow_log_time_), but do not call kt::log::warn()
    // until AFTER the lock is released below - logging while holding this mutex meant the window
    // thread's subclass proc could block on log I/O (kt::log::write() does an fflush()) while
    // holding the lock the Present thread's drain()/push() also needs.
    bool should_log = false;
    unsigned long long dropped_snapshot = 0;
    unsigned long long coalesced_snapshot = 0;
    unsigned long long stale_snapshot = 0;
    bool pathological = false;

    {
        std::lock_guard<std::mutex> lock(mutex_);

        // Coalesce redundant WM_MOUSEMOVE: if the most recently queued entry is also a WM_MOUSEMOVE
        // for the same window, overwrite it in place instead of appending - mouse-move spam alone
        // must never be able to fill the queue.
        if (stamped.msg == WM_MOUSEMOVE && !messages_.empty()) {
            QueuedInputMessage& back = messages_.back();
            if (back.msg == WM_MOUSEMOVE && back.hwnd == stamped.hwnd) {
                back = stamped;
                ++coalesced_;
                return;
            }
        }

        if (messages_.size() >= kCapacity) {
            // Overflow: evict the OLDEST entry (FIFO) to make room. Never evict a critical message
            // (is_critical_message()) while any other entry can be evicted instead - losing one of
            // those would leave ImGui believing a key/button is still held down, or never learn a
            // real focus loss happened, which is strictly worse than losing some other,
            // soon-replaceable event.
            auto victim = messages_.end();
            for (auto it = messages_.begin(); it != messages_.end(); ++it) {
                if (!is_critical_message(it->msg)) {
                    victim = it;
                    break;
                }
            }
            if (victim == messages_.end()) {
                // Every single queued entry is itself critical - a genuine pathological case (e.g.
                // 256 consecutive key releases with no consumer ever draining - documented and
                // exercised by input_message_queue_pathological_all_keyup_overflow_still_bounds_the_queue).
                // There is no eviction left that avoids dropping one; evict the oldest entry anyway -
                // growing unbounded would be strictly worse. I-2 (independent review): this is
                // exactly the gap the input_lost_ flag below closes - even though a specific critical
                // message is unavoidably lost here, consume_input_lost() still reports a loss
                // happened, so drain_input_queue_for_imgui() still does its full
                // ClearInputKeys()/ClearInputMouse() before replaying survivors, independently of
                // which specific message this eviction had to sacrifice.
                victim = messages_.begin();
                pathological = true;
            }
            messages_.erase(victim);
            ++dropped_;
            input_lost_ = true;  // I-1: something was lost - let the Present thread know on drain.

            // I-3: rate-limit by elapsed time, not call count - a count-based limiter ("every 50th
            // drop") can still log many lines per second if messages arrive fast enough; an
            // elapsed-time limiter cannot.
            if (!has_logged_overflow_ || (now - last_overflow_log_time_) >= kOverflowLogInterval) {
                has_logged_overflow_ = true;
                last_overflow_log_time_ = now;
                ++overflow_log_events_;
                should_log = true;
                // M-3 (independent review): surface dropped/coalesced/stale-discarded together, not
                // just the drop count - the user's original Fix 1 requirement explicitly asked for
                // "diagnostyka liczby odrzuconych i scalonych komunikatów" (diagnostics of
                // dropped/coalesced counts), and these accessors previously had no production caller.
                dropped_snapshot = dropped_;
                coalesced_snapshot = coalesced_;
                stale_snapshot = stale_discarded_;
            }
        }

        messages_.push_back(stamped);
    }

    if (should_log) {
        kt::log::warn("win32_input: input queue overflow - dropped " + std::to_string(dropped_snapshot) +
                       " total, coalesced " + std::to_string(coalesced_snapshot) + ", stale-discarded " +
                       std::to_string(stale_snapshot) + " so far" +
                       (pathological
                            ? " (this overflow evicted a critical/never-normally-evicted message - "
                              "queue was saturated with critical messages, a pathological condition)"
                            : ""));
    }
}

std::vector<QueuedInputMessage> InputMessageQueue::drain_impl(std::chrono::steady_clock::time_point now) {
    std::vector<QueuedInputMessage> taken;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        taken.swap(messages_);
    }

    // Discard (never replay) a long-stale backlog - except a critical message (is_critical_message()),
    // which is always replayed regardless of age. Losing a stale mouse position/keydown is harmless
    // (a fresh one follows soon); losing a critical message is not - see the class comment.
    std::vector<QueuedInputMessage> fresh;
    fresh.reserve(taken.size());
    unsigned long long discarded = 0;
    for (const auto& m : taken) {
        if (!is_critical_message(m.msg) && (now - m.timestamp) > kStaleAfter) {
            ++discarded;
            continue;
        }
        fresh.push_back(m);
    }

    if (discarded > 0) {
        std::lock_guard<std::mutex> lock(mutex_);
        stale_discarded_ += discarded;
        input_lost_ = true;  // I-1
    }
    return fresh;
}

unsigned long long InputMessageQueue::dropped_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return dropped_;
}

unsigned long long InputMessageQueue::coalesced_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return coalesced_;
}

unsigned long long InputMessageQueue::stale_discarded_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return stale_discarded_;
}

bool InputMessageQueue::consume_input_lost() {
    std::lock_guard<std::mutex> lock(mutex_);
    const bool lost = input_lost_;
    input_lost_ = false;
    return lost;
}

std::size_t InputMessageQueue::size_for_test() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return messages_.size();
}

unsigned long long InputMessageQueue::overflow_log_events_for_test() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return overflow_log_events_;
}

void drain_input_queue_for_imgui() {
    // I-1 (independent review, Important): if anything was lost (overflow-evicted or
    // stale-discarded) since the last drain, we don't know what specifically - conservatively clear
    // ALL ImGui key/mouse state before replaying survivors, rather than risk a specific lost
    // KEYUP/BUTTONUP/KILLFOCUS leaving something logically stuck. ClearInputKeys()/ClearInputMouse()
    // are called directly (not via io.AddFocusEvent(false)) so this does not also flip
    // io.AppFocusLost - we are not asserting the OS window actually lost focus, only that our own
    // queue dropped something.
    if (g_input_queue.consume_input_lost() && ImGui::GetCurrentContext()) {
        ImGuiIO& io = ImGui::GetIO();
        io.ClearInputKeys();
        io.ClearInputMouse();
    }
    for (const auto& message : g_input_queue.drain()) {
        ImGui_ImplWin32_WndProcHandler(message.hwnd, message.msg, message.wparam, message.lparam);
    }
}

void publish_want_capture_flags(bool want_capture_mouse, bool want_capture_keyboard) {
    g_want_capture_mouse.store(want_capture_mouse, std::memory_order_release);
    g_want_capture_keyboard.store(want_capture_keyboard, std::memory_order_release);
}

}  // namespace kt::render
