#include "render/input_toggle.hpp"

namespace kt::render {
namespace {
// Documented winuser.h virtual-key codes (see the matching note in tests/native/test_input_toggle.cpp).
constexpr int kVkEscape = 0x1B;
}  // namespace

// Acting only on the down-edge (non-repeat) makes auto-repeat and the matching key-up no-ops by construction.
// on_key() is only ever called from one thread AT A TIME, so this load-then-store toggle needs no
// compare-and-swap loop; open_ is atomic only so is_open() can be read safely from the Present
// thread (Finding C2) without that being a data race.
//
// V1 focus-steal port (win32_input.cpp): on_key() is now called from one of TWO possible window
// threads - the game's own window (subclass_wndproc()) or the focus-trap window's dedicated worker
// thread (focus_trap_wndproc()) - never a fixed, single named thread any more. This still never
// breaks the "one at a time" assumption above: Windows delivers real keyboard input only to
// whichever single window currently holds OS foreground activation, and exactly one of those two
// windows holds it at any given instant (that is the entire mechanism this port relies on - see
// win32_input.hpp's own header comment) - so the two call sites can never both be mid-call here
// concurrently, only one after the other.
void MenuToggle::on_key(int vk, bool down, bool repeat) {
    if (!down || repeat || disabled_.load() || blocked_.load()) return;
    if (vk == open_key()) {
        open_.store(!open_.load(std::memory_order_relaxed), std::memory_order_release);
    } else if (vk == kVkEscape) {
        open_.store(false, std::memory_order_release);  // ESC only closes; it never opens the menu
    }
}

// disabled_ is checked here too: a key press already past on_key()'s check may set open_ after disable().
bool MenuToggle::is_open() const { return !disabled_.load() && !blocked_.load() && open_.load(std::memory_order_acquire); }

}  // namespace kt::render
