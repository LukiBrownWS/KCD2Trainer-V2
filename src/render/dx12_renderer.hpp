// Dx12Renderer: the real IRenderer backend, built on top of Task 2's kt::render:: vtable hook
// (dx12_hook.hpp). This file owns every D3D12/ImGui resource the trainer's overlay needs - the
// hook module itself touches none of that, it only tells us when a swap chain was created, when a
// Present is about to happen, and when one just did (with the real HRESULT).
//
// Device/swap-chain identity tracking (the "synchronous device-lost recovery" global constraint):
// `current_swap_chain_` is the swap-chain pointer this renderer is currently initialized against,
// compared by identity against every on_before_present() call. A mismatch - which covers both "the
// very first real Present we ever see" (current_swap_chain_ starts null) and "the game recreated
// its device after a loss" (current_swap_chain_ was cleared by a prior on_present's device-removed
// branch) - triggers a synchronous reinit right there, on the same call, same thread: never a
// retry loop, never a background thread. See handle_before_present()/handle_present() below.
//
// Test seam: production code (do_install(), reinit_gpu_resources(), release_gpu_resources(),
// get_back_buffer_size(), draw_frame()) talks to kt::render::install() and real D3D12/ImGui calls.
// A host test without a GPU/game cannot exercise any of that, so every one of those is a protected
// virtual; tests/native/test_dx12_renderer.cpp's FakeDx12Renderer overrides them to fake/no-op
// versions and drives the *same* identity-tracking state machine (handle_create_swap_chain/
// handle_before_present/handle_present, reinit_count_, status_) through simulate_* helpers that
// call those handlers directly instead of going through a real kt::render-installed hook.
#pragma once

#include "render/input_toggle.hpp"
#include "render/renderer.hpp"

#include <string>
#include <unordered_map>
#include <vector>

#include <d3d12.h>
#include <dxgi1_4.h>
#include <windows.h>

struct ImGui_ImplDX12_InitInfo;

namespace kt {

class Dx12Renderer : public IRenderer {
public:
    Dx12Renderer();
    ~Dx12Renderer() override;

    Dx12Renderer(const Dx12Renderer&) = delete;
    Dx12Renderer& operator=(const Dx12Renderer&) = delete;

    RendererStatus status() const override;
    std::string unavailable_reason() const override;

    // Installs the D3D12/DXGI hook (kt::render::install, via do_install()) and wires this
    // instance's handlers to its callbacks. Called once from InitializeTrainer (Task 7's job);
    // this method does not retry on failure - that policy belongs to the caller, not here.
    bool try_install();

    // Explicit-unload teardown only (see src/dll/entry.cpp's DLL_PROCESS_DETACH): quiescent removal
    // of the win32 input subclass and the D3D12/DXGI hook, nothing else. It never calls
    // release_gpu_resources(), wait_for_gpu_idle() or any ImGui shutdown, because those are what
    // deadlock under the loader lock during FreeLibrary. Leaves GPU/ImGui state allocated.
    void shutdown_hooks_only();

    // Test-only, but kept on the real class (not just the fake) because the state machine that
    // increments it - the reinit branch inside handle_before_present() - lives here, in production
    // code; a fake override would only be testing itself.
    int reinit_count_for_test() const { return reinit_count_; }

    // Test-only. Same reasoning as reinit_count_for_test(): the counting itself (not the real
    // D3D12 Release()/GetBuffer()/CreateRenderTargetView() calls, which stay behind the protected
    // virtual seam below) lives in handle_before_present()/handle_resize_buffers(), in production
    // code shared with FakeDx12Renderer's simulate_* helpers.
    // held_buffer_refs_for_test(): how many back-buffer ID3D12Resource COM references this renderer
    // currently holds - must reach 0 before a resize's `before=true` handling returns (correction
    // point 4: any outstanding reference makes the game's own ResizeBuffers call fail).
    unsigned int held_buffer_refs_for_test() const { return held_buffer_refs_; }
    // rtv_count_for_test(): the RTV heap's current logical size (0 while a resize is between its
    // before=true and before=false handling; the new buffer count once before=false completes).
    unsigned int rtv_count_for_test() const { return rtv_count_; }

protected:
    // ---- test seam: real D3D12/ImGui work, overridden by FakeDx12Renderer in tests ----

    // Installs the hook and registers this instance's static trampolines with it. Real
    // implementation calls kt::render::install(); FakeDx12Renderer's override returns a canned
    // result instead, so tests never touch real DXGI/D3D12.
    virtual bool do_install(std::string& why);

    // Removes the hook this instance installed, if any. Real implementation calls
    // kt::render::remove(); overridden to a no-op in tests.
    virtual void do_remove();

    // (Re)builds every GPU/ImGui resource for the given hwnd/queue/swap-chain triple (the one
    // captured by the most recent on_create_swap_chain for this swap chain). Returns false (with
    // `why` set) on any failure. Called synchronously from handle_before_present() whenever the
    // swap-chain identity changes - never from a background thread.
    virtual bool reinit_gpu_resources(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain,
                                       std::string& why);

    // Releases every GPU/ImGui resource this renderer holds (idempotent). Called before a reinit
    // and on device-removed.
    virtual void release_gpu_resources();

    // Reads the current back-buffer width/height for `swap_chain`. Returns false if it could not
    // be determined (treated the same as a zero size: skip drawing, do not divide by zero).
    virtual bool get_back_buffer_size(IDXGISwapChain* swap_chain, UINT& width, UINT& height) const;

    // Re-queries `swap_chain`'s current buffer count/width/height (real implementation: QueryInterface
    // to IDXGISwapChain1 + GetDesc1). Used both to seed held_buffer_refs_/rtv_count_ right after a
    // normal (non-resize) reinit, and - more importantly - inside handle_resize_buffers(before=false)
    // to independently verify the real ResizeBuffers call actually took effect: HookCallbacks::
    // on_resize_buffers carries no HRESULT, so this is this renderer's only way to detect "asked to
    // handle a resize that didn't actually happen" rather than blindly assuming success. Returns
    // false (or a zero count/width/height) on failure - FakeDx12Renderer's override stands in for
    // GetDesc1's result in tests.
    virtual bool get_swap_chain_buffer_desc(IDXGISwapChain* swap_chain, UINT& count, UINT& width,
                                             UINT& height) const;

    // Releases every back-buffer ID3D12Resource COM reference this renderer holds (Reset()/Release(),
    // not merely marking an RTV heap slot free) - what handle_resize_buffers(before=true) calls
    // before the real, wrapped ResizeBuffers runs, so that call does not fail with
    // DXGI_ERROR_INVALID_CALL because of a reference the game doesn't know about. Does not touch
    // rtv_heap_/command_allocators_/fence_ - those are only resized in recreate_back_buffer_resources()
    // if the buffer count actually changes. No-op override in tests (no real D3D12 object exists).
    virtual void release_back_buffer_resources();

    // Recreates back-buffer resources/RTVs for `new_count` buffers (what handle_resize_buffers
    // (before=false) calls once get_swap_chain_buffer_desc() has confirmed the resize actually took
    // effect): destroys and recreates the RTV descriptor heap itself when new_count differs from the
    // heap's current capacity (a D3D12 descriptor heap's NumDescriptors is fixed at creation time, so
    // a changed buffer count cannot be handled by re-populating the old heap), then GetBuffer()/
    // CreateRenderTargetView() for every new index, then resizes command_allocators_ and
    // frame_fence_values_ to match (a stale fence value from before the resize must never be waited
    // on against a resized/recreated fence-index array). Returns false (with `why` set) on failure.
    virtual bool recreate_back_buffer_resources(IDXGISwapChain* swap_chain, UINT new_count, std::string& why);

    // Builds and submits one ImGui frame into `swap_chain`'s current back buffer, on this
    // renderer's own command list, submitted to the captured queue. Only called when the back
    // buffer is known to be non-zero-sized and gpu resources are initialized.
    virtual void draw_frame(IDXGISwapChain* swap_chain);

    // ---- the actual state machine; shared by production and FakeDx12Renderer's simulate_* ----

    // Real HookCallbacks::on_create_swap_chain target: records (hwnd, queue, swap_chain) for
    // handle_before_present() to find once Present is next called on this swap chain.
    void handle_create_swap_chain(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain);

    // Real HookCallbacks::on_before_present target: reinit-on-identity-change, then draw (unless
    // the back buffer is zero-sized).
    void handle_before_present(IDXGISwapChain* swap_chain);

    // Real HookCallbacks::on_present target: device-loss detection (clears current_swap_chain_ so
    // the next on_before_present call, necessarily against a new pointer, re-triggers init) and the
    // Active/frame_count_ bookkeeping for a frame that was actually submitted this call.
    void handle_present(IDXGISwapChain* swap_chain, HRESULT hr);

    // Real HookCallbacks::on_resize_buffers target. `before=true`: wait for the GPU to be done with
    // every back buffer, then release every held back-buffer COM reference (not just its RTV heap
    // slot) - runs before the real, wrapped ResizeBuffers call. `before=false`: independently verify
    // (via get_swap_chain_buffer_desc(), since the callback itself carries no HRESULT) that the
    // resize actually took effect before recreating anything for the new size; on a count change,
    // the RTV heap is destroyed and recreated at the new size, not merely re-populated.
    void handle_resize_buffers(IDXGISwapChain* swap_chain, bool before);

    void set_status(RendererStatus status, std::string reason);

    int reinit_count_ = 0;
    unsigned long long frame_count_ = 0;
    // See held_buffer_refs_for_test()/rtv_count_for_test() above.
    unsigned int held_buffer_refs_ = 0;
    unsigned int rtv_count_ = 0;

private:
    struct PendingSwapChain {
        HWND hwnd = nullptr;
        ID3D12CommandQueue* queue = nullptr;
        IDXGISwapChain1* swap_chain1 = nullptr;
    };

    static void trampoline_on_create_swap_chain(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain);
    static void trampoline_on_before_present(IDXGISwapChain* swap_chain);
    static void trampoline_on_present(IDXGISwapChain* swap_chain, HRESULT hr);
    static void trampoline_on_resize_buffers(IDXGISwapChain* swap_chain, bool before);

    // ImGui_ImplDX12_InitInfo::SrvDescriptorAllocFn/FreeFn targets - this renderer's SRV heap holds
    // exactly one descriptor (the ImGui font atlas), so allocation is just "hand back the heap's
    // only slot."
    static void srv_alloc(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* out_cpu,
                           D3D12_GPU_DESCRIPTOR_HANDLE* out_gpu);
    static void srv_free(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu,
                          D3D12_GPU_DESCRIPTOR_HANDLE gpu);

    D3D12_CPU_DESCRIPTOR_HANDLE rtv_handle_for(UINT buffer_index) const;
    void wait_for_gpu_idle();
    // Blocks (bounded, same fence/event as wait_for_gpu_idle()) until the GPU has reached the
    // fence value that was last recorded for back-buffer index `index` - i.e. until the commands
    // previously recorded into that index's own command allocator have finished executing. Must
    // be called before Reset()-ing that allocator: resetting a command allocator while the GPU may
    // still be executing commands recorded into it is illegal per the D3D12 contract. A no-op if
    // that index was never submitted yet (recorded value is 0, which the fence has trivially
    // already reached).
    void wait_for_frame_fence(UINT index);

    static Dx12Renderer* s_active;

    RendererStatus status_ = RendererStatus::NotImplemented;
    std::string unavailable_reason_ = "native D3D12 Present-hook renderer not yet installed";
    bool install_succeeded_ = false;

    IDXGISwapChain* current_swap_chain_ = nullptr;
    std::unordered_map<void*, PendingSwapChain> pending_swap_chains_;
    bool frame_submitted_this_call_ = false;

    // ---- real GPU/ImGui state (never touched by FakeDx12Renderer's overrides) ----
    bool gpu_initialized_ = false;
    ID3D12Device* device_ = nullptr;
    ID3D12CommandQueue* queue_ = nullptr;      // borrowed - the hook's own contract, never Release()d
    HWND hwnd_ = nullptr;
    UINT buffer_count_ = 0;
    UINT rtv_descriptor_size_ = 0;
    ID3D12DescriptorHeap* rtv_heap_ = nullptr;
    ID3D12DescriptorHeap* srv_heap_ = nullptr;
    std::vector<ID3D12Resource*> back_buffers_;
    std::vector<ID3D12CommandAllocator*> command_allocators_;
    ID3D12GraphicsCommandList* command_list_ = nullptr;
    ID3D12Fence* fence_ = nullptr;
    UINT64 fence_value_ = 0;
    HANDLE fence_event_ = nullptr;
    // frame_fence_values_[i]: the fence value the GPU must reach before back-buffer index i's
    // command allocator can be Reset() again (the value signaled by the submission that last used
    // it). Sized to buffer_count_ in reinit_gpu_resources(); 0 means "never submitted yet."
    std::vector<UINT64> frame_fence_values_;
    bool imgui_initialized_ = false;

    // Drives the WndProc subclass (src/render/win32_input.hpp) installed against hwnd_ once it is
    // known (reinit_gpu_resources(), right after ImGui_ImplWin32_Init succeeds). Owned here (not by
    // win32_input.cpp) because its lifetime must outlive the subclass for as long as it is
    // installed, and must never be destroyed before remove_win32_input() runs in the destructor.
    kt::render::MenuToggle menu_toggle_;
};

}  // namespace kt
