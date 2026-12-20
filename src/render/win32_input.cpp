#include "render/win32_input.hpp"

#include "core/log.hpp"

#include <atomic>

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
    g_input_queue.push(QueuedInputMessage{hwnd, msg, wparam, lparam});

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
    if (is_mouse_message(msg)) return want_capture_mouse;
    if (is_keyboard_message(msg)) {
        if (wparam == static_cast<WPARAM>(kVkInsert) || wparam == static_cast<WPARAM>(kVkEscape)) {
            return false;  // INSERT/ESC are MenuToggle's own, never ImGui-want-capture-gated
        }
        return want_capture_keyboard;
    }
    return false;
}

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

    std::lock_guard<std::mutex> lock(mutex_);

    // Coalesce redundant WM_MOUSEMOVE: if the most recently queued entry is also a WM_MOUSEMOVE for
    // the same window, overwrite it in place instead of appending - mouse-move spam alone must never
    // be able to fill the queue.
    if (stamped.msg == WM_MOUSEMOVE && !messages_.empty()) {
        QueuedInputMessage& back = messages_.back();
        if (back.msg == WM_MOUSEMOVE && back.hwnd == stamped.hwnd) {
            back = stamped;
            ++coalesced_;
            return;
        }
    }

    if (messages_.size() >= kCapacity) {
        // Overflow: evict the OLDEST entry (FIFO) to make room. Never evict a WM_KEYUP/WM_SYSKEYUP
        // while any other entry can be evicted instead - losing one of those would leave ImGui
        // believing that key is still held down forever (no key-up ever arrives to release it),
        // which is strictly worse than losing some other, soon-replaceable event.
        auto victim = messages_.end();
        for (auto it = messages_.begin(); it != messages_.end(); ++it) {
            if (!is_key_up_message(it->msg)) {
                victim = it;
                break;
            }
        }
        bool pathological = false;
        if (victim == messages_.end()) {
            // Every single queued entry is itself a KEYUP/SYSKEYUP - a genuine pathological case
            // (cannot occur with real input: a key actually held down does not re-send KEYUP). There
            // is no eviction left that avoids dropping a key-up; evict the oldest entry anyway -
            // growing unbounded would be strictly worse. Documented and exercised by
            // input_message_queue_pathological_all_keyup_overflow_still_bounds_the_queue.
            victim = messages_.begin();
            pathological = true;
        }
        messages_.erase(victim);
        ++dropped_;
        // Diagnostics: log on overflow, rate-limited so sustained overflow cannot flood trainer.log
        // - the first occurrence, then only every 50th drop after that.
        if (dropped_ == 1 || dropped_ % 50 == 0) {
            kt::log::warn("win32_input: input queue overflow - dropped " + std::to_string(dropped_) +
                           " message(s) so far" +
                           (pathological ? " (including a KEYUP/SYSKEYUP - queue was saturated with "
                                           "key-ups, a pathological condition)"
                                         : ""));
        }
    }

    messages_.push_back(stamped);
}

std::vector<QueuedInputMessage> InputMessageQueue::drain_impl(std::chrono::steady_clock::time_point now) {
    std::vector<QueuedInputMessage> taken;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        taken.swap(messages_);
    }

    // Discard (never replay) a long-stale backlog - except WM_KEYUP/WM_SYSKEYUP, which are always
    // replayed regardless of age. Losing a stale mouse position/keydown is harmless (a fresh one
    // follows soon); losing a key-up is not - it would leave ImGui believing that key is still held
    // down, with no key-up ever arriving to release it.
    std::vector<QueuedInputMessage> fresh;
    fresh.reserve(taken.size());
    unsigned long long discarded = 0;
    for (const auto& m : taken) {
        const bool is_release = is_key_up_message(m.msg);
        if (!is_release && (now - m.timestamp) > kStaleAfter) {
            ++discarded;
            continue;
        }
        fresh.push_back(m);
    }

    if (discarded > 0) {
        std::lock_guard<std::mutex> lock(mutex_);
        stale_discarded_ += discarded;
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

std::size_t InputMessageQueue::size_for_test() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return messages_.size();
}

void drain_input_queue_for_imgui() {
    for (const auto& message : g_input_queue.drain()) {
        ImGui_ImplWin32_WndProcHandler(message.hwnd, message.msg, message.wparam, message.lparam);
    }
}

void publish_want_capture_flags(bool want_capture_mouse, bool want_capture_keyboard) {
    g_want_capture_mouse.store(want_capture_mouse, std::memory_order_release);
    g_want_capture_keyboard.store(want_capture_keyboard, std::memory_order_release);
}

}  // namespace kt::render
