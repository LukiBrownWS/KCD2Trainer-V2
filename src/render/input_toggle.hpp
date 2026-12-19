// INSERT/ESC menu-open state. Pure logic: no Win32 or D3D12 types, so it is host-testable and can be
// driven from the WndProc subclass (Stage 2A Task 6) without that code depending on this one's internals.
#pragma once

namespace kt::render {

class MenuToggle {
public:
    void on_key(int vk, bool down, bool repeat);  // repeats never toggle
    bool is_open() const;

private:
    bool open_ = false;
};

}  // namespace kt::render
