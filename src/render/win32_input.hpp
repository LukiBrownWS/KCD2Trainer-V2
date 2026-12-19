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

#include <mutex>
#include <vector>

#include <windows.h>

namespace kt::render {

bool should_swallow(UINT msg, WPARAM wparam, bool want_capture_mouse, bool want_capture_keyboard,
                     MenuToggle& toggle);

// One raw Win32 message, captured on the window thread for later replay on the Present thread.
struct QueuedInputMessage {
    HWND hwnd = nullptr;
    UINT msg = 0;
    WPARAM wparam = 0;
    LPARAM lparam = 0;
};

// Mutex-guarded FIFO of QueuedInputMessage: the window thread only ever push()es, the Present
// thread only ever drain()s (via drain_input_queue_for_imgui() below) - decoupling the two so
// neither ever touches ImGui from the other's thread. Pure bookkeeping: push()/drain() never touch
// ImGui or any D3D12 state, so this class is host-testable without a real window.
class InputMessageQueue {
public:
    void push(const QueuedInputMessage& message);
    // Moves every currently-queued message out (the queue is empty after this call) and returns
    // them in the order they were pushed (FIFO).
    std::vector<QueuedInputMessage> drain();

private:
    std::mutex mutex_;
    std::vector<QueuedInputMessage> messages_;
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
