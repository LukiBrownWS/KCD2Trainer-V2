#include "render/win32_input.hpp"

#include "core/log.hpp"

#include <imgui.h>
#include <imgui_impl_win32.h>

// imgui_impl_win32.h intentionally comments this declaration out (in a #if 0 block) to avoid
// dragging a <windows.h> dependency into that header; its own doc comment there says to copy this
// forward declaration into the including .cpp - which is already including <windows.h> via
// win32_input.hpp - and call it directly, which is what subclass_wndproc() below does.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace kt::render {

namespace {

// Documented winuser.h virtual-key codes (see the matching note in input_toggle.cpp/test_input_toggle.cpp).
constexpr int kVkInsert = 0x2D;
constexpr int kVkEscape = 0x1B;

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

    // So ImGui's own WantCaptureMouse/WantCaptureKeyboard are current for this message before
    // should_swallow() reads them below.
    ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam);

    if (g_toggle) {
        const ImGuiIO& io = ImGui::GetIO();
        if (should_swallow(msg, wparam, io.WantCaptureMouse, io.WantCaptureKeyboard, *g_toggle)) {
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

}  // namespace kt::render
