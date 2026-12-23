// INSERT/ESC menu-open state. Pure logic: no Win32 or D3D12 types, so it is host-testable and can be
// driven from the WndProc subclass (Stage 2A Task 6) without that code depending on this one's internals.
//
// Finding C2 (final whole-branch review): on_key() is called from the game's window thread (the
// WndProc subclass) while is_open() is read from the Present thread (Dx12Renderer::draw_frame()).
// open_ is therefore an std::atomic<bool>, not a plain bool, so that cross-thread read is not a
// data race. on_key() itself is still only ever called from one thread at a time (the window
// thread), so the read-modify-write toggle below needs no compare-and-swap loop - only the
// cross-thread *visibility* of the result matters here.
#pragma once

#include <atomic>

namespace kt::render {

class MenuToggle {
public:
    void on_key(int vk, bool down, bool repeat);  // repeats never toggle
    bool is_open() const;
    // While blocked (nothing can draw the menu) it is closed and the menu key does nothing; any thread.
    void set_blocked(bool blocked) {
        blocked_.store(blocked);
        if (blocked) open_.store(false);
    }
    // Closes the menu for good (nothing can draw it any more); any thread.
    void disable() {
        disabled_.store(true);
        open_.store(false);
    }
    // The key that opens and closes the menu (INSERT unless the player chose another); any thread.
    void set_open_key(int vk) { open_key_.store(vk, std::memory_order_relaxed); }
    int open_key() const { return open_key_.load(std::memory_order_relaxed); }

private:
    std::atomic<bool> open_{false};
    std::atomic<bool> disabled_{false};
    std::atomic<bool> blocked_{false};
    std::atomic<int> open_key_{0x2D};  // VK_INSERT
};

}  // namespace kt::render
