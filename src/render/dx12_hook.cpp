#include "render/dx12_hook.hpp"

#include "core/guard.hpp"
#include "core/log.hpp"

#include <atomic>
#include <cstdio>

namespace kt::render {

namespace {

std::string to_hex(std::uintptr_t v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%llx", static_cast<unsigned long long>(v));
    return buf;
}

// ---- low-level vtable patch primitives --------------------------------------------------------
// Unconditional exchange: used by install()'s own patching (there is no "expected previous value"
// at install time - whatever is there, chained-in overlay or not, becomes `original`).
bool virtual_protect_patch(std::uintptr_t* slot_ptr, std::uintptr_t new_value, std::uintptr_t& original) {
    DWORD old_protect = 0;
    if (!VirtualProtect(slot_ptr, sizeof(*slot_ptr), PAGE_READWRITE, &old_protect)) return false;
    original = static_cast<std::uintptr_t>(InterlockedExchange64(
        reinterpret_cast<volatile LONG64*>(slot_ptr), static_cast<LONG64>(new_value)));
    DWORD tmp = 0;
    VirtualProtect(slot_ptr, sizeof(*slot_ptr), old_protect, &tmp);
    FlushInstructionCache(GetCurrentProcess(), slot_ptr, sizeof(*slot_ptr));
    return true;
}

// Atomic compare-and-swap: used by restore_slot_if_ours, so "is the live slot still ours" and
// "restore it" happen as one indivisible step - a separate read-then-write would race against
// another module chaining on top of us between the two.
bool compare_and_swap_slot(std::uintptr_t* slot_ptr, std::uintptr_t expected, std::uintptr_t new_value,
                            std::uintptr_t& observed) {
    DWORD old_protect = 0;
    if (!VirtualProtect(slot_ptr, sizeof(*slot_ptr), PAGE_READWRITE, &old_protect)) {
        observed = *slot_ptr;
        return false;
    }
    const auto prev = static_cast<std::uintptr_t>(InterlockedCompareExchange64(
        reinterpret_cast<volatile LONG64*>(slot_ptr), static_cast<LONG64>(new_value), static_cast<LONG64>(expected)));
    DWORD tmp = 0;
    VirtualProtect(slot_ptr, sizeof(*slot_ptr), old_protect, &tmp);
    observed = prev;
    if (prev != expected) return false;  // someone else owns this slot now; left untouched
    FlushInstructionCache(GetCurrentProcess(), slot_ptr, sizeof(*slot_ptr));
    return true;
}

// Reads a COM object's vtable pointer (the first machine word of any standard-layout COM object)
// as an array of raw, uintptr_t-sized function-pointer slots.
std::uintptr_t* vtable_of(void* com_object) { return *reinterpret_cast<std::uintptr_t**>(com_object); }

// ---- module state ---------------------------------------------------------------------------
std::atomic<bool> g_installed{false};
std::atomic<bool> g_shutting_down{false};
std::atomic<long> g_in_flight{0};
// Finding I2: split from one combined flag into two independently logged signals - see
// saw_independent_present()/saw_independent_swap_chain_creation() in dx12_hook.hpp for why.
std::atomic<bool> g_saw_independent_present{false};
std::atomic<bool> g_saw_independent_swap_chain_creation{false};

// Set only once install() has fully finished (self-test passed, dummy objects destroyed). Until
// then every trampoline is a pure, silent passthrough to its captured original - this is what
// lets the self-test exercise the trampolines on the dummy objects without ever risking a call
// into the real `callbacks`, with no pointer-identity bookkeeping involved (see dx12_hook.hpp).
std::atomic<bool> g_armed{false};

// Unconditionally bumped by every trampoline, on every call, regardless of `armed`. install()'s
// self-test resets this to 0 immediately before each of its two self-test calls and checks it is
// nonzero immediately after, to confirm the trampoline it just patched was actually entered.
std::atomic<std::uint64_t> g_hit_counter{0};

HookCallbacks g_callbacks{};
std::vector<PatchedSlot> g_patched_slots;

std::atomic<std::uintptr_t> g_orig_create_swap_chain{0};
std::atomic<std::uintptr_t> g_orig_create_swap_chain_legacy{0};  // Finding I2: IDXGIFactory::CreateSwapChain
std::atomic<std::uintptr_t> g_orig_present{0};
std::atomic<std::uintptr_t> g_orig_present1{0};
std::atomic<std::uintptr_t> g_orig_resize_buffers{0};
std::atomic<std::uintptr_t> g_orig_resize_buffers1{0};
std::atomic<std::uintptr_t> g_orig_execute_command_lists{0};
// DIRECT queues seen executing (see find_queue_of_swap_chain). A game has very few.
std::atomic<ID3D12CommandQueue*> g_seen_queues[16]{};

void remember_queue(ID3D12CommandQueue* queue) {
    for (auto& slot : g_seen_queues) {
        ID3D12CommandQueue* held = slot.load(std::memory_order_acquire);
        if (held == queue) return;
        if (!held && (slot.compare_exchange_strong(held, queue) || held == queue)) return;
    }
}

struct InFlightGuard {
    InFlightGuard() { g_in_flight.fetch_add(1, std::memory_order_acq_rel); }
    ~InFlightGuard() { g_in_flight.fetch_sub(1, std::memory_order_acq_rel); }
};

// ---- trampoline function pointer types (must exactly match the vtable slot's real signature) --
using CreateSwapChainForHwndFn = HRESULT(STDMETHODCALLTYPE*)(
    IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*,
    IDXGIOutput*, IDXGISwapChain1**);
// Finding I2: IDXGIFactory::CreateSwapChain, vtable slot 10 (the older, pre-DXGI-1.2 creation path).
using CreateSwapChainFn = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*,
                                                        IDXGISwapChain**);
using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using ExecuteCommandListsFn = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
using ResizeBuffers1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT,
                                                       const UINT*, IUnknown* const*);
using ResizeBuffersFn =
    HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

// ---- trampolines ------------------------------------------------------------------------------
HRESULT STDMETHODCALLTYPE create_swap_chain_for_hwnd_trampoline(
    IDXGIFactory2* self, IUnknown* device, HWND hwnd, const DXGI_SWAP_CHAIN_DESC1* desc,
    const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreen_desc, IDXGIOutput* restrict_to_output,
    IDXGISwapChain1** swap_chain) {
    InFlightGuard guard;
    g_hit_counter.fetch_add(1, std::memory_order_acq_rel);
    auto* original = reinterpret_cast<CreateSwapChainForHwndFn>(g_orig_create_swap_chain.load(std::memory_order_acquire));
    if (g_shutting_down.load(std::memory_order_acquire)) {
        return original ? original(self, device, hwnd, desc, fullscreen_desc, restrict_to_output, swap_chain)
                         : E_UNEXPECTED;
    }
    HRESULT hr = original ? original(self, device, hwnd, desc, fullscreen_desc, restrict_to_output, swap_chain)
                           : E_UNEXPECTED;
    if (g_armed.load(std::memory_order_acquire) && SUCCEEDED(hr) && swap_chain && *swap_chain && device) {
        // The same hooked factory slot also serves D3D11 swap-chain creation elsewhere in the
        // process, whose pDevice is not a command queue at all - confirm it really is one before
        // treating it as such, instead of blindly reinterpret_cast-ing. This QueryInterface hands
        // back a new (AddRef'd) reference; released right after the callback returns, so the
        // callback receives the same kind of non-owning, borrowed pointer it always did.
        ID3D12CommandQueue* queue = nullptr;
        if (SUCCEEDED(device->QueryInterface(IID_ID3D12CommandQueue, reinterpret_cast<void**>(&queue))) && queue) {
            g_saw_independent_swap_chain_creation.store(true, std::memory_order_release);
            if (g_callbacks.on_create_swap_chain)
                run_guarded("dx12_hook: swap chain created", [&] { g_callbacks.on_create_swap_chain(hwnd, queue, *swap_chain); });
            queue->Release();
        }
    }
    return hr;
}

// Finding I2: the older IDXGIFactory::CreateSwapChain (slot 10) - late injection, or a game that
// simply never calls CreateSwapChainForHwnd, would otherwise leave this hook's swap-chain capture
// permanently empty even though Present/ResizeBuffers are still hooked on the resulting chain's
// own vtable (which is shared regardless of which factory method created it).
HRESULT STDMETHODCALLTYPE create_swap_chain_trampoline(IDXGIFactory* self, IUnknown* device,
                                                        DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** swap_chain) {
    InFlightGuard guard;
    g_hit_counter.fetch_add(1, std::memory_order_acq_rel);
    auto* original = reinterpret_cast<CreateSwapChainFn>(g_orig_create_swap_chain_legacy.load(std::memory_order_acquire));
    if (g_shutting_down.load(std::memory_order_acquire)) {
        return original ? original(self, device, desc, swap_chain) : E_UNEXPECTED;
    }
    HRESULT hr = original ? original(self, device, desc, swap_chain) : E_UNEXPECTED;
    if (g_armed.load(std::memory_order_acquire) && SUCCEEDED(hr) && swap_chain && *swap_chain && device) {
        // Same D3D11-vs-D3D12 pDevice disambiguation as the ForHwnd path above.
        ID3D12CommandQueue* queue = nullptr;
        if (SUCCEEDED(device->QueryInterface(IID_ID3D12CommandQueue, reinterpret_cast<void**>(&queue))) && queue) {
            // CreateSwapChain's own parameters carry no HWND - the created swap chain's own
            // GetDesc().OutputWindow supplies it. And this callback's signature needs an
            // IDXGISwapChain1* (shared with the ForHwnd path), so QueryInterface for that too; if
            // the resulting swap chain does not implement IDXGISwapChain1 at all (legacy BitBlt
            // swap chains on old feature levels), this creation cannot be reported through the
            // shared callback - skip it rather than report a wrong/null HWND.
            IDXGISwapChain1* swap_chain1 = nullptr;
            if (SUCCEEDED((*swap_chain)->QueryInterface(IID_IDXGISwapChain1, reinterpret_cast<void**>(&swap_chain1))) &&
                swap_chain1) {
                DXGI_SWAP_CHAIN_DESC sc_desc{};
                HWND hwnd = SUCCEEDED((*swap_chain)->GetDesc(&sc_desc)) ? sc_desc.OutputWindow : nullptr;
                g_saw_independent_swap_chain_creation.store(true, std::memory_order_release);
                if (g_callbacks.on_create_swap_chain)
                    run_guarded("dx12_hook: swap chain created", [&] { g_callbacks.on_create_swap_chain(hwnd, queue, swap_chain1); });
                swap_chain1->Release();
            }
            queue->Release();
        }
    }
    return hr;
}

// Late injection: only notes which DIRECT queues exist. The type is read off the command list, which
// avoids ID3D12CommandQueue::GetDesc (a by-value struct return, an ABI trap with MinGW).
void STDMETHODCALLTYPE execute_command_lists_trampoline(ID3D12CommandQueue* self, UINT count,
                                                        ID3D12CommandList* const* lists) {
    InFlightGuard guard;
    g_hit_counter.fetch_add(1, std::memory_order_acq_rel);
    auto* original = reinterpret_cast<ExecuteCommandListsFn>(g_orig_execute_command_lists.load(std::memory_order_acquire));
    if (g_armed.load(std::memory_order_acquire) && !g_shutting_down.load(std::memory_order_acquire) && count && lists &&
        lists[0] && lists[0]->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT)
        remember_queue(self);
    if (original) original(self, count, lists);
}

// The trainer's own work around the game's Present. Nothing may be thrown into the game's frames.
// After any failure drawing stays off (see DrawLatch).
DrawLatch g_draw_latch;
void note_draw_failed(bool just_failed) {
    if (just_failed && g_callbacks.on_draw_failed) run_guarded("dx12_hook: draw failed", g_callbacks.on_draw_failed);
}
void before_present_guarded(IDXGISwapChain* chain) {
    if (g_callbacks.on_before_present)
        note_draw_failed(g_draw_latch.draw("dx12_hook: drawing switched off", [&] { g_callbacks.on_before_present(chain); }));
}
void after_present_guarded(IDXGISwapChain* chain, HRESULT hr) {
    if (g_callbacks.on_present)
        note_draw_failed(g_draw_latch.state("dx12_hook: after Present", [&] { g_callbacks.on_present(chain, hr); }));
}
void resize_guarded(IDXGISwapChain* chain, bool before) {
    if (g_callbacks.on_resize_buffers)
        note_draw_failed(g_draw_latch.state("dx12_hook: ResizeBuffers", [&] { g_callbacks.on_resize_buffers(chain, before); }));
}

HRESULT STDMETHODCALLTYPE present_trampoline(IDXGISwapChain* self, UINT sync_interval, UINT flags) {
    InFlightGuard guard;
    g_hit_counter.fetch_add(1, std::memory_order_acq_rel);
    auto* original = reinterpret_cast<PresentFn>(g_orig_present.load(std::memory_order_acquire));
    if (g_shutting_down.load(std::memory_order_acquire)) {
        return original ? original(self, sync_interval, flags) : E_UNEXPECTED;
    }
    const bool armed = g_armed.load(std::memory_order_acquire);
    if (armed) {
        g_saw_independent_present.store(true, std::memory_order_release);
        before_present_guarded(self);
    }
    HRESULT hr = original ? original(self, sync_interval, flags) : E_UNEXPECTED;
    if (armed) after_present_guarded(self, hr);
    return hr;
}

HRESULT STDMETHODCALLTYPE present1_trampoline(IDXGISwapChain1* self, UINT sync_interval, UINT flags,
                                               const DXGI_PRESENT_PARAMETERS* params) {
    InFlightGuard guard;
    g_hit_counter.fetch_add(1, std::memory_order_acq_rel);
    auto* original = reinterpret_cast<Present1Fn>(g_orig_present1.load(std::memory_order_acquire));
    if (g_shutting_down.load(std::memory_order_acquire)) {
        return original ? original(self, sync_interval, flags, params) : E_UNEXPECTED;
    }
    const bool armed = g_armed.load(std::memory_order_acquire);
    auto* base = reinterpret_cast<IDXGISwapChain*>(self);
    if (armed) {
        g_saw_independent_present.store(true, std::memory_order_release);
        before_present_guarded(base);
    }
    HRESULT hr = original ? original(self, sync_interval, flags, params) : E_UNEXPECTED;
    if (armed) after_present_guarded(base, hr);
    return hr;
}

HRESULT STDMETHODCALLTYPE resize_buffers_trampoline(IDXGISwapChain* self, UINT buffer_count, UINT width,
                                                      UINT height, DXGI_FORMAT format, UINT flags) {
    InFlightGuard guard;
    g_hit_counter.fetch_add(1, std::memory_order_acq_rel);
    auto* original = reinterpret_cast<ResizeBuffersFn>(g_orig_resize_buffers.load(std::memory_order_acquire));
    if (g_shutting_down.load(std::memory_order_acquire)) {
        return original ? original(self, buffer_count, width, height, format, flags) : E_UNEXPECTED;
    }
    const bool armed = g_armed.load(std::memory_order_acquire);
    if (armed) resize_guarded(self, /*before=*/true);
    HRESULT hr = original ? original(self, buffer_count, width, height, format, flags) : E_UNEXPECTED;
    if (armed && SUCCEEDED(hr)) resize_guarded(self, /*before=*/false);
    return hr;
}

// The overlay has to draw on the queue the buffers present on. One queue per buffer (multi-GPU
// alternate-frame rendering) is not supported: drawing goes off instead of losing the device.
void present_queues_changed(IDXGISwapChain* chain, IUnknown* const* queues) {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(chain->GetDesc(&desc))) return;
    IUnknown* one = common_queue(queues, desc.BufferCount);
    ID3D12CommandQueue* queue = nullptr;
    if (one) one->QueryInterface(IID_ID3D12CommandQueue, reinterpret_cast<void**>(&queue));
    if (queue) {
        if (g_callbacks.on_present_queue)
            run_guarded("dx12_hook: present queue", [&] { g_callbacks.on_present_queue(chain, queue); });
        queue->Release();  // borrowed by the renderer, as from the creation hook
    } else {
        kt::log::warn("dx12_hook: ResizeBuffers1 gave the buffers different queues - drawing switched off");
        note_draw_failed(g_draw_latch.state("dx12_hook: per-buffer queues", [] { throw 0; }));
    }
}

// The same as ResizeBuffers for callers of the newer entry point: without it our back-buffer references
// make their resize fail with DXGI_ERROR_INVALID_CALL.
HRESULT STDMETHODCALLTYPE resize_buffers1_trampoline(IDXGISwapChain3* self, UINT buffer_count, UINT width,
                                                      UINT height, DXGI_FORMAT format, UINT flags,
                                                      const UINT* node_masks, IUnknown* const* queues) {
    InFlightGuard guard;
    g_hit_counter.fetch_add(1, std::memory_order_acq_rel);
    auto* original = reinterpret_cast<ResizeBuffers1Fn>(g_orig_resize_buffers1.load(std::memory_order_acquire));
    const bool armed = g_armed.load(std::memory_order_acquire) && !g_shutting_down.load(std::memory_order_acquire);
    auto* base = reinterpret_cast<IDXGISwapChain*>(self);
    if (armed) resize_guarded(base, /*before=*/true);
    HRESULT hr = original ? original(self, buffer_count, width, height, format, flags, node_masks, queues)
                           : E_UNEXPECTED;
    if (armed && SUCCEEDED(hr)) {
        if (queues) present_queues_changed(base, queues);
        resize_guarded(base, /*before=*/false);
    }
    return hr;
}

// RAII cleanup for install()'s dummy objects. destroy() is idempotent and callable explicitly
// (install() calls it deliberately before arming, so teardown is provably complete before any
// trampoline can reach `callbacks`) as well as implicitly via the destructor on every early-return
// failure path.
struct DummyRig {
    HWND hwnd = nullptr;
    // DXGI refuses a second swap chain bound to the same HWND while the first is still alive
    // ("multiple swap chains cannot be associated with one window"), so the self-test's second
    // CreateSwapChainForHwnd call targets its own throwaway window instead of reusing `hwnd`.
    HWND hwnd2 = nullptr;
    ID3D12Device* device = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    IDXGIFactory4* factory = nullptr;
    IDXGISwapChain1* swap_chain1 = nullptr;
    IDXGISwapChain1* swap_chain2 = nullptr;

    void destroy() {
        if (swap_chain2) { swap_chain2->Release(); swap_chain2 = nullptr; }
        if (swap_chain1) { swap_chain1->Release(); swap_chain1 = nullptr; }
        if (queue) { queue->Release(); queue = nullptr; }
        if (device) { device->Release(); device = nullptr; }
        if (factory) { factory->Release(); factory = nullptr; }
        if (hwnd2) { DestroyWindow(hwnd2); hwnd2 = nullptr; }
        if (hwnd) { DestroyWindow(hwnd); hwnd = nullptr; }
    }
    ~DummyRig() { destroy(); }
};

}  // namespace

std::uintptr_t patch_slot(std::uintptr_t* vtable, std::size_t slot, std::uintptr_t new_value, bool& ok) {
    std::uintptr_t original = 0;
    ok = virtual_protect_patch(vtable + slot, new_value, original);
    return original;
}

bool restore_slot_if_ours(const PatchedSlot& patched) {
    if (!patched.vtable) return false;
    std::uintptr_t* slot_ptr = patched.vtable + patched.slot;
    std::uintptr_t observed = 0;
    if (compare_and_swap_slot(slot_ptr, patched.our_trampoline, patched.original, observed)) return true;
    kt::log::warn("dx12_hook: refused to restore vtable slot " + std::to_string(patched.slot) +
                  " - live value " + to_hex(observed) + " is no longer our trampoline " +
                  to_hex(patched.our_trampoline) + " (another module chained on top of us); leaving it installed");
    return false;
}

bool restore_all_if_ours(std::vector<PatchedSlot>& slots) {
    bool all_ok = true;
    std::vector<PatchedSlot> remaining;
    remaining.reserve(slots.size());
    for (auto it = slots.rbegin(); it != slots.rend(); ++it) {
        if (restore_slot_if_ours(*it)) continue;
        all_ok = false;
        remaining.push_back(*it);
    }
    slots = std::move(remaining);
    return all_ok;
}

void rollback(const std::vector<PatchedSlot>& patched) {
    for (const auto& p : patched) {
        if (!p.vtable) continue;
        if (restore_slot_if_ours(p)) continue;
        // Exceedingly rare: install()'s self-test runs real DXGI calls (the dummy's second
        // CreateSwapChainForHwnd, the dummy Present(0,0)) in the window between patching this slot
        // and rolling it back, and another module could have chained on top of us during that
        // narrow window. We cannot force the slot back without clobbering that module's hook, and
        // must not try. There is nothing unsafe left to do here, though: `armed` is never set when
        // rollback() runs (install() is failing in every path that calls it), so even if that other
        // module's chain still calls through to what it captured as "original" (our trampoline),
        // our trampoline just forwards to the real original it captured - it never invokes
        // `callbacks`, which is exactly what a failed install() must guarantee.
        kt::log::error("dx12_hook: rollback() could not restore vtable slot " + std::to_string(p.slot) +
                        " (see source comment: left in place, inert, un-armed)");
    }
}

bool install(const HookCallbacks& callbacks, std::string& why) {
    if (g_installed.load(std::memory_order_acquire)) {
        why = "already installed";
        return false;
    }

    g_callbacks = callbacks;
    g_saw_independent_present.store(false, std::memory_order_release);
    g_saw_independent_swap_chain_creation.store(false, std::memory_order_release);
    g_shutting_down.store(false, std::memory_order_release);
    g_armed.store(false, std::memory_order_release);

    DummyRig rig;
    std::vector<PatchedSlot> patched;

    rig.hwnd = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 2, 2, nullptr, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (!rig.hwnd) {
        why = "failed to create hidden dummy window";
        return false;
    }
    rig.hwnd2 = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 2, 2, nullptr, nullptr,
                                 GetModuleHandleW(nullptr), nullptr);
    if (!rig.hwnd2) {
        why = "failed to create second hidden dummy window for the self-test";
        return false;
    }

    HRESULT hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device,
                                    reinterpret_cast<void**>(&rig.device));
    if (FAILED(hr)) {
        why = "D3D12CreateDevice failed on the dummy install-time device";
        return false;
    }

    D3D12_COMMAND_QUEUE_DESC queue_desc{};
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    hr = rig.device->CreateCommandQueue(&queue_desc, IID_ID3D12CommandQueue, reinterpret_cast<void**>(&rig.queue));
    if (FAILED(hr)) {
        why = "ID3D12Device::CreateCommandQueue failed on the dummy install-time queue";
        return false;
    }

    hr = CreateDXGIFactory2(0, IID_IDXGIFactory4, reinterpret_cast<void**>(&rig.factory));
    if (FAILED(hr)) {
        why = "CreateDXGIFactory2 failed for the dummy install-time factory";
        return false;
    }
    IDXGIFactory2* factory2 = rig.factory;  // IDXGIFactory4 IS-A IDXGIFactory2; same vtable slot 15.

    DXGI_SWAP_CHAIN_DESC1 desc1{};
    desc1.Width = 2;
    desc1.Height = 2;
    desc1.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc1.SampleDesc.Count = 1;
    desc1.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc1.BufferCount = 2;
    desc1.Scaling = DXGI_SCALING_STRETCH;
    desc1.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc1.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;

    hr = factory2->CreateSwapChainForHwnd(rig.queue, rig.hwnd, &desc1, nullptr, nullptr, &rig.swap_chain1);
    if (FAILED(hr)) {
        why = "CreateSwapChainForHwnd failed for the dummy install-time swap chain";
        return false;
    }

    // Patch, in this exact order, pushing each onto `patched` only once it has actually succeeded,
    // so a partial failure below can roll back exactly what was done so far.
    auto try_patch = [&](void* com_object, std::size_t slot, std::uintptr_t trampoline,
                          std::atomic<std::uintptr_t>& orig_storage, const char* what) -> bool {
        std::uintptr_t* vt = vtable_of(com_object);
        // Final-audit fix (Minor): publish a forwarding target BEFORE the slot is actually
        // patched below, not after. Before this fix, orig_storage was only written once
        // virtual_protect_patch() had already swapped the slot to our trampoline - any call
        // through that slot landing in the gap between the swap and this store would see
        // orig_storage's stale default (0) and forward to nothing (present_trampoline's
        // E_UNEXPECTED path). Nothing can legitimately call through our trampoline before the
        // slot is swapped to point at it, so this pre-store is always safe; the store below (with
        // virtual_protect_patch's own authoritative return value) overwrites it immediately after
        // the real patch, so a stale pre-read self-corrects at once if it ever mattered.
        orig_storage.store(vt[slot], std::memory_order_release);
        std::uintptr_t original = 0;
        if (!virtual_protect_patch(vt + slot, trampoline, original)) {
            why = std::string("failed to patch vtable slot for ") + what;
            rollback(patched);
            return false;
        }
        orig_storage.store(original, std::memory_order_release);
        patched.push_back(PatchedSlot{vt, slot, original, trampoline});
        return true;
    };

    if (!try_patch(factory2, 15, reinterpret_cast<std::uintptr_t>(&create_swap_chain_for_hwnd_trampoline),
                   g_orig_create_swap_chain, "IDXGIFactory2::CreateSwapChainForHwnd"))
        return false;
    // Finding I2: same factory COM object, base IDXGIFactory vtable slot 10 - IDXGIFactory4 (what
    // `factory2`/`rig.factory` actually is) IS-A IDXGIFactory, so this patches the one shared
    // vtable's slot 10, same as slot 15 above patches that same vtable's slot 15.
    if (!try_patch(factory2, 10, reinterpret_cast<std::uintptr_t>(&create_swap_chain_trampoline),
                   g_orig_create_swap_chain_legacy, "IDXGIFactory::CreateSwapChain"))
        return false;
    if (!try_patch(rig.swap_chain1, 8, reinterpret_cast<std::uintptr_t>(&present_trampoline), g_orig_present,
                   "IDXGISwapChain::Present"))
        return false;
    if (!try_patch(rig.swap_chain1, 22, reinterpret_cast<std::uintptr_t>(&present1_trampoline), g_orig_present1,
                   "IDXGISwapChain1::Present1"))
        return false;
    if (!try_patch(rig.swap_chain1, 13, reinterpret_cast<std::uintptr_t>(&resize_buffers_trampoline),
                   g_orig_resize_buffers, "IDXGISwapChain::ResizeBuffers"))
        return false;
    IDXGISwapChain3* dummy3 = nullptr;
    if (FAILED(rig.swap_chain1->QueryInterface(IID_IDXGISwapChain3, reinterpret_cast<void**>(&dummy3))) || !dummy3) {
        why = "the dummy swap chain has no IDXGISwapChain3";
        rollback(patched);
        return false;
    }
    const bool resize1_patched =
        try_patch(dummy3, 39, reinterpret_cast<std::uintptr_t>(&resize_buffers1_trampoline), g_orig_resize_buffers1,
                  "IDXGISwapChain3::ResizeBuffers1");
    dummy3->Release();
    if (!resize1_patched) return false;
    if (!try_patch(rig.queue, 10, reinterpret_cast<std::uintptr_t>(&execute_command_lists_trampoline),
                   g_orig_execute_command_lists, "ID3D12CommandQueue::ExecuteCommandLists"))
        return false;

    // Self-test: exercise the just-installed trampolines against the same dummy objects. This
    // proves the patch mechanics are correct; it does NOT prove the vtable-sharing hypothesis
    // (that is Task 7's job, against real, independent instances the game creates). No pointer
    // identity is compared anywhere here - only the unconditional hit counter, reset immediately
    // before each call and checked immediately after. The second swap chain targets hwnd2 (not
    // hwnd): DXGI refuses two swap chains on the same live window.
    g_hit_counter.store(0, std::memory_order_release);
    hr = factory2->CreateSwapChainForHwnd(rig.queue, rig.hwnd2, &desc1, nullptr, nullptr, &rig.swap_chain2);
    if (g_hit_counter.load(std::memory_order_acquire) == 0) {
        why = "install self-test failed: CreateSwapChainForHwnd trampoline was not observed";
        rollback(patched);
        return false;
    }
    if (FAILED(hr)) {
        why = "install self-test's second CreateSwapChainForHwnd call failed";
        rollback(patched);
        return false;
    }

    g_hit_counter.store(0, std::memory_order_release);
    rig.swap_chain1->Present(0, 0);
    if (g_hit_counter.load(std::memory_order_acquire) == 0) {
        why = "install self-test failed: Present trampoline was not observed";
        rollback(patched);
        return false;
    }

    // Everything checked out: commit the patched-slot bookkeeping, then explicitly tear down the
    // dummy objects (not merely rely on DummyRig's destructor firing after we return), and only
    // then arm the hook - strictly after the self-test and dummy teardown are both complete, so no
    // trampoline can ever reach `callbacks` with anything related to the dummies.
    g_patched_slots = std::move(patched);
    g_installed.store(true, std::memory_order_release);
    rig.destroy();
    g_armed.store(true, std::memory_order_release);
    why.clear();
    return true;
}

ID3D12CommandQueue* pick_queue(const std::uintptr_t* words, std::size_t word_count,
                               ID3D12CommandQueue* const* seen, std::size_t seen_count) {
    ID3D12CommandQueue* found = nullptr;
    for (std::size_t w = 0; w < word_count; ++w)
        for (std::size_t q = 0; q < seen_count; ++q) {
            if (!seen[q] || words[w] != reinterpret_cast<std::uintptr_t>(seen[q])) continue;
            if (found && found != seen[q]) return nullptr;
            found = seen[q];
        }
    return found;
}

IUnknown* common_queue(IUnknown* const* queues, std::size_t count) {
    if (!queues || !count) return nullptr;
    for (std::size_t i = 1; i < count; ++i)
        if (queues[i] != queues[0]) return nullptr;
    return queues[0];
}

ID3D12CommandQueue* find_queue_of_swap_chain(IDXGISwapChain* swap_chain) {
    if (!swap_chain) return nullptr;
    ID3D12CommandQueue* seen[16];
    std::size_t seen_count = 0;
    for (auto& slot : g_seen_queues)
        if (ID3D12CommandQueue* queue = slot.load(std::memory_order_acquire)) seen[seen_count++] = queue;
    if (!seen_count) return nullptr;
    // The object's size is unknown: read it in small pieces and stop at the first unreadable one.
    std::uintptr_t words[512];
    std::size_t word_count = 0;
    const auto* base = reinterpret_cast<const unsigned char*>(swap_chain);
    while (word_count < 512) {
        SIZE_T got = 0;
        if (!ReadProcessMemory(GetCurrentProcess(), base + word_count * sizeof(std::uintptr_t), words + word_count,
                               32 * sizeof(std::uintptr_t), &got) || got != 32 * sizeof(std::uintptr_t))
            break;
        word_count += 32;
    }
    ID3D12CommandQueue* queue = pick_queue(words, word_count, seen, seen_count);
    if (!queue) return nullptr;
    // The scan may run past the object into a neighbouring allocation: at least require one device.
    ID3D12Device* queue_device = nullptr;
    ID3D12Device* chain_device = nullptr;
    const bool same = SUCCEEDED(queue->GetDevice(IID_ID3D12Device, reinterpret_cast<void**>(&queue_device))) &&
                      SUCCEEDED(swap_chain->GetDevice(IID_ID3D12Device, reinterpret_cast<void**>(&chain_device))) &&
                      queue_device == chain_device;
    if (queue_device) queue_device->Release();
    if (chain_device) chain_device->Release();
    return same ? queue : nullptr;
}

bool remove() {
    // Once remove() has been called at all, stop invoking callbacks even for slots we fail to
    // restore below (the caller is tearing down; see dx12_hook.hpp's shutdown precondition).
    g_armed.store(false, std::memory_order_release);
    const bool all_ok = restore_all_if_ours(g_patched_slots);
    if (all_ok) g_installed.store(false, std::memory_order_release);
    return all_ok;
}

bool is_installed() { return g_installed.load(std::memory_order_acquire); }

void begin_shutdown() { g_shutting_down.store(true, std::memory_order_release); }

bool wait_for_quiescence(std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (g_in_flight.load(std::memory_order_acquire) != 0) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        Sleep(1);  // yields - never a hard busy-loop burning a core
    }
    return true;
}

bool saw_independent_present() { return g_saw_independent_present.load(std::memory_order_acquire); }

bool saw_independent_swap_chain_creation() {
    return g_saw_independent_swap_chain_creation.load(std::memory_order_acquire);
}

}  // namespace kt::render
