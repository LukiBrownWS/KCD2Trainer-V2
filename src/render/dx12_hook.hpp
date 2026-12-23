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
//
// Finding I2 (final whole-branch review): the older IDXGIFactory::CreateSwapChain (the base,
// non-ForHwnd, non-Present1-style overload) is also patched, at slot 10 - cross-checked the same
// way against dxgi.h's IDXGIFactoryVtbl: slots 0-2 are IUnknown, 3-6 are IDXGIObject
// (SetPrivateData/SetPrivateDataInterface/GetPrivateData/GetParent), then IDXGIFactory's own
// EnumAdapters=7, MakeWindowAssociation=8, GetWindowAssociation=9, CreateSwapChain=10,
// CreateSoftwareAdapter=11. Without this, a game that calls this older entry point instead of
// CreateSwapChainForHwnd - or that has already created its swap chain via either path before a
// late-injected trainer's install() runs - would never have its swap chain captured, leaving the
// renderer permanently stuck at NotImplemented. CreateSwapChain's own parameters carry no HWND;
// the created IDXGISwapChain::GetDesc()'s OutputWindow field supplies it for the same
// HookCallbacks::on_create_swap_chain callback CreateSwapChainForHwnd already uses.
#pragma once

#include <chrono>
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
    // CreateSwapChainForHwnd's (or, per Finding I2, the older CreateSwapChain's) pDevice parameter
    // for this `hwnd` - not inferred from concurrent ExecuteCommandLists traffic, which is
    // ambiguous whenever more than one queue exists (compute/copy queues alongside the direct
    // queue). Only fired once the pDevice argument has been confirmed, via QueryInterface, to
    // actually be an ID3D12CommandQueue - the same hooked factory slots also serve D3D11
    // swap-chain creation elsewhere in the process, whose pDevice is not a queue at all. For the
    // CreateSwapChain path, `hwnd` comes from the newly created swap chain's own
    // GetDesc().OutputWindow (CreateSwapChain's parameters carry no HWND directly), and this
    // callback only fires at all if that swap chain also implements IDXGISwapChain1 (required so
    // the rest of this callback's `swap_chain` parameter type can stay IDXGISwapChain1* for both
    // creation paths).
    void (*on_create_swap_chain)(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain);
    // Fired immediately BEFORE the original Present/Present1 call - this is where a renderer
    // builds and submits its draw commands for the frame about to be presented. (A callback that
    // only fired after Present is one frame too late: by the time Present returns, the current
    // back buffer has already been handed to the compositor, so anything drawn from an
    // after-Present callback lands in the *next* back buffer and is then overwritten by the
    // game's own next frame - no overlay would ever be visible.)
    void (*on_before_present)(IDXGISwapChain* swap_chain);
    // Fired immediately AFTER the original Present/Present1 call returns. `hr` is the real
    // HRESULT (S_OK, DXGI_ERROR_DEVICE_REMOVED, ...) - this is the renderer's only source of
    // device-lost detection, which cannot be known before Present runs.
    void (*on_present)(IDXGISwapChain* swap_chain, HRESULT hr);
    // `before` true just before the original ResizeBuffers runs (release outstanding back-buffer
    // references here), false just after it returns successfully (recreate for the new size here).
    void (*on_resize_buffers)(IDXGISwapChain* swap_chain, bool before);
    // Drawing has been switched off after an exception (once): nothing will be drawn again.
    void (*on_draw_failed)() = nullptr;
    // ResizeBuffers1 moved the swap chain to this queue (the GPU was drained just before); null = the
    // buffers now present on different queues.
    void (*on_present_queue)(IDXGISwapChain* swap_chain, ID3D12CommandQueue* queue) = nullptr;
};

// Plain, host-testable building blocks install()/remove() are built from (see test_dx12_hook.cpp).

// Overwrites vtable[slot] with new_value using VirtualProtect + InterlockedExchange64 +
// FlushInstructionCache, and returns the value that was there before. `ok` is set to false (and
// the slot left untouched) if the memory could not be made writable - the return value is then
// meaningless and must not be used as if it were a captured original (a real vtable slot can
// legitimately be 0 on some ABIs, so a bare uintptr_t return cannot disambiguate failure from a
// genuine zero original on its own).
std::uintptr_t patch_slot(std::uintptr_t* vtable, std::size_t slot, std::uintptr_t new_value, bool& ok);

// Restores patched.original into patched.vtable[patched.slot] via an atomic compare-and-swap that
// only succeeds if that live slot still holds patched.our_trampoline - i.e. nobody else has
// re-hooked the same slot since we installed (a plain check-then-write would race against exactly
// that). Returns false (leaving the live slot untouched) and logs the slot and what it actually
// held otherwise.
bool restore_slot_if_ours(const PatchedSlot& patched);

// Attempts restore_slot_if_ours() for every entry in `slots`, in reverse (most-recently-patched
// first) order. Slots that restore successfully are removed from `slots`; any that could not be
// safely restored (another module chained on top in the meantime) are left in `slots` so a caller
// can retry later or report exactly what remains installed. Returns true iff every slot restored
// (i.e. `slots` ends up empty). The separately testable helper remove() is built from.
bool restore_all_if_ours(std::vector<PatchedSlot>& slots);

// Unconditionally attempts restore_slot_if_ours() for every entry (install()'s own
// partial-failure rollback). Unlike a plain unconditional write, this still respects slot
// ownership: install()'s self-test runs real DXGI calls in the window between patching and
// rolling back, during which another overlay could legitimately chain on top of one of our slots.
// A slot that fails to restore (CAS mismatch) is logged loudly and left exactly as it is - see the
// comment above this function's definition for why that is safe even though install() is failing.
void rollback(const std::vector<PatchedSlot>& patched);

// Creates throwaway device/queue/window/factory/swap-chain objects purely to read and patch the
// five vtable slots (four plus Finding I2's IDXGIFactory::CreateSwapChain), self-tests the patch
// against those same throwaway objects (a *second* throwaway CreateSwapChainForHwnd call, and one
// dummy Present(0,0)), then destroys them - the patches persist in the shared runtime vtables. The
// self-test never compares pointers against the (freed, reusable) dummy addresses: every
// trampoline unconditionally bumps an internal, install()-local hit counter on every call it
// receives, which the self-test polls directly, and only invokes `callbacks` at all once an
// internal "armed" flag is set - which install() sets only in its own final, successful return
// path, strictly after the self-test and dummy teardown are done. This means any call that ever
// reaches `callbacks` is, by construction, never the self-test's own dummy call:
// saw_independent_present()/saw_independent_swap_chain_creation() can and do just mean "an armed
// callback of that kind has fired at all," with no stale-pointer comparison involved. Patches all
// five slots or none: if any step after the first successful patch fails, every slot patched so
// far is rolled back (via rollback(), which itself uses restore_slot_if_ours - never an unconditional write)
// before returning false, so a partial, inconsistent hook state is never observed by a caller, and
// `armed` is never set in that case.
//
// Must be called from a dedicated worker thread, never from DllMain/under the loader lock:
// D3D12CreateDevice/CreateDXGIFactory2/window creation can themselves load other DLLs and pump
// messages, which deadlocks or crashes if run while the loader lock is held.
// install() and remove() share mutable module state and are not safe to call concurrently with
// each other or with themselves (single-caller assumption: one controlling thread owns the
// hook's lifecycle, matching how Task 6/7 actually use this module).
bool install(const HookCallbacks& callbacks, std::string& why);

// Restores every slot whose live value is still this module's own trampoline; leaves (and logs)
// any slot that is not, rather than overwriting whatever another module installed on top.
// Returns false if any slot could not be safely restored. Callers must have already set
// shutting-down state and waited for in-flight trampoline calls to drain before calling this.
bool remove();

bool is_installed();

// Sets the internal shutting-down flag. After this call, every trampoline's own check (already
// present since Task 2) means any Present/Present1/ResizeBuffers/CreateSwapChainForHwnd call that
// *starts* afterward is a safe passthrough to the real original, with no callback invocation - this
// is the precondition remove()'s doc comment already requires callers to have arranged. Does not by
// itself wait for a call already in flight when it is set - see wait_for_quiescence() below.
void begin_shutdown();

// Spin-waits (short sleep loop, always yielding between polls - never a hard busy-loop) until the
// internal in-flight trampoline-call counter reaches 0, or `timeout` elapses first. Returns true if
// it reached 0, false if the timeout elapsed first. The bound exists only to let any call already in
// flight *before* begin_shutdown() was set finish naturally - begin_shutdown() itself already makes
// every call that starts afterward an immediate passthrough, so this must never be an unbounded
// wait: a caller that times out should log a warning and proceed with teardown anyway, rather than
// hang process shutdown.
bool wait_for_quiescence(std::chrono::milliseconds timeout);

// Finding I2 (final whole-branch review): saw_independent_instance() used to be a single flag set
// by either an armed Present/Present1 call OR an armed swap-chain-creation call - which let a
// Present on some vtable-shared-but-otherwise-unrelated instance make the liveness diagnostic
// falsely report "vtable sharing held" even when our own swap-chain-creation hook never actually
// fired for the chain being drawn against (no queue/hwnd pairing was ever captured for it). Split
// into two independently logged signals instead:

// True once any *armed* on_before_present/on_present call has actually fired for some real,
// non-dummy swap chain (Task 7's liveness diagnostic reads this; never writes to it). Because
// `armed` can only become true after install()'s own self-test calls have already happened and
// finished, any call that reaches this far is never the self-test's own.
bool saw_independent_present();

// ---- late injection: a swap chain created before the hooks ---------------------------------------
// DXGI does not tell which command queue a swap chain presents on, and drawing on any other queue is
// invalid. So install() also hooks ID3D12CommandQueue::ExecuteCommandLists to remember the DIRECT
// queues the process uses, and find_queue_of_swap_chain() returns the one of them whose pointer the
// swap chain object itself holds. Null when none or more than one does - never a guess.
ID3D12CommandQueue* pick_queue(const std::uintptr_t* words, std::size_t word_count,
                               ID3D12CommandQueue* const* seen, std::size_t seen_count);
ID3D12CommandQueue* find_queue_of_swap_chain(IDXGISwapChain* swap_chain);
// The one queue all the buffers of a ResizeBuffers1 call present on; null when they differ.
IUnknown* common_queue(IUnknown* const* queues, std::size_t count);

// True once any *armed* on_create_swap_chain call has actually fired for a real, non-dummy
// CreateSwapChainForHwnd or CreateSwapChain call (i.e. this hook captured an actual
// queue/hwnd/swap-chain pairing it can draw against) - same self-test-exclusion guarantee as
// saw_independent_present() above.
bool saw_independent_swap_chain_creation();

}  // namespace kt::render
