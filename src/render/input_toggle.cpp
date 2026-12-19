#include "render/input_toggle.hpp"

namespace kt::render {
namespace {
// Documented winuser.h virtual-key codes (see the matching note in tests/native/test_input_toggle.cpp).
constexpr int kVkInsert = 0x2D;
constexpr int kVkEscape = 0x1B;
}  // namespace

// Acting only on the down-edge (non-repeat) makes auto-repeat and the matching key-up no-ops by construction.
// on_key() is only ever called from one thread (the window thread) at a time, so this
// load-then-store toggle needs no compare-and-swap loop; open_ is atomic only so is_open() can be
// read safely from the Present thread (Finding C2) without that being a data race.
void MenuToggle::on_key(int vk, bool down, bool repeat) {
    if (!down || repeat) return;
    if (vk == kVkInsert) {
        open_.store(!open_.load(std::memory_order_relaxed), std::memory_order_release);
    } else if (vk == kVkEscape) {
        open_.store(false, std::memory_order_release);  // ESC only closes; it never opens the menu
    }
}

bool MenuToggle::is_open() const { return open_.load(std::memory_order_acquire); }

}  // namespace kt::render
