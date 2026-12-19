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

    // Test-only, but kept on the real class (not just the fake) because the state machine that
    // increments it - the reinit branch inside handle_before_present() - lives here, in production
    // code; a fake override would only be testing itself.
    int reinit_count_for_test() const { return reinit_count_; }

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

    void set_status(RendererStatus status, std::string reason);

    int reinit_count_ = 0;
    unsigned long long frame_count_ = 0;

private:
    struct PendingSwapChain {
        HWND hwnd = nullptr;
        ID3D12CommandQueue* queue = nullptr;
        IDXGISwapChain1* swap_chain1 = nullptr;
    };

    static void trampoline_on_create_swap_chain(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain);
    static void trampoline_on_before_present(IDXGISwapChain* swap_chain);
    static void trampoline_on_present(IDXGISwapChain* swap_chain, HRESULT hr);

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
};

}  // namespace kt
