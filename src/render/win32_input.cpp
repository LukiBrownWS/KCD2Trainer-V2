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
    std::lock_guard<std::mutex> lock(mutex_);
    messages_.push_back(message);
}

std::vector<QueuedInputMessage> InputMessageQueue::drain() {
    std::vector<QueuedInputMessage> drained;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        drained.swap(messages_);
    }
    return drained;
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
