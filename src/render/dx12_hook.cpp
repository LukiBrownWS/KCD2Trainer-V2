#include "render/dx12_hook.hpp"

#include <atomic>
#include <cstdio>

// This module does not depend on kt::core::log (see dx12_hook.hpp: "consumes nothing from
// earlier tasks") so it logs chain-safety refusals with a plain stderr write instead.
namespace {
void log_warn(const char* msg) { std::fprintf(stderr, "[kt::render::dx12_hook] %s\n", msg); }
}  // namespace

namespace kt::render {

namespace {

// ---- low-level vtable patch primitive, shared by the public patch_slot() and install()'s own
// failure-detecting variant ----------------------------------------------------------------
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

// Reads a COM object's vtable pointer (the first machine word of any standard-layout COM object)
// as an array of raw, uintptr_t-sized function-pointer slots.
std::uintptr_t* vtable_of(void* com_object) { return *reinterpret_cast<std::uintptr_t**>(com_object); }

// ---- module state ---------------------------------------------------------------------------
std::atomic<bool> g_installed{false};
std::atomic<bool> g_shutting_down{false};
std::atomic<long> g_in_flight{0};
std::atomic<bool> g_saw_independent_instance{false};

HookCallbacks g_callbacks{};
std::vector<PatchedSlot> g_patched_slots;

std::atomic<std::uintptr_t> g_orig_create_swap_chain{0};
std::atomic<std::uintptr_t> g_orig_present{0};
std::atomic<std::uintptr_t> g_orig_present1{0};
std::atomic<std::uintptr_t> g_orig_resize_buffers{0};

// Identity of the throwaway objects created by install(), kept (as plain integers, never
// dereferenced after the objects are destroyed) so later trampoline calls can tell a real,
// independent instance apart from the dummy that was only ever used to read/patch the vtable.
std::atomic<std::uintptr_t> g_dummy_factory_ptr{0};
std::atomic<std::uintptr_t> g_dummy_swap_chain1_ptr{0};
std::atomic<std::uintptr_t> g_dummy_swap_chain2_ptr{0};

// Set by the trampolines themselves, read back by install()'s self-test right after it
// deliberately re-enters them on the dummy objects. Distinct from g_saw_independent_instance,
// which is reserved for a *non-dummy* instance (see dx12_hook.hpp).
std::atomic<bool> g_self_test_create_seen{false};
std::atomic<bool> g_self_test_present_seen{false};

bool is_known_dummy_factory(const void* p) {
    return p != nullptr && reinterpret_cast<std::uintptr_t>(p) == g_dummy_factory_ptr.load(std::memory_order_acquire);
}
bool is_known_dummy_swap_chain(const void* p) {
    if (!p) return false;
    const auto v = reinterpret_cast<std::uintptr_t>(p);
    return v == g_dummy_swap_chain1_ptr.load(std::memory_order_acquire) ||
           v == g_dummy_swap_chain2_ptr.load(std::memory_order_acquire);
}

struct InFlightGuard {
    InFlightGuard() { g_in_flight.fetch_add(1, std::memory_order_acq_rel); }
    ~InFlightGuard() { g_in_flight.fetch_sub(1, std::memory_order_acq_rel); }
};

// ---- trampoline function pointer types (must exactly match the vtable slot's real signature) --
using CreateSwapChainForHwndFn = HRESULT(STDMETHODCALLTYPE*)(
    IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*,
    IDXGIOutput*, IDXGISwapChain1**);
using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using ResizeBuffersFn =
    HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

// ---- trampolines ------------------------------------------------------------------------------
HRESULT STDMETHODCALLTYPE create_swap_chain_for_hwnd_trampoline(
    IDXGIFactory2* self, IUnknown* device, HWND hwnd, const DXGI_SWAP_CHAIN_DESC1* desc,
    const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreen_desc, IDXGIOutput* restrict_to_output,
    IDXGISwapChain1** swap_chain) {
    InFlightGuard guard;
    auto* original = reinterpret_cast<CreateSwapChainForHwndFn>(g_orig_create_swap_chain.load(std::memory_order_acquire));
    if (g_shutting_down.load(std::memory_order_acquire)) {
        return original ? original(self, device, hwnd, desc, fullscreen_desc, restrict_to_output, swap_chain)
                         : E_UNEXPECTED;
    }
    HRESULT hr = original ? original(self, device, hwnd, desc, fullscreen_desc, restrict_to_output, swap_chain)
                           : E_UNEXPECTED;
    if (is_known_dummy_factory(self)) {
        // install()'s own self-test re-entering the just-patched slot on the dummy factory: prove
        // the mechanics work without claiming this proves anything about the game's real objects.
        g_self_test_create_seen.store(true, std::memory_order_release);
        return hr;
    }
    if (SUCCEEDED(hr) && swap_chain && *swap_chain) {
        g_saw_independent_instance.store(true, std::memory_order_release);
        if (g_callbacks.on_create_swap_chain) {
            // DXGI/D3D12 contract: for a D3D12 swap chain, CreateSwapChainForHwnd's pDevice
            // parameter *is* the ID3D12CommandQueue the swap chain is bound to - not inferred.
            auto* queue = reinterpret_cast<ID3D12CommandQueue*>(device);
            g_callbacks.on_create_swap_chain(hwnd, queue, *swap_chain);
        }
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE present_trampoline(IDXGISwapChain* self, UINT sync_interval, UINT flags) {
    InFlightGuard guard;
    auto* original = reinterpret_cast<PresentFn>(g_orig_present.load(std::memory_order_acquire));
    if (g_shutting_down.load(std::memory_order_acquire)) {
        return original ? original(self, sync_interval, flags) : E_UNEXPECTED;
    }
    HRESULT hr = original ? original(self, sync_interval, flags) : E_UNEXPECTED;
    if (is_known_dummy_swap_chain(self)) {
        g_self_test_present_seen.store(true, std::memory_order_release);
        return hr;
    }
    g_saw_independent_instance.store(true, std::memory_order_release);
    if (g_callbacks.on_present) g_callbacks.on_present(self, hr);
    return hr;
}

HRESULT STDMETHODCALLTYPE present1_trampoline(IDXGISwapChain1* self, UINT sync_interval, UINT flags,
                                               const DXGI_PRESENT_PARAMETERS* params) {
    InFlightGuard guard;
    auto* original = reinterpret_cast<Present1Fn>(g_orig_present1.load(std::memory_order_acquire));
    if (g_shutting_down.load(std::memory_order_acquire)) {
        return original ? original(self, sync_interval, flags, params) : E_UNEXPECTED;
    }
    HRESULT hr = original ? original(self, sync_interval, flags, params) : E_UNEXPECTED;
    if (is_known_dummy_swap_chain(self)) return hr;  // Present1 is not exercised by the self-test
    g_saw_independent_instance.store(true, std::memory_order_release);
    if (g_callbacks.on_present) g_callbacks.on_present(reinterpret_cast<IDXGISwapChain*>(self), hr);
    return hr;
}

HRESULT STDMETHODCALLTYPE resize_buffers_trampoline(IDXGISwapChain* self, UINT buffer_count, UINT width,
                                                      UINT height, DXGI_FORMAT format, UINT flags) {
    InFlightGuard guard;
    auto* original = reinterpret_cast<ResizeBuffersFn>(g_orig_resize_buffers.load(std::memory_order_acquire));
    if (g_shutting_down.load(std::memory_order_acquire)) {
        return original ? original(self, buffer_count, width, height, format, flags) : E_UNEXPECTED;
    }
    const bool dummy = is_known_dummy_swap_chain(self);
    if (!dummy && g_callbacks.on_resize_buffers) g_callbacks.on_resize_buffers(self, /*before=*/true);
    HRESULT hr = original ? original(self, buffer_count, width, height, format, flags) : E_UNEXPECTED;
    if (!dummy && SUCCEEDED(hr) && g_callbacks.on_resize_buffers) g_callbacks.on_resize_buffers(self, /*before=*/false);
    return hr;
}

// RAII cleanup for install()'s dummy objects, used on every exit path (success and failure).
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

    ~DummyRig() {
        if (swap_chain2) swap_chain2->Release();
        if (swap_chain1) swap_chain1->Release();
        if (queue) queue->Release();
        if (device) device->Release();
        if (factory) factory->Release();
        if (hwnd2) DestroyWindow(hwnd2);
        if (hwnd) DestroyWindow(hwnd);
    }
};

}  // namespace

std::uintptr_t patch_slot(std::uintptr_t* vtable, std::size_t slot, std::uintptr_t new_value) {
    std::uintptr_t original = 0;
    virtual_protect_patch(vtable + slot, new_value, original);
    return original;
}

bool restore_slot_if_ours(const PatchedSlot& patched) {
    if (!patched.vtable) return false;
    std::uintptr_t* slot_ptr = patched.vtable + patched.slot;
    if (*slot_ptr != patched.our_trampoline) return false;  // another module chained on top of us
    std::uintptr_t ignored = 0;
    return virtual_protect_patch(slot_ptr, patched.original, ignored);
}

void rollback(const std::vector<PatchedSlot>& patched) {
    for (const auto& p : patched) {
        if (!p.vtable) continue;
        std::uintptr_t ignored = 0;
        virtual_protect_patch(p.vtable + p.slot, p.original, ignored);
    }
}

bool install(const HookCallbacks& callbacks, std::string& why) {
    if (g_installed.load(std::memory_order_acquire)) {
        why = "already installed";
        return false;
    }

    g_callbacks = callbacks;
    g_saw_independent_instance.store(false, std::memory_order_release);
    g_shutting_down.store(false, std::memory_order_release);
    g_self_test_create_seen.store(false, std::memory_order_release);
    g_self_test_present_seen.store(false, std::memory_order_release);
    g_dummy_factory_ptr.store(0, std::memory_order_release);
    g_dummy_swap_chain1_ptr.store(0, std::memory_order_release);
    g_dummy_swap_chain2_ptr.store(0, std::memory_order_release);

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
    g_dummy_factory_ptr.store(reinterpret_cast<std::uintptr_t>(factory2), std::memory_order_release);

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
    g_dummy_swap_chain1_ptr.store(reinterpret_cast<std::uintptr_t>(rig.swap_chain1), std::memory_order_release);

    // Patch, in this exact order, pushing each onto `patched` only once it has actually succeeded,
    // so a partial failure below can roll back exactly what was done so far.
    auto try_patch = [&](void* com_object, std::size_t slot, std::uintptr_t trampoline,
                          std::atomic<std::uintptr_t>& orig_storage, const char* what) -> bool {
        std::uintptr_t* vt = vtable_of(com_object);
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
    if (!try_patch(rig.swap_chain1, 8, reinterpret_cast<std::uintptr_t>(&present_trampoline), g_orig_present,
                   "IDXGISwapChain::Present"))
        return false;
    if (!try_patch(rig.swap_chain1, 22, reinterpret_cast<std::uintptr_t>(&present1_trampoline), g_orig_present1,
                   "IDXGISwapChain1::Present1"))
        return false;
    if (!try_patch(rig.swap_chain1, 13, reinterpret_cast<std::uintptr_t>(&resize_buffers_trampoline),
                   g_orig_resize_buffers, "IDXGISwapChain::ResizeBuffers"))
        return false;

    // Self-test: exercise the just-installed trampolines against the same dummy objects. This
    // proves the patch mechanics are correct; it does NOT prove the vtable-sharing hypothesis
    // (that is Task 7's job, against real, independent instances the game creates). The second
    // swap chain targets hwnd2 (not hwnd): DXGI refuses two swap chains on the same live window.
    hr = factory2->CreateSwapChainForHwnd(rig.queue, rig.hwnd2, &desc1, nullptr, nullptr, &rig.swap_chain2);
    if (!g_self_test_create_seen.load(std::memory_order_acquire)) {
        why = "install self-test failed: CreateSwapChainForHwnd trampoline was not observed";
        rollback(patched);
        return false;
    }
    if (FAILED(hr)) {
        why = "install self-test's second CreateSwapChainForHwnd call failed";
        rollback(patched);
        return false;
    }
    g_dummy_swap_chain2_ptr.store(reinterpret_cast<std::uintptr_t>(rig.swap_chain2), std::memory_order_release);

    rig.swap_chain1->Present(0, 0);
    if (!g_self_test_present_seen.load(std::memory_order_acquire)) {
        why = "install self-test failed: Present trampoline was not observed";
        rollback(patched);
        return false;
    }

    // Everything checked out: the four vtable patches persist (DummyRig's destructor below only
    // destroys the throwaway *objects*, not the shared vtables they point into).
    g_patched_slots = std::move(patched);
    g_installed.store(true, std::memory_order_release);
    why.clear();
    return true;
}

bool remove() {
    bool all_ok = true;
    std::vector<PatchedSlot> remaining;
    remaining.reserve(g_patched_slots.size());
    for (auto it = g_patched_slots.rbegin(); it != g_patched_slots.rend(); ++it) {
        if (restore_slot_if_ours(*it)) continue;
        all_ok = false;
        remaining.push_back(*it);
        log_warn("remove() refused to restore a vtable slot: its live value is no longer our "
                 "trampoline (another overlay chained on top of us); leaving it installed");
    }
    g_patched_slots = std::move(remaining);
    if (all_ok) g_installed.store(false, std::memory_order_release);
    return all_ok;
}

bool is_installed() { return g_installed.load(std::memory_order_acquire); }

bool saw_independent_instance() { return g_saw_independent_instance.load(std::memory_order_acquire); }

}  // namespace kt::render
