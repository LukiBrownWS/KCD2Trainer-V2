// Pure, host-testable parts of the D3D12/DXGI vtable hook: patch_slot/restore_slot_if_ours/
// rollback/restore_all_if_ours bookkeeping against fake buffers standing in for real COM vtables,
// and remove()'s chain-safety contract. Live DXGI/D3D12 behavior (the real install()/
// saw_independent_present()/saw_independent_swap_chain_creation()) is proven only by install()'s
// own self-test at real install time and Task 7's real-game liveness diagnostic, never claimed
// proven here.
#include "render/dx12_hook.hpp"
#include "test.hpp"

#include <vector>

using namespace kt::render;

TEST(dx12_hook_patches_and_restores_a_vtable_slot) {
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x1111;  // stand-in "original Present"
    bool ok = false;
    std::uintptr_t original = patch_slot(fake_vtable, 8, 0x2222, ok);
    CHECK(ok);
    CHECK_EQ(original, static_cast<std::uintptr_t>(0x1111));
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x2222));
    patch_slot(fake_vtable, 8, original, ok);
    CHECK(ok);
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

TEST(dx12_hook_restore_slot_if_ours_restores_when_still_ours) {
    // The success path: nobody re-hooked the slot, so restore_slot_if_ours must actually restore
    // the original value (via its compare-and-swap, not just report success without writing).
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x2222;  // still our trampoline, live
    PatchedSlot patched{fake_vtable, 8, /*original=*/0x1111, /*our_trampoline=*/0x2222};
    CHECK(restore_slot_if_ours(patched));
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x1111));
}

TEST(dx12_hook_chains_correctly_on_top_of_a_preexisting_hook) {
    // Another overlay's trampoline is already in the slot when we install; our own trampoline must
    // call through to THAT value (correct cooperative chaining), and restore_slot_if_ours() must
    // restore exactly that value, not whatever the "deepest" original might have been.
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x9999;  // "another overlay's" trampoline, already installed
    bool ok = false;
    std::uintptr_t captured = patch_slot(fake_vtable, 8, 0x2222, ok);
    CHECK(ok);
    CHECK_EQ(captured, static_cast<std::uintptr_t>(0x9999));
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x2222));  // our trampoline is now live

    // Our own remove()-time restore must put back exactly the chained-in value (0x9999), proven
    // via restore_slot_if_ours() itself, not just another patch_slot() round-trip.
    PatchedSlot patched{fake_vtable, 8, /*original=*/captured, /*our_trampoline=*/0x2222};
    CHECK(restore_slot_if_ours(patched));
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x9999));
}

TEST(dx12_hook_rolls_back_every_slot_already_patched_when_a_later_slot_fails) {
    // Atomicity: simulate patching slots A and B succeeding and a later slot C failing; both A and
    // B must be restored by rollback() - which must actually drive restore_slot_if_ours() over the
    // whole vector, not just a single entry.
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x1111;
    fake_vtable[13] = 0x4444;
    bool ok_a = false, ok_b = false;
    std::vector<PatchedSlot> done;
    done.push_back({fake_vtable, 8, patch_slot(fake_vtable, 8, 0x2222, ok_a), 0x2222});
    done.push_back({fake_vtable, 13, patch_slot(fake_vtable, 13, 0x5555, ok_b), 0x5555});
    CHECK(ok_a);
    CHECK(ok_b);
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x2222));
    CHECK_EQ(fake_vtable[13], static_cast<std::uintptr_t>(0x5555));
    // slot C's patch is simulated as failing (e.g. VirtualProtect refused) - install() must not
    // leave slots 8 or 13 patched in that case:
    rollback(done);
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x1111));
    CHECK_EQ(fake_vtable[13], static_cast<std::uintptr_t>(0x4444));
}

TEST(dx12_hook_restore_all_if_ours_restores_what_it_can_and_reports_the_rest) {
    // remove()'s real loop, exercised directly against fake vtables standing in for 3 slots: two
    // still ours (restorable), one re-hooked by another module (must be refused and left behind).
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x2222;   // still ours
    fake_vtable[13] = 0x5555;  // still ours
    fake_vtable[22] = 0x7777;  // another module re-hooked this one after we installed

    std::vector<PatchedSlot> slots{
        PatchedSlot{fake_vtable, 8, /*original=*/0x1111, /*our_trampoline=*/0x2222},
        PatchedSlot{fake_vtable, 13, /*original=*/0x4444, /*our_trampoline=*/0x5555},
        PatchedSlot{fake_vtable, 22, /*original=*/0x6666, /*our_trampoline=*/0x8888},
    };

    CHECK(!restore_all_if_ours(slots));  // overall result: not everything could be restored
    CHECK_EQ(fake_vtable[8], static_cast<std::uintptr_t>(0x1111));   // restored
    CHECK_EQ(fake_vtable[13], static_cast<std::uintptr_t>(0x4444));  // restored
    CHECK_EQ(fake_vtable[22], static_cast<std::uintptr_t>(0x7777));  // left untouched, not clobbered

    // The slot that could not be restored is left behind for a caller to report/retry; the two
    // that succeeded are gone from the list.
    CHECK_EQ(slots.size(), static_cast<std::size_t>(1));
    CHECK_EQ(slots[0].slot, static_cast<std::size_t>(22));
}

TEST(dx12_hook_reports_not_installed_before_install_is_called) {
    CHECK(!is_installed());
    CHECK(!saw_independent_present());
    CHECK(!saw_independent_swap_chain_creation());
}

TEST(dx12_hook_picks_the_one_seen_queue_stored_in_a_swap_chain) {
    ID3D12CommandQueue* a = reinterpret_cast<ID3D12CommandQueue*>(std::uintptr_t{0xA000});
    ID3D12CommandQueue* b = reinterpret_cast<ID3D12CommandQueue*>(std::uintptr_t{0xB000});
    ID3D12CommandQueue* seen[] = {a, b};
    const std::uintptr_t one[] = {1, 2, 0xB000, 0xB000};
    const std::uintptr_t both[] = {0xA000, 0xB000};
    const std::uintptr_t none[] = {1, 2};
    CHECK(kt::render::pick_queue(one, 4, seen, 2) == b);
    CHECK(kt::render::pick_queue(both, 2, seen, 2) == nullptr);  // ambiguous: never guess
    CHECK(kt::render::pick_queue(none, 2, seen, 2) == nullptr);
}

TEST(dx12_hook_common_present_queue_needs_every_buffer_on_one_queue) {
    IUnknown* a = reinterpret_cast<IUnknown*>(std::uintptr_t{0xA000});
    IUnknown* b = reinterpret_cast<IUnknown*>(std::uintptr_t{0xB000});
    IUnknown* same[] = {a, a};
    IUnknown* mixed[] = {a, b};
    CHECK(kt::render::common_queue(same, 2) == a);
    CHECK(kt::render::common_queue(mixed, 2) == nullptr);
    CHECK(kt::render::common_queue(nullptr, 2) == nullptr);
}
