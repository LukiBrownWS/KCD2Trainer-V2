#include "render/win32_input.hpp"

#include "core/log.hpp"

#include <atomic>
#include <cstdio>
#include <string>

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

// Task 3: window-thread-only diagnostics (see win32_input.hpp's own doc comment on
// MouseCaptureDiagnostics for the single-thread assumption) - module-level, same pattern as
// g_input_queue above.
MouseCaptureDiagnostics g_mouse_diagnostics;

// Fix-loop round 2 (Important finding): what subclass_wndproc() itself last observed MenuToggle's
// open state to be, used ONLY to drive the diagnostics summary-log/reset decision below - a
// separate comparison from the was_open/is_open_now pair process_message_and_detect_transition()
// returns on each call (that pair still drives the foreground-steal switch, completely unchanged).
// Needed because the close transition typically now happens on the focus-trap thread's own
// focus_trap_wndproc() (the normal case once the foreground steal in this file actually works) -
// subclass_wndproc()'s own fresh was_open/is_open_now reads on its NEXT call already both show
// false by then, so there is no edge left in that pair for subclass_wndproc() to detect. Comparing
// against this remembered value instead still reliably catches the edge, on whatever the next mouse
// message happens to be (subclass_wndproc() fires on every mouse message, so this fires promptly).
//
// Plain bool, NOT atomic: read and written exclusively by subclass_wndproc(), on the game window's
// own thread, the same single-thread assumption g_mouse_diagnostics itself already documents above.
// g_mouse_diagnostics must never be read from the focus-trap thread under any circumstance - this
// flag exists specifically so that rule never has to be broken.
bool g_diagnostics_last_seen_menu_open = false;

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

// Independent-review finding 1 (Problem A fix-round 2): reads WM_INPUT's own RAWINPUTHEADER (via
// the real GetRawInputData(RID_HEADER)) to find out whether this specific WM_INPUT message is
// mouse-type (RIM_TYPEMOUSE) - WM_INPUT is not mouse-only, it also carries
// RIM_TYPEKEYBOARD/RIM_TYPEHID. Reading only the header (not the full RAWINPUT payload) does not
// consume or invalidate the message's actual input data, so this is safe to call before the normal
// dispatch below runs. Not host-testable here (needs a real lParam/HRAWINPUT kernel object - same
// pre-existing boundary as install_win32_input/remove_win32_input; see this file's own header
// comment) - is_mouse_type_raw_input_header() below is the host-testable pure-logic half of this
// decision.
bool wm_input_is_mouse_type(LPARAM lparam) {
    RAWINPUTHEADER header{};
    UINT size = sizeof(header);
    const UINT result = GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_HEADER, &header, &size,
                                         sizeof(RAWINPUTHEADER));
    if (result == static_cast<UINT>(-1)) {
        return false;  // couldn't read the header - treat conservatively as not mouse-type
    }
    return is_mouse_type_raw_input_header(header.dwType);
}

// Task 1 (Stage 2A diagnostic/repair round): reads WM_INPUT's own full RAWINPUT payload (via the
// real GetRawInputData(RID_INPUT)) to find out whether this mouse-type sample carries a
// button-release transition. Only ever called by subclass_wndproc() after it already knows (via
// wm_input_is_mouse_type() above) that this specific WM_INPUT is mouse-type - calling this for a
// keyboard/HID WM_INPUT would read the wrong union member. RAWINPUT/RAWINPUTHEADER are small,
// fixed-size structs for mouse and keyboard devices (only RAWHID needs a larger, dynamically-sized
// buffer, which does not apply here since this is only ever called for mouse-type input), so the
// standard stack-buffer pattern below is safe. Not host-testable here (needs a real
// lParam/HRAWINPUT kernel object - same pre-existing boundary as wm_input_is_mouse_type() above) -
// raw_mouse_button_flags_have_button_up() (win32_input.hpp) is the host-testable pure-logic half.
bool wm_input_has_button_up(LPARAM lparam) {
    RAWINPUT raw{};
    UINT size = sizeof(raw);
    const UINT result = GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, &raw, &size,
                                         sizeof(RAWINPUTHEADER));
    if (result == static_cast<UINT>(-1)) {
        return false;  // couldn't read the payload - conservatively treat as not a button-up
    }
    return raw_mouse_button_flags_have_button_up(raw.data.mouse.usButtonFlags);
}

}  // namespace

// Independent-review finding 1 (Problem A fix-round 2): see win32_input.hpp's own doc comment. Not
// in the anonymous namespace - declared in win32_input.hpp so it is directly testable, same
// pattern as should_swallow()/is_queueable_message().
bool is_mouse_type_raw_input_header(DWORD dw_type) { return dw_type == RIM_TYPEMOUSE; }

// Task 1: see win32_input.hpp's own doc comment. Not in the anonymous namespace - declared in
// win32_input.hpp so it is directly testable, same pattern as is_mouse_type_raw_input_header().
bool raw_mouse_button_flags_have_button_up(USHORT button_flags) {
    constexpr USHORT kAnyButtonUp = RI_MOUSE_LEFT_BUTTON_UP | RI_MOUSE_RIGHT_BUTTON_UP |
                                     RI_MOUSE_MIDDLE_BUTTON_UP | RI_MOUSE_BUTTON_4_UP | RI_MOUSE_BUTTON_5_UP;
    return (button_flags & kAnyButtonUp) != 0;
}

// Task 2: see win32_input.hpp's own doc comment. Not in the anonymous namespace - declared in
// win32_input.hpp so it is directly testable, same pattern as should_swallow().
bool is_raw_mouse_capture_active(bool menu_open) { return menu_open; }

// V1 focus-steal port: see win32_input.hpp's own doc comment on this function and on
// IsExclusiveFullscreenFn for the full rationale.
bool should_steal_foreground_on_open(bool fullscreen_exclusive) { return !fullscreen_exclusive; }

// V1 focus-steal port: see win32_input.hpp's own doc comment on this function/ForegroundStealAction.
ForegroundStealAction foreground_action_on_menu_transition(bool was_open, bool is_open_now,
                                                             IsExclusiveFullscreenFn is_exclusive_fullscreen) {
    if (!was_open && is_open_now) {
        // Consulted exactly here - never on the close branch below, never when nothing changed.
        // nullptr (no renderer wired up) is treated as "cannot determine, assume the worst" - see
        // IsExclusiveFullscreenFn's own doc comment in win32_input.hpp: this is the SAME direction
        // as Dx12Renderer::is_exclusive_fullscreen()'s own "nothing bound yet" default (fix-loop
        // round 1 aligned both to default toward caution, not two opposite defaults as an earlier
        // version of this comment claimed).
        const bool fullscreen_exclusive = is_exclusive_fullscreen ? is_exclusive_fullscreen() : true;
        return should_steal_foreground_on_open(fullscreen_exclusive) ? ForegroundStealAction::kSteal
                                                                       : ForegroundStealAction::kSkipExclusiveFullscreen;
    }
    if (was_open && !is_open_now) {
        // V1 does this unconditionally too (SetForegroundWindow(game), no fullscreen check) - giving
        // activation back to the game's own window carries none of the DXGI risk stealing it does.
        return ForegroundStealAction::kReturnToGame;
    }
    return ForegroundStealAction::kNone;
}

// FIX-INPUT-FOCUS: see this function's own doc comment in win32_input.hpp. Re-asserts the open-menu
// steal when the game window regains foreground from outside the trainer while the menu is still
// open. Same exclusive-fullscreen safety gate as the open transition - the DXGI risk of calling
// SetForegroundWindow() is identical whether we are stealing for the first time or re-stealing.
ForegroundStealAction foreground_action_on_game_reactivated(bool menu_open,
                                                             IsExclusiveFullscreenFn is_exclusive_fullscreen) {
    if (!menu_open) return ForegroundStealAction::kNone;
    const bool fullscreen_exclusive = is_exclusive_fullscreen ? is_exclusive_fullscreen() : true;
    return should_steal_foreground_on_open(fullscreen_exclusive) ? ForegroundStealAction::kSteal
                                                                  : ForegroundStealAction::kSkipExclusiveFullscreen;
}

// FIX-INPUT-FOCUS: see this function's own doc comment in win32_input.hpp.
bool activation_message_is_activating(unsigned int msg, WPARAM wparam, LPARAM lparam) {
    (void)lparam;
    if (msg == WM_ACTIVATE) return LOWORD(wparam) != WA_INACTIVE;
    if (msg == WM_ACTIVATEAPP) return wparam == TRUE;
    return false;
}

// V1 focus-steal port, Important review finding (fix-loop round 1): see this function's own doc
// comment in win32_input.hpp.
bool should_suppress_activation_on_click(bool menu_open) { return menu_open; }

// Fix-loop round 2 (Important finding): see this function's own doc comment in win32_input.hpp.
DiagnosticsAction diagnostics_action_for_transition(bool last_seen_menu_open, bool menu_open_now) {
    if (last_seen_menu_open && !menu_open_now) return DiagnosticsAction::kLogSummaryAndReset;
    if (!last_seen_menu_open && menu_open_now) return DiagnosticsAction::kResetForNewSession;
    return DiagnosticsAction::kNone;
}

// See this function's own doc comment in win32_input.hpp: evidence-based removal of
// want_capture_mouse from this decision (real-game trainer.log counters showed 339/134 legacy
// mouse messages received, 0 swallowed, while the camera kept turning with the menu open).
// `want_capture_mouse` is kept as a parameter only for call-site/signature stability across this
// module - should_swallow() still reads and passes it through unchanged - but it is deliberately
// never read here any more.
bool is_legacy_mouse_capture_active(bool menu_open, bool want_capture_mouse) {
    (void)want_capture_mouse;
    return menu_open;
}

// Task (legacy mouse capture fix, real-game diagnostic round): see this function's own doc comment
// in win32_input.hpp. Not in the anonymous namespace - declared in win32_input.hpp so it is
// directly testable, same pattern as is_mouse_type_raw_input_header().
bool is_legacy_mouse_button_up(UINT msg) {
    switch (msg) {
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
            return true;
        default:
            return false;
    }
}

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
// V1 focus-steal port: set by install_win32_input(), consulted by foreground_action_on_menu_
// transition() (via subclass_wndproc() below) on the open-menu transition only. nullptr means no
// renderer wired one up - see IsExclusiveFullscreenFn's own doc comment in win32_input.hpp.
IsExclusiveFullscreenFn g_is_exclusive_fullscreen = nullptr;

// ---- V1 focus-steal port: the focus-trap window and its dedicated worker thread ----------------
//
// See win32_input.hpp's own header comment for the full V1 citation and rationale. Short version:
// V1 (KCD2Trainer-SP/src/trainer/overlay/overlay.cpp, thread_main(), lines ~255-265) stops the
// camera from turning while its menu is open by calling SetForegroundWindow() on its OWN overlay
// window when the menu opens, and SetForegroundWindow(game) when it closes - OS window activation,
// not any specific input message, is what gates whether the game keeps receiving mouse/keyboard
// input. V2 has no separate overlay window to use as that activation target (ImGui draws straight
// into the game's own backbuffer, on the game's own HWND) - this window exists for exactly one
// purpose: to be something other than the game's own window that SetForegroundWindow() can activate
// while the trainer's menu is open.
//
// It is never shown (ShowWindow() is never called on it) and draws nothing - ImGui's own rendering
// is completely unaffected by this window's existence; it is purely an OS-level activation target.
// A window does not need to be visible to become the foreground/active window - WS_POPUP with no
// WS_VISIBLE style is sufficient for SetForegroundWindow() to succeed against it (confirmed by
// reading Microsoft's own SetForegroundWindow()/SetActiveWindow() documentation, which conditions
// success on the calling thread's permission to set the foreground window - itself governed by the
// usual foreground-lock rules, unaffected by this one - and not on target-window visibility). If a
// real-game test ever shows otherwise, the minimal fix is to add SW_SHOWNOACTIVATE here (still with
// zero size and no visible content) - deliberately not done preemptively, to keep this window as
// inert as possible until there is real-game evidence it is needed.
//
// No WS_EX_TOPMOST and no transparency styling: this window is never meant to be seen, so none of
// V1's own window styling (which exists for V1's visible, click-through overlay) applies here.
//
// Fix-loop round 1 (independent review, Critical): the window MUST have its own thread pumping a
// real GetMessageW/DispatchMessageW loop. Once SetForegroundWindow() moves OS activation to this
// window, Windows routes all subsequent keyboard input (including INSERT/ESC) to IT, not to the
// game's window - subclass_wndproc() below simply stops being invoked for keyboard messages at
// all. Before this fix this window had no thread of its own at all (it was created on whichever
// thread called install_win32_input(), the Present thread, which never pumps messages), so every
// keystroke after a successful steal silently vanished: nothing was ever reading this window's
// message queue, and the menu could never be closed again except by clicking or Alt-Tabbing. V1
// never hit this because the window it steals foreground onto (its own overlay hwnd) is the SAME
// window its own dedicated thread (thread_main()) already pumps with PeekMessageW/DispatchMessageW
// every iteration - V2's trap window had no equivalent loop until this fix.
std::atomic<HWND> g_focus_trap_hwnd{nullptr};
// Fix-loop round 2 (Critical finding, empirically reproduced by the independent reviewer against
// this project's own `-static -static-libgcc -static-libstdc++` link flags): round 1 stored this
// worker thread in a module-level `std::thread` object. That object stays joinable for the entire
// session - it is only ever `.join()`ed/`.detach()`ed inside destroy_focus_trap_window(), which may
// not even run before process exit (src/dll/entry.cpp's DLL_PROCESS_DETACH deliberately skips all
// teardown when `lpReserved != nullptr`, i.e. the process is actually terminating - existing,
// intentional behavior, not something this port may change). `std::thread`'s destructor calls
// std::terminate() on a still-joinable thread, so a static `std::thread` global guarantees
// std::terminate() at every single process exit while this DLL is loaded - reproduced standalone by
// the reviewer: a DLL with a joinable global std::thread followed by ExitProcess(0) terminates
// instead of exiting cleanly.
//
// Fix: a raw Win32 HANDLE from CreateThread() instead. A HANDLE is just an integer-like value with
// no destructor - at process termination (the lpReserved != nullptr path above) it is simply never
// closed, and the OS reclaims it along with everything else; no crash, no leak that matters at
// process-exit. This also removes round 1's portability hedge around std::thread::native_handle():
// a HANDLE returned by CreateThread() is always a genuine waitable Win32 object, so destroy_focus_
// trap_window() can WaitForSingleObject() on it directly (see that function below) instead of
// polling an exited-flag.
HANDLE g_focus_trap_thread_handle = nullptr;
// Win32 thread id, captured directly from CreateThread()'s own out-parameter - needed by destroy_
// focus_trap_window() to PostThreadMessageW(WM_QUIT) the thread's own message loop. Plain (not
// atomic): only ever touched from the ensure_focus_trap_window()/destroy_focus_trap_window() call
// path, which - like g_hwnd/g_toggle above - is only ever driven by install_win32_input()/
// remove_win32_input()'s own single-controlling-thread assumption (this file's own header comment).
DWORD g_focus_trap_thread_id = 0;
std::atomic<bool> g_focus_trap_stop_requested{false};
// Signaled by the worker thread once CreateWindowExW() has returned (success OR failure) - lets
// ensure_focus_trap_window() wait, bounded, until the window actually exists (or definitely
// doesn't) before returning, so install_win32_input() never races the window's own creation. A
// Win32 event rather than a condition_variable/mutex pair because the worker thread's own
// subsequent GetMessageW loop must not block on anything this module owns.
HANDLE g_focus_trap_ready_event = nullptr;
// Only ever touched from the worker thread (first the one that created it, then a later one if
// the window was destroyed and recreated) - safe without synchronization for that reason, same as
// MouseCaptureDiagnostics' own single-thread assumption (win32_input.hpp).
bool g_focus_trap_class_registered = false;
const wchar_t kFocusTrapClassName[] = L"KCD2TrainerV2FocusTrap";

LRESULT CALLBACK focus_trap_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
LRESULT CALLBACK subclass_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
void remove_win32_input_impl();

// Shared by subclass_wndproc() (game window) and focus_trap_wndproc() (focus-trap window) for the
// part of handling a message that is identical regardless of which window currently has OS
// foreground: run it through MenuToggle::on_key() (keyboard messages only) and queue it for the
// Present thread to replay through ImGui (is_queueable_message()-gated, exactly as before this
// refactor). Returns the was-open/is-open-now pair so each caller can decide what, if anything, to
// do about a transition - that decision differs only in which hwnd is the "give it back to" target,
// and is already centralized in foreground_action_on_menu_transition()/execute_foreground_action()
// below, so it is not duplicated here either.
//
// Fix-loop round 1 (Critical fix): mutual-exclusion reasoning. Windows guarantees exactly one
// foreground window process-wide at any instant, and only the foreground window's thread normally
// receives real keyboard input through the system's input queue - so at most one of {subclass_
// wndproc on the game window, focus_trap_wndproc on the focus-trap window} is ever actually invoked
// by Windows with a real WM_KEYDOWN/UP/SYSKEYDOWN/UP at a given moment: whichever window currently
// holds activation. This function is therefore safe to share between the two call sites without any
// additional synchronization between them - it remains exactly as thread-safe as either call site
// already was alone (each window's own message loop already serializes calls to its own WndProc on
// its own thread; g_toggle/g_input_queue are the same module-level state either already touched
// unsynchronized except via MenuToggle's/InputMessageQueue's own internal locking, both of which are
// designed to tolerate being called from either producer thread, just never both at the literal
// same instant - which, per the activation guarantee above, cannot happen here).
struct MenuTransition {
    bool was_open;
    bool is_open_now;
};

MenuTransition process_message_and_detect_transition(HWND source_hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    const bool was_open = g_toggle && g_toggle->is_open();

    // Every WM_KEYDOWN/WM_KEYUP reaches MenuToggle's own on_key path first, before anything else -
    // so INSERT/ESC are never affected by should_swallow()'s gating. Bit 30 of lParam is the
    // "previous key state" bit: 1 means this is an auto-repeat, which MenuToggle treats as a no-op.
    if ((msg == WM_KEYDOWN || msg == WM_KEYUP) && g_toggle) {
        const bool down = (msg == WM_KEYDOWN);
        const bool repeat = down && ((lparam & (1 << 30)) != 0);
        g_toggle->on_key(static_cast<int>(wparam), down, repeat);
    }

    // Finding C2: never call ImGui_ImplWin32_WndProcHandler() (or any other ImGui function) from
    // this thread - this is a window thread, which for an engine that presents from a dedicated
    // render thread (e.g. CryEngine/KCD2) is a different, unsynchronized thread from the one that
    // calls ImGui::NewFrame()/Render(). Queue the raw message instead; the Present thread replays it
    // through ImGui_ImplWin32_WndProcHandler() via drain_input_queue_for_imgui(), immediately before
    // its own NewFrame() call.
    //
    // I-3 (independent review, Important): only queue what is_queueable_message() says this ImGui
    // backend actually processes - a real window receives many more messages per frame
    // (WM_NCHITTEST/WM_SETCURSOR typically precede every WM_MOUSEMOVE, plus WM_TIMER, WM_INPUT,
    // WM_PAINT, ...) that do nothing once replayed through ImGui_ImplWin32_WndProcHandler(), and
    // queueing them anyway both wasted capacity and meant WM_MOUSEMOVE was rarely actually at the
    // back of the queue for Fix 1's coalescing to find.
    if (is_queueable_message(msg)) {
        g_input_queue.push(QueuedInputMessage{source_hwnd, msg, wparam, lparam});
    }

    const bool is_open_now = g_toggle && g_toggle->is_open();
    return MenuTransition{was_open, is_open_now};
}

// Executes (for real) whatever foreground_action_on_menu_transition() decided - the actual
// ClipCursor()/SetForegroundWindow() calls, shared by both subclass_wndproc() and
// focus_trap_wndproc() so the two call sites never duplicate this logic. `return_to_hwnd` is only
// consulted for kReturnToGame - the window to give activation back to (always the game's own hwnd,
// regardless of which window's WndProc is executing this).
//
// Fix-loop round 1 (Minor finding - logging overclaimed success): captures SetForegroundWindow()'s
// own BOOL return and compares GetForegroundWindow() against the intended target afterward, so the
// resulting trainer.log line is evidence the steal/return actually landed, not an assumption that it
// did just because the call was made.
// FIX-INPUT-FOCUS: `reasserting` is false for the one-time open-menu steal and true when this is a
// re-assert triggered by the game regaining foreground from outside while the menu is still open
// (foreground_action_on_game_reactivated()). It changes ONLY the kSteal log wording, so a
// trainer.log reader can tell an honest "menu opened" steal apart from a re-assert instead of seeing
// a misleading repeated "menu opened" line on every Alt+Tab back into the game.
void execute_foreground_action(ForegroundStealAction action, HWND return_to_hwnd,
                                bool reasserting = false) {
    switch (action) {
        case ForegroundStealAction::kSteal: {
            ClipCursor(nullptr);  // release any cursor clip the game itself set - matches V1 exactly
            const HWND trap = g_focus_trap_hwnd.load(std::memory_order_acquire);
            if (!trap) {
                // ensure_focus_trap_window() already logged why it failed (install_win32_input()
                // time) - this is not a second failure, just the consequence of it at the moment
                // that matters. The pre-existing message-level swallowing is unaffected.
                kt::log::warn(std::string("win32_input: ") +
                              (reasserting ? "game regained foreground while the menu is open"
                                           : "menu opened") +
                              " but no focus-trap window exists - cannot steal foreground "
                              "activation; falling back to message-level swallowing only");
                break;
            }
            const BOOL ok = SetForegroundWindow(trap);
            const HWND landed = GetForegroundWindow();
            kt::log::info(std::string("win32_input: ") +
                          (reasserting
                               ? "game regained foreground while the menu is open - re-asserting the "
                                 "steal from the game window (ClipCursor released); "
                               : "menu opened - attempted to steal foreground activation from the "
                                 "game window (ClipCursor released); ") +
                          "SetForegroundWindow " +
                          (ok ? "reported success" : "reported FAILURE") + ", foreground is now " +
                          (landed == trap ? "the focus-trap window as expected"
                                           : "NOT the focus-trap window - the steal may not have "
                                             "taken effect"));
            break;
        }
        case ForegroundStealAction::kReturnToGame: {
            const BOOL ok = SetForegroundWindow(return_to_hwnd);
            const HWND landed = GetForegroundWindow();
            // Final-audit fix (Minor, non-invasive diagnostic only - no behavior change): log the
            // actual landed HWND, not just a yes/no match, whenever it does not match. NULL here
            // supports the cross-thread activation-timing race hypothesis (see KNOWN_ISSUES.md) -
            // no window is foreground yet mid-transition. Any OTHER non-null, non-game HWND would
            // instead point at a real problem worth investigating, not just a read-timing artifact.
            char landed_hex[2 + sizeof(void*) * 2 + 1];
            std::snprintf(landed_hex, sizeof(landed_hex), "%p", static_cast<void*>(landed));
            // Spelled out explicitly rather than left as all-zero hex, so a future reader of
            // trainer.log doesn't have to know that "landed=0000000000000000" means NULL.
            const std::string landed_display = landed ? landed_hex : "NULL";
            kt::log::info(std::string("win32_input: menu closed - attempted to return foreground "
                                       "activation to the game window; SetForegroundWindow ") +
                          (ok ? "reported success" : "reported FAILURE") + ", foreground is now " +
                          (landed == return_to_hwnd
                               ? "the game window as expected"
                               : std::string("NOT the game window (landed=") + landed_display +
                                     ") - the return may not have taken effect"));
            break;
        }
        case ForegroundStealAction::kSkipExclusiveFullscreen:
            // V2-specific risk V1 never had - see win32_input.hpp's own header comment and
            // Dx12Renderer::is_exclusive_fullscreen()'s doc comment in dx12_renderer.hpp.
            kt::log::warn("win32_input: menu opened while the game appears to be in exclusive "
                           "fullscreen (or that could not be determined) - skipping the foreground "
                           "steal to avoid forcing a DXGI fullscreen-exclusive mode change; falling "
                           "back to message-level swallowing only");
            break;
        case ForegroundStealAction::kNone:
            break;
    }
}

// Trivial for everything except keyboard: this window's only job is to be a SetForegroundWindow()
// destination and to keep pumping its own message loop (focus_trap_thread_proc() below) so that
// loop, not Windows' default handling, is what receives the keyboard input Windows routes here once
// this window has activation.
//
// Fix-loop round 1 (Critical fix): WM_KEYDOWN/UP/SYSKEYDOWN/UP are routed through the exact same
// process_message_and_detect_transition() helper subclass_wndproc() uses - this window only ever
// has real OS foreground after a successful steal (see process_message_and_detect_transition()'s
// own mutual-exclusion comment), so in the overwhelmingly normal case the only transition it will
// ever observe is the CLOSE transition (INSERT/ESC pressed while the menu is open); the open branch
// of foreground_action_on_menu_transition() is still consulted via the same shared decision
// function for one source of truth, in the extremely unlikely event this window somehow already had
// activation when the menu opened.
LRESULT CALLBACK focus_trap_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        // WM_KEYDOWN/UP/SYSKEYDOWN/UP: the four message types the independent review's Critical
        // finding named explicitly. WM_CHAR is additionally included here, beyond what the review
        // literally listed: once this window holds keyboard focus, Windows routes WM_CHAR (not just
        // WM_KEYDOWN/UP) here too, and dear imgui's Win32 backend needs WM_CHAR for actual text
        // entry into its own input fields (WM_KEYDOWN alone only drives virtual-key-based
        // navigation, not character input) - without this, the Critical fix below would have fixed
        // INSERT/ESC while silently introducing a NEW regression (no typing into the trainer's own
        // menu text fields while it is open). is_queueable_message() already covers WM_CHAR (it is
        // one of the "keyboard messages" is_keyboard_message() lists), so process_message_and_
        // detect_transition() queues it for ImGui replay correctly without any special-casing here;
        // it is never WM_KEYDOWN/WM_KEYUP, so it can never itself trigger on_key()/a transition.
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
        case WM_CHAR: {
            const MenuTransition t = process_message_and_detect_transition(hwnd, msg, wparam, lparam);
            execute_foreground_action(
                foreground_action_on_menu_transition(t.was_open, t.is_open_now, g_is_exclusive_fullscreen),
                g_hwnd);
            return 0;  // this window owns all keyboard handling - nothing else to forward to
        }
        default:
            return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

// Runs for the lifetime of the focus-trap window: creates it (CreateWindowExW must run on the
// thread that will pump its message loop - the thread calling ensure_focus_trap_window() is the
// Present thread, which never pumps messages, hence this dedicated thread), signals
// g_focus_trap_ready_event once creation has been attempted (success or failure - the waiter
// decides what to do with either), then pumps GetMessageW/TranslateMessage/DispatchMessageW until
// told to stop (destroy_focus_trap_window() posts WM_QUIT to this thread), and finally destroys the
// window itself, on this same thread (DestroyWindow() must be called from the thread that owns the
// window - fix-loop round 1, Minor finding: this is also what fixes "destroyed from the wrong
// thread", since before this fix remove_win32_input_impl() called DestroyWindow() directly from
// whatever thread called it).
//
// Fix-loop round 2 (Critical finding): started via CreateThread() now, not std::thread - see
// g_focus_trap_thread_handle's own comment above. `LPTHREAD_START_ROUTINE`-compatible signature
// (DWORD WINAPI, one void* parameter, unused here) is CreateThread()'s own requirement.
DWORD WINAPI focus_trap_thread_proc(LPVOID) {
    if (!g_focus_trap_class_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &focus_trap_wndproc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kFocusTrapClassName;
        if (RegisterClassExW(&wc)) {
            g_focus_trap_class_registered = true;
        } else {
            kt::log::error("win32_input: RegisterClassExW failed for the focus-trap window - the "
                           "V1 foreground-steal port will not be able to steal OS activation away "
                           "from the game window; falling back to message-level swallowing only");
            if (g_focus_trap_ready_event) SetEvent(g_focus_trap_ready_event);
            return 0;
        }
    }

    // WS_POPUP, 0x0 at (0,0), no parent/owner, never shown - see this section's own header comment
    // above (near g_focus_trap_hwnd) for why visibility is not required for this window to work.
    const HWND hwnd = CreateWindowExW(0, kFocusTrapClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr,
                                       nullptr, GetModuleHandleW(nullptr), nullptr);
    g_focus_trap_hwnd.store(hwnd, std::memory_order_release);
    if (g_focus_trap_ready_event) SetEvent(g_focus_trap_ready_event);
    if (!hwnd) {
        kt::log::error("win32_input: CreateWindowExW failed for the focus-trap window - the V1 "
                       "foreground-steal port will not be able to steal OS activation away from the "
                       "game window; falling back to message-level swallowing only");
        return 0;
    }

    MSG msg;
    BOOL result;
    while (!g_focus_trap_stop_requested.load(std::memory_order_acquire) &&
           (result = GetMessageW(&msg, nullptr, 0, 0)) != 0) {
        if (result == -1) break;  // GetMessageW error - stop rather than spin
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    const HWND to_destroy = g_focus_trap_hwnd.exchange(nullptr, std::memory_order_acq_rel);
    if (to_destroy) DestroyWindow(to_destroy);
    return 0;  // the thread itself now exits - destroy_focus_trap_window() WaitForSingleObject()s
               // the real Win32 HANDLE this returns into, no exited-flag polling needed any more.
}

// Idempotent: a no-op (returns true) if the focus-trap window's worker thread is already running -
// matches install_win32_input()'s own idempotent-reinstall contract. Not host-testable (real
// thread/RegisterClassExW/CreateWindowExW calls) - same pre-existing boundary as install_win32_
// input/remove_win32_input themselves (see this file's own header comment in win32_input.hpp).
bool ensure_focus_trap_window() {
    if (g_focus_trap_thread_handle) return g_focus_trap_hwnd.load(std::memory_order_acquire) != nullptr;

    g_focus_trap_stop_requested.store(false, std::memory_order_release);
    if (!g_focus_trap_ready_event) {
        g_focus_trap_ready_event = CreateEventW(nullptr, /*manual_reset=*/TRUE, FALSE, nullptr);
    } else {
        ResetEvent(g_focus_trap_ready_event);
    }

    DWORD thread_id = 0;
    g_focus_trap_thread_handle = CreateThread(nullptr, 0, &focus_trap_thread_proc, nullptr, 0, &thread_id);
    if (!g_focus_trap_thread_handle) {
        kt::log::error("win32_input: CreateThread failed for the focus-trap worker thread - the V1 "
                       "foreground-steal port will not be able to steal OS activation away from the "
                       "game window; falling back to message-level swallowing only");
        return false;
    }
    g_focus_trap_thread_id = thread_id;

    // Bounded wait (same 2000ms convention as dx12_renderer.cpp's wait_for_gpu_idle()/wait_for_
    // quiescence()) for the worker thread to have at least attempted creation before returning - so
    // a caller never races ahead and tries to SetForegroundWindow() a window that does not exist
    // yet (or never will).
    if (g_focus_trap_ready_event) {
        WaitForSingleObject(g_focus_trap_ready_event, 2000);
    }
    return g_focus_trap_hwnd.load(std::memory_order_acquire) != nullptr;
}

// Counterpart to ensure_focus_trap_window() - stops the worker thread (which destroys the window
// itself, on its own thread - see focus_trap_thread_proc()) so repeated install/remove cycles (e.g.
// a device-loss reinit onto a new hwnd) never leak it.
//
// Fix-loop round 2 (Critical finding): WaitForSingleObject()s g_focus_trap_thread_handle directly,
// bounded (same 2000ms convention as elsewhere in this codebase), rather than round 1's poll loop
// against an exited-flag - a HANDLE from CreateThread() is always a genuine waitable Win32 object,
// so the poll loop (and the portability concern it existed to work around) is no longer needed.
// CloseHandle() is called unconditionally afterward regardless of whether the wait timed out:
// closing a thread handle never terminates the thread itself, it only releases this module's own
// reference to it - if the thread really is stuck, this still does not block shutdown, it just
// stops waiting and logs that fact.
void destroy_focus_trap_window() {
    if (!g_focus_trap_thread_handle) return;

    g_focus_trap_stop_requested.store(true, std::memory_order_release);
    // PostThreadMessageW is safe here even though it targets a queue this module did not itself
    // create: CreateWindowExW (already called by the time this can run - see ensure_focus_trap_
    // window()'s own bounded wait on g_focus_trap_ready_event) implicitly creates the calling
    // thread's message queue, so the queue this targets is guaranteed to already exist.
    if (g_focus_trap_thread_id) PostThreadMessageW(g_focus_trap_thread_id, WM_QUIT, 0, 0);

    if (WaitForSingleObject(g_focus_trap_thread_handle, 2000) != WAIT_OBJECT_0) {
        kt::log::warn("win32_input: focus-trap worker thread did not exit within 2s of being asked "
                       "to stop - abandoning the handle rather than blocking shutdown");
    }
    CloseHandle(g_focus_trap_thread_handle);
    g_focus_trap_thread_handle = nullptr;
    g_focus_trap_thread_id = 0;
}

LRESULT CALLBACK subclass_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    // V1 focus-steal port, Important review finding (fix-loop round 1): mouse messages go to
    // whatever window is physically under the cursor regardless of which window currently has OS
    // foreground - the focus-trap window is 0x0 and never shown, so every click the user makes on
    // the trainer's own ImGui menu (drawn into the game's own backbuffer) still lands on the GAME's
    // window from the OS's point of view. Clicking an inactive top-level window sends it
    // WM_MOUSEACTIVATE first; the game's own default handling of that message (almost certainly
    // MA_ACTIVATE, since nothing in KCD2 knows about this trainer's own foreground-steal mechanism)
    // would silently hand OS foreground activation straight back to the game on the very first
    // click, defeating the whole mechanism above. Handled here, before should_swallow() (which has
    // no concept for this message type) and before anything else below: while the menu is open,
    // answer MA_NOACTIVATE directly without forwarding to the game's original WndProc - this still
    // lets the click itself reach the window (so menu clicks keep working), it only suppresses the
    // activation side effect. See should_suppress_activation_on_click()'s own doc comment in
    // win32_input.hpp for the pure, host-tested half of this decision.
    if (msg == WM_MOUSEACTIVATE) {
        const bool menu_open = g_toggle && g_toggle->is_open();
        if (should_suppress_activation_on_click(menu_open)) {
            return MA_NOACTIVATE;
        }
        return CallWindowProcW(g_original_wndproc, hwnd, msg, wparam, lparam);
    }

    // FIX-INPUT-FOCUS: the game window regaining OS foreground from outside the trainer (Alt+Tab
    // back into the game, a taskbar click) arrives here as WM_ACTIVATE/WM_ACTIVATEAPP - NOT
    // WM_MOUSEACTIVATE, so the click-suppression above does not cover it. Left unhandled, that
    // external re-activation silently broke the open-menu focus-trap invariant and the camera began
    // turning again under the visibly-open menu (KNOWN_ISSUES.md, "Alt+Tab z otwartym menu"). Let
    // the game process the activation first (it still needs its own WM_ACTIVATE handling), then, if
    // the menu is still open and this message is an activation GAIN, re-assert the exact same
    // foreground steal the open transition uses - gated by the same exclusive-fullscreen safety.
    // The re-steal hands activation back to the trap window, which then makes the game window go
    // inactive (WM_ACTIVATE/WA_INACTIVE) - never an activation gain, so this never loops.
    if (msg == WM_ACTIVATE || msg == WM_ACTIVATEAPP) {
        const LRESULT forwarded = CallWindowProcW(g_original_wndproc, hwnd, msg, wparam, lparam);
        const bool menu_open = g_toggle && g_toggle->is_open();
        if (menu_open && activation_message_is_activating(msg, wparam, lparam)) {
            execute_foreground_action(
                foreground_action_on_game_reactivated(menu_open, g_is_exclusive_fullscreen), hwnd,
                /*reasserting=*/true);
        }
        return forwarded;
    }

    // Task 3: snapshot menu-open state before on_key() (below) can change it, so the open/close
    // transition can be detected after this message has been fully processed. Fix-loop round 1:
    // the on_key()-and-enqueue work itself is now shared with focus_trap_wndproc() via
    // process_message_and_detect_transition() above, rather than duplicated inline here.
    const MenuTransition transition = process_message_and_detect_transition(hwnd, msg, wparam, lparam);
    const bool was_open = transition.was_open;

    LRESULT final_result = 0;
    bool swallowed = false;

    if (g_toggle) {
        const bool want_mouse = g_want_capture_mouse.load(std::memory_order_acquire);
        const bool want_keyboard = g_want_capture_keyboard.load(std::memory_order_acquire);
        // Independent-review finding 1 (Problem A fix-round 2): resolve WM_INPUT's own raw-input
        // device type here, on the window thread, which alone has the real lParam/HRAWINPUT this
        // needs - should_swallow() stays pure logic over the resolved bool.
        const bool wm_input_is_mouse =
            (msg == WM_INPUT) && wm_input_is_mouse_type(lparam);
        // Task 1: only probe button-up flags when we already know this WM_INPUT is mouse-type - no
        // need to read the raw payload at all for non-mouse-type or non-WM_INPUT messages.
        const bool wm_input_button_up = wm_input_is_mouse && wm_input_has_button_up(lparam);
        swallowed = should_swallow(msg, wparam, want_mouse, want_keyboard, *g_toggle, wm_input_is_mouse,
                                    wm_input_button_up);

        // Task 3: record what this message was and what was decided, for the end-of-session
        // trainer.log summary below. Mirrors should_swallow()'s own message classification exactly
        // (raw mouse-type WM_INPUT vs. legacy mouse messages) so the counts reflect real decisions,
        // not just messages seen. WM_INPUT's own numeric value never matches is_mouse_message()'s
        // switch (WM_MOUSEMOVE and friends), so these two branches can never double-count the same
        // message.
        if (wm_input_is_mouse) {
            g_mouse_diagnostics.record_raw_mouse(swallowed, wm_input_button_up);
        } else if (is_mouse_message(msg)) {
            g_mouse_diagnostics.record_legacy_mouse(swallowed);
        }

        if (swallowed) {
            // Independent-review finding 2 (Problem A fix-round 2): per Microsoft's own WM_INPUT
            // documentation, an application that receives WM_INPUT must call DefWindowProc so the
            // system can perform its own internal cleanup - this runs at mouse-polling rate
            // (potentially 1000Hz+) for as long as the menu stays open, so skipping it here would
            // leak that cleanup for the whole time the menu is open. DefWindowProcW is the
            // system's own handler, not a forward to the game's saved original WndProc - the game
            // itself still never sees this message. Every other swallowed message type keeps
            // returning bare 0, as before; this is a WM_INPUT-specific exception.
            final_result = (msg == WM_INPUT) ? DefWindowProcW(hwnd, msg, wparam, lparam) : 0;
        }
    }

    if (!swallowed) {
        final_result = CallWindowProcW(g_original_wndproc, hwnd, msg, wparam, lparam);
    }

    // Task 3 / V1 focus-steal port: detect the menu open/close transition caused by this message
    // (on_key(), above, is the only thing that can change MenuToggle's state) and act on it after
    // full processing. The foreground-steal logic below uses this was_open/is_open_now pair (computed
    // once, by process_message_and_detect_transition() above). Fix-loop round 2: the diagnostics
    // transition below this does NOT reuse this same pair any more - see its own comment a few lines
    // down for why (the close transition can now happen on the trap thread instead of this one).
    const bool is_open_now = transition.is_open_now;

    // V1 focus-steal port: see win32_input.hpp's own header comment for the full V1 citation. This
    // is the actual mechanism port - ClipCursor(nullptr) + SetForegroundWindow() on open, mirroring
    // KCD2Trainer-SP/src/trainer/overlay/overlay.cpp's thread_main() exactly (modulo V1's own
    // set_pass_through(), which has no V2 equivalent - V2's click-through is this file's pre-
    // existing should_swallow() message-level gating, left completely unchanged, as defense in
    // depth). foreground_action_on_menu_transition() is the pure, host-tested decision; execute_
    // foreground_action() (shared with focus_trap_wndproc(), above) makes the actual, not
    // host-testable, Win32 calls (same pre-existing boundary as install_win32_input() itself).
    execute_foreground_action(foreground_action_on_menu_transition(was_open, is_open_now, g_is_exclusive_fullscreen),
                               hwnd);

    // Fix-loop round 2 (Important finding): deliberately NOT was_open/is_open_now here any more -
    // see g_diagnostics_last_seen_menu_open's own comment above and diagnostics_action_for_
    // transition()'s doc comment in win32_input.hpp for why. g_mouse_diagnostics and this comparison
    // both stay exclusively game-thread-only (subclass_wndproc() never reads either from the
    // focus-trap thread).
    switch (diagnostics_action_for_transition(g_diagnostics_last_seen_menu_open, is_open_now)) {
        case DiagnosticsAction::kLogSummaryAndReset:
            // Menu session ended (as last observed by this function): log one self-explanatory
            // summary line, then reset for the next session.
            kt::log::info(
                "win32_input: menu session ended - raw mouse: " +
                std::to_string(g_mouse_diagnostics.raw_mouse_received()) + " received, " +
                std::to_string(g_mouse_diagnostics.raw_mouse_swallowed()) + " swallowed, " +
                std::to_string(g_mouse_diagnostics.raw_mouse_button_up_passthrough()) +
                " button-up-passthrough; legacy mouse: " +
                std::to_string(g_mouse_diagnostics.legacy_mouse_received()) + " received, " +
                std::to_string(g_mouse_diagnostics.legacy_mouse_swallowed()) + " swallowed");
            g_mouse_diagnostics.reset();
            break;
        case DiagnosticsAction::kResetForNewSession:
            // Menu session started (as last observed by this function): start a clean count - no
            // log yet, nothing to report.
            g_mouse_diagnostics.reset();
            break;
        case DiagnosticsAction::kNone:
            break;
    }
    g_diagnostics_last_seen_menu_open = is_open_now;

    return final_result;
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

    // Fix-loop round 2 (Minor finding): stop/destroy the focus-trap worker thread BEFORE nulling
    // out g_toggle/g_hwnd/g_is_exclusive_fullscreen below, not after. destroy_focus_trap_window()
    // posts WM_QUIT and waits (bounded) for the worker thread to actually exit - while it is still
    // winding down it can still run focus_trap_wndproc()/process_message_and_detect_transition(),
    // which reads g_toggle. Nulling g_toggle first opened a narrow TOCTOU window where the trap
    // thread could observe g_toggle as null between its own check and use while still live during
    // teardown; destroying it first means it has already stopped reading module state by the time
    // any of these are cleared.
    destroy_focus_trap_window();  // V1 focus-steal port: counterpart to ensure_focus_trap_window()

    g_hwnd = nullptr;
    g_original_wndproc = nullptr;
    g_toggle = nullptr;
    g_is_exclusive_fullscreen = nullptr;
}

}  // namespace

bool should_swallow(UINT msg, WPARAM wparam, bool want_capture_mouse, bool want_capture_keyboard,
                     MenuToggle& toggle, bool wm_input_is_mouse_type, bool wm_input_has_button_up) {
    const bool menu_open = toggle.is_open();
    if (!menu_open) return false;  // menu closed: always click-through
    if (msg == WM_INPUT) {
        // Independent-review finding 3 (Problem A fix-round 2, design-level): WM_INPUT carries
        // *relative* motion with no absolute screen position attached - want_capture_mouse is
        // ImGui's own *hover* flag (true only while the OS cursor position happens to be over an
        // ImGui window). A raw-input-driven mouselook game typically re-centers/clips the OS
        // cursor every frame regardless of anything this renderer does, so ImGui's own idea of
        // cursor position (still derived from legacy WM_MOUSEMOVE, which keeps being generated
        // and processed normally) could get pinned somewhere that may never register as "over the
        // menu" from ImGui's perspective - want_capture_mouse could simply never become true while
        // the menu is open, letting raw camera-look deltas keep flowing through untouched even
        // with finding 1's fix in place. So mouse-type WM_INPUT is swallowed whenever the menu is
        // simply OPEN (is_raw_mouse_capture_active(), Task 2 - the explicit, named version of this
        // same decision), full stop - deliberately NOT hover-gated.
        //
        // Legacy-mouse-capture-fix round (real-game diagnostic evidence): the legacy
        // WM_MOUSEMOVE/button/wheel messages below used to keep a separate, hover-based
        // want_capture_mouse gate on the reasoning that they carry absolute position, so "menu open
        // but cursor off any widget -> still reaches the game" stays valuable for them. Real-game
        // trainer.log counters proved that gate never actually opened in practice (want_capture_mouse
        // never became true in two real play sessions, 339/134 legacy messages received, 0
        // swallowed, while the camera kept turning) - so is_legacy_mouse_capture_active() now matches
        // this function's own menu-open-alone rule exactly; see that function's own doc comment in
        // win32_input.hpp for the full evidence and the accepted trade-off (clicking through a
        // partially-covering menu no longer works while the menu is open).
        //
        // Independent-review finding 1: WM_INPUT is not mouse-only - it also carries
        // RIM_TYPEKEYBOARD/RIM_TYPEHID. wm_input_is_mouse_type is resolved by the caller
        // (subclass_wndproc(), which alone has the real lParam/HRAWINPUT needed to call
        // GetRawInputData(RID_HEADER) - see that call site) and is only ever true for
        // RIM_TYPEMOUSE; non-mouse-type raw input (e.g. a keyboard key-up delivered via raw input)
        // is never swallowed here, so it can never be left logically stuck down in the game.
        //
        // Task 1 (stuck mouse button while menu open, raw input): the finding above swallows EVERY
        // mouse-type WM_INPUT while the menu is open, with no exception - if KCD2 reads mouse
        // buttons via raw input (not just motion), holding a button, opening the menu, and
        // releasing it while the menu stays open would leave that button logically stuck down in
        // the game until the next real press. wm_input_has_button_up (resolved by the caller via
        // the real wm_input_has_button_up() wrapper, only when wm_input_is_mouse_type is already
        // true) lets such a release through even while the menu is open - the small motion delta
        // bundled in the same message passing through too is an accepted, minor trade-off, far
        // better than a permanently stuck button. This mirrors is_critical_message()'s existing
        // KEYUP/BUTTONUP protection in InputMessageQueue, applied here to the raw-input path.
        return is_raw_mouse_capture_active(menu_open) && wm_input_is_mouse_type && !wm_input_has_button_up;
    }
    if (is_mouse_message(msg)) {
        // Stuck-button protection (mirrors the WM_INPUT button-up exception above, and required
        // precisely because the fix below makes legacy mouse capture unconditional while the menu
        // is open): never swallow a legacy button-release, regardless of menu-open state or
        // want_capture_mouse - checked before is_legacy_mouse_capture_active() so it always takes
        // priority over it. See is_legacy_mouse_button_up()'s own doc comment in win32_input.hpp.
        if (is_legacy_mouse_button_up(msg)) return false;
        // Real-game evidence (see is_legacy_mouse_capture_active()'s own doc comment in
        // win32_input.hpp): want_capture_mouse never became true in two actual KCD2 play sessions
        // even though the camera kept turning with the menu open, so legacy mouse capture is no
        // longer hover-gated - it now matches raw-input capture above (menu-open state alone).
        return is_legacy_mouse_capture_active(menu_open, want_capture_mouse);
    }
    if (is_keyboard_message(msg)) {
        if (wparam == static_cast<WPARAM>(toggle.open_key()) || wparam == static_cast<WPARAM>(kVkEscape)) {
            return false;  // the menu key and ESC are MenuToggle's own, never ImGui-want-capture-gated
        }
        return want_capture_keyboard;
    }
    return false;
}

// Problem A cursor handling: see win32_input.hpp's own doc comment on this function.
bool desired_mouse_draw_cursor(bool menu_open) { return menu_open; }

bool install_win32_input(HWND hwnd, MenuToggle& toggle, IsExclusiveFullscreenFn is_exclusive_fullscreen) {
    if (!hwnd) return false;

    if (g_hwnd == hwnd && g_original_wndproc) {
        g_toggle = &toggle;  // already subclassed for this hwnd; just refresh the toggle reference
        g_is_exclusive_fullscreen = is_exclusive_fullscreen;  // V1 focus-steal port: refresh too
        ensure_focus_trap_window();  // idempotent - a no-op if one already exists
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
    g_is_exclusive_fullscreen = is_exclusive_fullscreen;
    // V1 focus-steal port: not fatal if this fails (ensure_focus_trap_window() already logged why) -
    // the renderer still draws and the pre-existing message-level swallowing still works, just
    // without the stronger OS-activation-level protection this port adds.
    ensure_focus_trap_window();
    return true;
}

void remove_win32_input() { remove_win32_input_impl(); }

void return_focus_to_game() {
    const HWND trap = g_focus_trap_hwnd.load(std::memory_order_acquire);
    if (g_hwnd && trap && GetForegroundWindow() == trap)
        execute_foreground_action(ForegroundStealAction::kReturnToGame, g_hwnd);
}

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

void MouseCaptureDiagnostics::record_raw_mouse(bool swallowed, bool button_up_passthrough) {
    ++raw_mouse_received_;
    if (swallowed) ++raw_mouse_swallowed_;
    if (button_up_passthrough) ++raw_mouse_button_up_passthrough_;
}

void MouseCaptureDiagnostics::record_legacy_mouse(bool swallowed) {
    ++legacy_mouse_received_;
    if (swallowed) ++legacy_mouse_swallowed_;
}

void MouseCaptureDiagnostics::reset() {
    raw_mouse_received_ = 0;
    raw_mouse_swallowed_ = 0;
    raw_mouse_button_up_passthrough_ = 0;
    legacy_mouse_received_ = 0;
    legacy_mouse_swallowed_ = 0;
}

unsigned long long MouseCaptureDiagnostics::raw_mouse_received() const { return raw_mouse_received_; }
unsigned long long MouseCaptureDiagnostics::raw_mouse_swallowed() const { return raw_mouse_swallowed_; }
unsigned long long MouseCaptureDiagnostics::raw_mouse_button_up_passthrough() const {
    return raw_mouse_button_up_passthrough_;
}
unsigned long long MouseCaptureDiagnostics::legacy_mouse_received() const { return legacy_mouse_received_; }
unsigned long long MouseCaptureDiagnostics::legacy_mouse_swallowed() const { return legacy_mouse_swallowed_; }

void publish_want_capture_flags(bool want_capture_mouse, bool want_capture_keyboard) {
    g_want_capture_mouse.store(want_capture_mouse, std::memory_order_release);
    g_want_capture_keyboard.store(want_capture_keyboard, std::memory_order_release);
}

}  // namespace kt::render
