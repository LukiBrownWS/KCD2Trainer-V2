#include "render/input_toggle.hpp"

namespace kt::render {
namespace {
// Documented winuser.h virtual-key codes (see the matching note in tests/native/test_input_toggle.cpp).
constexpr int kVkInsert = 0x2D;
constexpr int kVkEscape = 0x1B;
}  // namespace

// Acting only on the down-edge (non-repeat) makes auto-repeat and the matching key-up no-ops by construction.
void MenuToggle::on_key(int vk, bool down, bool repeat) {
    if (!down || repeat) return;
    if (vk == kVkInsert) {
        open_ = !open_;
    } else if (vk == kVkEscape) {
        open_ = false;  // ESC only closes; it never opens the menu
    }
}

bool MenuToggle::is_open() const { return open_; }

}  // namespace kt::render
