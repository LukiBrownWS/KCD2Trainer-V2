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
#pragma once

#include "render/input_toggle.hpp"

#include <windows.h>

namespace kt::render {

bool should_swallow(UINT msg, WPARAM wparam, bool want_capture_mouse, bool want_capture_keyboard,
                     MenuToggle& toggle);

// Subclasses hwnd's WndProc (via SetWindowLongPtrW(GWLP_WNDPROC)), saving the original proc. The
// subclass proc calls toggle.on_key() for every WM_KEYDOWN/WM_KEYUP (reading the repeat bit from
// lParam bit 30) before anything else, then ImGui_ImplWin32_WndProcHandler() so ImGui's own
// WantCapture flags are current for this message, then should_swallow() to decide whether to
// swallow (return without forwarding) or fall through via CallWindowProcW to the saved original.
// Safe to call again for the same hwnd this module already owns (just refreshes the stored `toggle`
// reference); if a different hwnd is currently subclassed, that one is cleanly removed first via
// remove_win32_input(). Returns false (and logs) if the WndProc could not be subclassed.
bool install_win32_input(HWND hwnd, MenuToggle& toggle);

// Restores the original WndProc - but only if the live WndProc is still this module's own subclass
// proc; otherwise refuses and logs (same chain-safety contract as dx12_hook.cpp's remove()), rather
// than blindly overwriting whatever another module installed on top. A safe no-op if nothing is
// currently installed.
void remove_win32_input();

}  // namespace kt::render
