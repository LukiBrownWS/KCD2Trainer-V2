// Pure, host-testable parts of the D3D12/DXGI vtable hook: patch_slot/rollback bookkeeping
// against fake buffers standing in for real COM vtables, and remove()'s chain-safety contract.
// Live DXGI/D3D12 behavior (the real install()/saw_independent_instance()) is proven only by
// install()'s own self-test at real install time and Task 7's real-game liveness diagnostic,
// never claimed proven here.
#include "render/dx12_hook.hpp"
#include "test.hpp"

#include <vector>

using namespace kt::render;

TEST(dx12_hook_patches_and_restores_a_vtable_slot) {
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x1111;  // stand-in "original Present"
    std::uintptr_t original = patch_slot(fake_vtable, 8, 0x2222);
    CHECK_EQ(original, static_cast<std::uintptr_t>(0x1111));
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x2222));
    patch_slot(fake_vtable, 8, original);
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x1111));
}

TEST(dx12_hook_remove_refuses_a_slot_that_is_no_longer_ours) {
    // Simulates another overlay re-hooking the same slot after we installed (correction point 7).
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x1111;
    PatchedSlot patched{fake_vtable, 8, /*original=*/0x1111, /*our_trampoline=*/0x2222};
    fake_vtable[8] = 0x2222;  // we installed
    fake_vtable[8] = 0x3333;  // another module installed on top of us afterward
    CHECK(!restore_slot_if_ours(patched));
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x3333));  // left untouched, not clobbered
}

TEST(dx12_hook_chains_correctly_on_top_of_a_preexisting_hook) {
    // Another overlay's trampoline is already in the slot when we install; our own trampoline must
    // call through to THAT value (correct cooperative chaining), and our remove() must restore
    // exactly that value, not whatever the "deepest" original might have been.
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x9999;  // "another overlay's" trampoline, already installed
    std::uintptr_t captured = patch_slot(fake_vtable, 8, 0x2222);
    CHECK_EQ(captured, static_cast<std::uintptr_t>(0x9999));
    patch_slot(fake_vtable, 8, captured);
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x9999));
}

TEST(dx12_hook_rolls_back_every_slot_already_patched_when_a_later_slot_fails) {
    // Atomicity: simulate patching slot A succeeding and slot B failing; A must be restored.
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x1111;
    fake_vtable[13] = 0x4444;
    std::vector<PatchedSlot> done;
    done.push_back({fake_vtable, 8, patch_slot(fake_vtable, 8, 0x2222), 0x2222});
    // slot 13's patch is simulated as failing (e.g. VirtualProtect refused) - install() must not
    // leave slot 8 patched in that case:
    rollback(done);
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x1111));
}

TEST(dx12_hook_reports_not_installed_before_install_is_called) {
    CHECK(!is_installed());
    CHECK(!saw_independent_instance());
}
