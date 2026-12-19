// D3D12/DXGI vtable hook: captures the game's own swap-chain creation (and thereby the exact
// ID3D12CommandQueue* paired with it) and its Present/Present1/ResizeBuffers calls, by patching
// four COM vtable slots once, on a throwaway dummy instance, and relying on the (verified, not
// assumed - see install()) empirical property that every instance of a given D3D12/DXGI interface
// created by the same runtime/driver inside this process shares one vtable per implementing
// module. This module touches no ImGui/renderer state at all - that is Task 3's job, built on top
// of the callbacks below. Lowest layer of Stage 2A; consumes nothing from earlier tasks.
//
// Vtable slot numbers below come from the public, documented COM vtable layout (IUnknown then, in
// base-to-derived order, IDXGIObject/IDXGIDeviceSubObject/IDXGIFactory/IDXGIFactory1/IDXGIFactory2
// for the factory interfaces, and IDXGIDeviceSubObject/IDXGISwapChain/IDXGISwapChain1 for the swap
// chain interfaces) and were independently cross-checked against this toolchain's own
// dxgi.h/dxgi1_2.h/dxgi1_4.h (MSYS2 UCRT64 mingw-w64 headers) before this file was written:
// IDXGIFactory2::CreateSwapChainForHwnd = 15, IDXGISwapChain::Present = 8,
// IDXGISwapChain1::Present1 = 22, IDXGISwapChain::ResizeBuffers = 13 (IDXGISwapChain1::GetHwnd =
// 20 is documented for callers that need it later; this module does not patch it).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <d3d12.h>
#include <dxgi1_4.h>
#include <windows.h>

namespace kt::render {

// One previous vtable entry this module is responsible for restoring. Used for both the
// atomic-rollback-on-partial-failure path and remove()'s chain-safety check.
struct PatchedSlot {
    std::uintptr_t* vtable = nullptr;
    std::size_t slot = 0;
    std::uintptr_t original = 0;   // value captured at patch time (may itself be another
                                    // overlay's trampoline if one was already chained in)
    std::uintptr_t our_trampoline = 0;
};

struct HookCallbacks {
    // Fired unambiguously paired: `queue` is exactly the ID3D12CommandQueue* the game passed as
    // CreateSwapChainForHwnd's pDevice parameter for this `hwnd` - not inferred from concurrent
    // ExecuteCommandLists traffic, which is ambiguous whenever more than one queue exists
    // (compute/copy queues alongside the direct queue).
    void (*on_create_swap_chain)(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain);
    // `hr` is the real Present/Present1 HRESULT (S_OK, DXGI_ERROR_DEVICE_REMOVED, ...).
    void (*on_present)(IDXGISwapChain* swap_chain, HRESULT hr);
    // `before` true just before the original ResizeBuffers runs (release outstanding back-buffer
    // references here), false just after it returns successfully (recreate for the new size here).
    void (*on_resize_buffers)(IDXGISwapChain* swap_chain, bool before);
};

// Plain, host-testable building blocks install()/remove() are built from (see test_dx12_hook.cpp).

// Overwrites vtable[slot] with new_value using VirtualProtect + InterlockedExchange64 +
// FlushInstructionCache, and returns the value that was there before. Best-effort: if the memory
// cannot be made writable, returns the slot's current (unchanged) value.
std::uintptr_t patch_slot(std::uintptr_t* vtable, std::size_t slot, std::uintptr_t new_value);

// Restores patched.original into patched.vtable[patched.slot], but only if that live slot still
// holds patched.our_trampoline - i.e. nobody else has re-hooked the same slot since we installed.
// Returns false (leaving the live slot untouched) otherwise.
bool restore_slot_if_ours(const PatchedSlot& patched);

// Unconditionally restores every entry's original value. Used for install()'s own
// partial-failure rollback, where nothing else could have touched the slots yet.
void rollback(const std::vector<PatchedSlot>& patched);

// Creates throwaway device/queue/window/factory/swap-chain objects purely to read and patch the
// four vtable slots, self-tests the patch against those same throwaway objects (a *second*
// throwaway CreateSwapChainForHwnd call, and one dummy Present(0,0)), then destroys them - the
// patches persist in the shared runtime vtables. Patches all four slots or none: if any step
// after the first successful patch fails, every slot patched so far is rolled back before
// returning false, so a partial, inconsistent hook state is never observed by a caller.
bool install(const HookCallbacks& callbacks, std::string& why);

// Restores every slot whose live value is still this module's own trampoline; leaves (and logs)
// any slot that is not, rather than overwriting whatever another module installed on top.
// Returns false if any slot could not be safely restored. Callers must have already set
// shutting-down state and waited for in-flight trampoline calls to drain before calling this.
bool remove();

bool is_installed();

// True once any on_present/on_create_swap_chain call has reported a pointer other than the
// dummy's own (Task 7's liveness diagnostic reads this; never writes to it).
bool saw_independent_instance();

}  // namespace kt::render
