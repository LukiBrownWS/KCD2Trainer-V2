#include "render/dx12_renderer.hpp"

#include "render/dx12_hook.hpp"
#include "render/proof_of_life.hpp"
#include "render/win32_input.hpp"

#include "core/log.hpp"

#include <chrono>
#include <cstdio>

#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx12.h>

namespace kt {

namespace {

std::string hresult_hex(HRESULT hr) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%08lx", static_cast<unsigned long>(hr));
    return buf;
}

}  // namespace

Dx12Renderer* Dx12Renderer::s_active = nullptr;

Dx12Renderer::Dx12Renderer() = default;

Dx12Renderer::~Dx12Renderer() {
    if (install_succeeded_) {
        // Quiescent shutdown (Stage 2A Task 6, correction point 6): guarantee no on_present/
        // on_resize_buffers/on_create_swap_chain trampoline is mid-execution before any D3D12/ImGui
        // object below is destroyed. Exact order: remove the WndProc subclass first (so no more
        // input messages can reach should_swallow()/menu_toggle_ once we start tearing down),
        // then tell dx12_hook every trampoline call that starts from here on is a safe passthrough,
        // then bound-wait for whatever was already in flight before that flag was set to finish
        // naturally - never an unbounded wait. Only then do this renderer's own GPU fence wait,
        // ImGui shutdown and DestroyContext (inside release_gpu_resources()), and finally
        // kt::render::remove() itself (inside do_remove()).
        kt::render::remove_win32_input();
        kt::render::begin_shutdown();
        if (!kt::render::wait_for_quiescence(std::chrono::milliseconds(2000))) {
            kt::log::warn("Dx12Renderer: timed out after 2s waiting for in-flight dx12_hook "
                           "trampoline calls to drain before teardown; proceeding anyway");
        }
        release_gpu_resources();  // renderer's own fence wait, then ImGui shutdown + DestroyContext
        do_remove();              // kt::render::remove()
    }
    if (s_active == this) s_active = nullptr;
}

RendererStatus Dx12Renderer::status() const { return status_; }

std::string Dx12Renderer::unavailable_reason() const { return unavailable_reason_; }

void Dx12Renderer::set_status(RendererStatus status, std::string reason) {
    status_ = status;
    unavailable_reason_ = (status == RendererStatus::Active) ? std::string() : std::move(reason);
}

bool Dx12Renderer::try_install() {
    std::string why;
    if (!do_install(why)) {
        install_succeeded_ = false;
        set_status(RendererStatus::Error,
                   why.empty() ? "Dx12Renderer: install failed for an unspecified reason" : why);
        return false;
    }
    install_succeeded_ = true;
    // Honest status contract: installed is not the same as Active. Active is only reported once a
    // real, non-dummy Present has gone through handle_present().
    set_status(RendererStatus::NotImplemented, "hook installed, waiting for the first real Present");
    return true;
}

// ---- production hook wiring -------------------------------------------------------------------

bool Dx12Renderer::do_install(std::string& why) {
    s_active = this;
    kt::render::HookCallbacks callbacks{};
    callbacks.on_create_swap_chain = &Dx12Renderer::trampoline_on_create_swap_chain;
    callbacks.on_before_present = &Dx12Renderer::trampoline_on_before_present;
    callbacks.on_present = &Dx12Renderer::trampoline_on_present;
    callbacks.on_resize_buffers = &Dx12Renderer::trampoline_on_resize_buffers;
    if (!kt::render::install(callbacks, why)) {
        if (s_active == this) s_active = nullptr;
        return false;
    }
    return true;
}

void Dx12Renderer::shutdown_hooks_only() {
    if (!install_succeeded_) return;
    // Same quiescent ordering as the destructor's first steps, minus every GPU/ImGui step.
    kt::render::remove_win32_input();
    kt::render::begin_shutdown();
    if (!kt::render::wait_for_quiescence(std::chrono::milliseconds(2000))) {
        kt::log::warn("Dx12Renderer: timed out after 2s waiting for in-flight dx12_hook "
                       "trampoline calls to drain before hook removal; proceeding anyway");
    }
    do_remove();  // kt::render::remove() restores every patched vtable slot, then s_active = nullptr
}

void Dx12Renderer::do_remove() {
    if (kt::render::is_installed()) {
        if (!kt::render::remove()) {
            kt::log::warn("Dx12Renderer: kt::render::remove() could not restore every slot (see dx12_hook log above)");
        }
    }
    if (s_active == this) s_active = nullptr;
}

void Dx12Renderer::trampoline_on_create_swap_chain(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain) {
    if (s_active) s_active->handle_create_swap_chain(hwnd, queue, swap_chain);
}

void Dx12Renderer::trampoline_on_before_present(IDXGISwapChain* swap_chain) {
    if (s_active) s_active->handle_before_present(swap_chain);
}

void Dx12Renderer::trampoline_on_present(IDXGISwapChain* swap_chain, HRESULT hr) {
    if (s_active) s_active->handle_present(swap_chain, hr);
}

void Dx12Renderer::trampoline_on_resize_buffers(IDXGISwapChain* swap_chain, bool before) {
    if (s_active) s_active->handle_resize_buffers(swap_chain, before);
}

// ---- the state machine (shared by production and FakeDx12Renderer's simulate_*) ----------------

void Dx12Renderer::handle_create_swap_chain(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain) {
    if (!swap_chain) return;
    pending_swap_chains_[reinterpret_cast<void*>(swap_chain)] = PendingSwapChain{hwnd, queue, swap_chain};
}

void Dx12Renderer::handle_before_present(IDXGISwapChain* swap_chain) {
    frame_submitted_this_call_ = false;
    if (!swap_chain) return;

    if (swap_chain != current_swap_chain_) {
        // Covers both "the very first real Present we ever see" (current_swap_chain_ starts null)
        // and "the game recreated its device after a loss" (current_swap_chain_ was cleared by a
        // prior handle_present's device-removed branch). Run synchronously, right here, on this
        // same call/thread - never a retry loop, never a background thread.
        HWND hwnd = nullptr;
        ID3D12CommandQueue* queue = nullptr;
        IDXGISwapChain1* swap_chain1 = nullptr;
        auto it = pending_swap_chains_.find(reinterpret_cast<void*>(swap_chain));
        if (it != pending_swap_chains_.end()) {
            hwnd = it->second.hwnd;
            queue = it->second.queue;
            swap_chain1 = it->second.swap_chain1;
        }

        release_gpu_resources();
        std::string why;
        if (!reinit_gpu_resources(hwnd, queue, swap_chain1, why)) {
            current_swap_chain_ = nullptr;
            set_status(RendererStatus::Error,
                       why.empty() ? "Dx12Renderer: failed to (re)initialize GPU/ImGui resources" : why);
            return;
        }
        current_swap_chain_ = swap_chain;
        ++reinit_count_;
        frame_count_ = 0;  // proof-of-life label is "frames presented since last (re)init"
        // Seed the resize-tracking counters from the same seam handle_resize_buffers() uses to
        // verify a resize - keeps "how many back-buffer refs/RTVs are currently valid" accurate
        // from the very first reinit, not only after the first resize.
        UINT count = 0, width = 0, height = 0;
        if (get_swap_chain_buffer_desc(swap_chain, count, width, height)) {
            held_buffer_refs_ = count;
            rtv_count_ = count;
        }
    }

    UINT width = 0, height = 0;
    if (!get_back_buffer_size(swap_chain, width, height) || width == 0 || height == 0) {
        return;  // skip the ImGui frame entirely - no divide-by-zero, nothing submitted
    }
    draw_frame(swap_chain);
    frame_submitted_this_call_ = true;
}

void Dx12Renderer::handle_present(IDXGISwapChain* swap_chain, HRESULT hr) {
    if (FAILED(hr)) {
        // Present failing at all - DXGI_ERROR_DEVICE_REMOVED/RESET/HUNG and friends - is this
        // renderer's only source of device-lost detection (it cannot be known before Present
        // runs). Release everything now; clear current_swap_chain_ so the next
        // handle_before_present call, necessarily against a new swap-chain pointer once the game
        // recovers, re-triggers init.
        release_gpu_resources();
        current_swap_chain_ = nullptr;
        frame_submitted_this_call_ = false;
        set_status(RendererStatus::Error, "device lost: Present returned " + hresult_hex(hr));
        return;
    }
    if (frame_submitted_this_call_) {
        ++frame_count_;
        set_status(RendererStatus::Active, std::string());
    }
    frame_submitted_this_call_ = false;
}

void Dx12Renderer::handle_resize_buffers(IDXGISwapChain* swap_chain, bool before) {
    if (!swap_chain) return;

    if (before) {
        // Must complete before the real, wrapped ResizeBuffers call runs (dx12_hook.cpp's
        // resize_buffers_trampoline calls on_resize_buffers(before=true) first, then the original):
        // the GPU must not still be using a back buffer we are about to Release(), and every COM
        // reference this renderer holds must be gone - otherwise the game's own ResizeBuffers call
        // fails with DXGI_ERROR_INVALID_CALL because of a reference it doesn't know about.
        wait_for_gpu_idle();
        release_back_buffer_resources();
        held_buffer_refs_ = 0;
        rtv_count_ = 0;
        return;
    }

    // before == false. dx12_hook.cpp's resize_buffers_trampoline currently only fires this once the
    // real ResizeBuffers call has already returned a success HRESULT (it gates on SUCCEEDED(hr)) -
    // but HookCallbacks::on_resize_buffers's own signature carries no HRESULT, and this renderer
    // must not rely on that gate as its only line of defense (a future change to the gate, or this
    // callback being reused in a context without it, must not silently corrupt renderer state). So:
    // independently verify the resize actually took effect by re-querying the swap chain's own
    // buffer count/size. A swap chain that cannot report a valid (nonzero) count/width/height right
    // after a resize is treated as a failed resize, not assumed to have worked.
    UINT new_count = 0, width = 0, height = 0;
    if (!get_swap_chain_buffer_desc(swap_chain, new_count, width, height) || new_count == 0 || width == 0 ||
        height == 0) {
        set_status(RendererStatus::Error,
                   "Dx12Renderer: ResizeBuffers appears to have failed - the resized swap chain did "
                   "not report a valid buffer count/size; not recreating resources against stale state");
        return;
    }

    std::string why;
    if (!recreate_back_buffer_resources(swap_chain, new_count, why)) {
        // Same recovery pattern as handle_before_present()'s reinit-failure branch: reset
        // current_swap_chain_ so the next Present against this same (unchanged) swap-chain pointer
        // is necessarily treated as an identity change, triggering a full, clean
        // release_gpu_resources()+reinit_gpu_resources() cycle - rather than the renderer staying
        // permanently wedged against this one failed resize.
        current_swap_chain_ = nullptr;
        set_status(RendererStatus::Error,
                   why.empty() ? "Dx12Renderer: failed to recreate back-buffer resources after ResizeBuffers"
                               : why);
        return;
    }
    held_buffer_refs_ = new_count;
    rtv_count_ = new_count;
}

// ---- real D3D12/ImGui work (not exercised by host tests - see FakeDx12Renderer) -----------------

bool Dx12Renderer::reinit_gpu_resources(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain,
                                         std::string& why) {
    if (!hwnd || !queue || !swap_chain) {
        why = "Dx12Renderer: missing hwnd/queue/swap-chain for the new swap chain (no on_create_swap_chain seen for it)";
        return false;
    }

    HRESULT hr = queue->GetDevice(IID_ID3D12Device, reinterpret_cast<void**>(&device_));
    if (FAILED(hr) || !device_) {
        why = "Dx12Renderer: ID3D12CommandQueue::GetDevice failed";
        return false;
    }

    DXGI_SWAP_CHAIN_DESC1 desc{};
    hr = swap_chain->GetDesc1(&desc);
    if (FAILED(hr)) {
        why = "Dx12Renderer: IDXGISwapChain1::GetDesc1 failed";
        return false;
    }
    buffer_count_ = desc.BufferCount;
    if (buffer_count_ == 0) {
        why = "Dx12Renderer: swap chain reports zero buffers";
        return false;
    }

    D3D12_DESCRIPTOR_HEAP_DESC rtv_heap_desc{};
    rtv_heap_desc.NumDescriptors = buffer_count_;
    rtv_heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtv_heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    hr = device_->CreateDescriptorHeap(&rtv_heap_desc, IID_ID3D12DescriptorHeap, reinterpret_cast<void**>(&rtv_heap_));
    if (FAILED(hr)) {
        why = "Dx12Renderer: CreateDescriptorHeap (RTV) failed";
        return false;
    }
    rtv_descriptor_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    back_buffers_.assign(buffer_count_, nullptr);
    for (UINT i = 0; i < buffer_count_; ++i) {
        hr = swap_chain->GetBuffer(i, IID_ID3D12Resource, reinterpret_cast<void**>(&back_buffers_[i]));
        if (FAILED(hr)) {
            why = "Dx12Renderer: IDXGISwapChain1::GetBuffer failed for buffer " + std::to_string(i);
            return false;
        }
        device_->CreateRenderTargetView(back_buffers_[i], nullptr, rtv_handle_for(i));
    }

    D3D12_DESCRIPTOR_HEAP_DESC srv_heap_desc{};
    srv_heap_desc.NumDescriptors = 1;  // exactly one: the ImGui font atlas.
    srv_heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srv_heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    hr = device_->CreateDescriptorHeap(&srv_heap_desc, IID_ID3D12DescriptorHeap, reinterpret_cast<void**>(&srv_heap_));
    if (FAILED(hr)) {
        why = "Dx12Renderer: CreateDescriptorHeap (SRV) failed";
        return false;
    }

    command_allocators_.assign(buffer_count_, nullptr);
    for (UINT i = 0; i < buffer_count_; ++i) {
        hr = device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_ID3D12CommandAllocator,
                                              reinterpret_cast<void**>(&command_allocators_[i]));
        if (FAILED(hr)) {
            why = "Dx12Renderer: CreateCommandAllocator failed for buffer " + std::to_string(i);
            return false;
        }
    }

    hr = device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, command_allocators_[0], nullptr,
                                     IID_ID3D12GraphicsCommandList, reinterpret_cast<void**>(&command_list_));
    if (FAILED(hr)) {
        why = "Dx12Renderer: CreateCommandList failed";
        return false;
    }
    command_list_->Close();

    hr = device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_ID3D12Fence, reinterpret_cast<void**>(&fence_));
    if (FAILED(hr)) {
        why = "Dx12Renderer: CreateFence failed";
        return false;
    }
    fence_value_ = 0;
    fence_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!fence_event_) {
        why = "Dx12Renderer: CreateEventW for the fence failed";
        return false;
    }
    // One recorded fence value per back buffer, all starting at 0 ("never submitted yet" - trivially
    // already reached, so the first draw_frame() for each index never waits before Reset()).
    frame_fence_values_.assign(buffer_count_, 0);

    ImGui::CreateContext();
    if (!ImGui_ImplWin32_Init(hwnd)) {
        why = "Dx12Renderer: ImGui_ImplWin32_Init failed";
        return false;
    }
    // Subclass this hwnd's WndProc now that ImGui_ImplWin32 is live for it, so should_swallow()'s
    // WantCaptureMouse/WantCaptureKeyboard reads are meaningful from the first message onward.
    // Not fatal if it fails: the renderer still draws, just without INSERT/ESC toggle or
    // click-through gating - logged, not treated as a reinit failure.
    if (!kt::render::install_win32_input(hwnd, menu_toggle_)) {
        kt::log::warn("Dx12Renderer: failed to install the WndProc input subclass - INSERT/ESC menu "
                       "toggle and click-through gating will not function for this window");
    }

    ImGui_ImplDX12_InitInfo init_info{};
    init_info.Device = device_;
    init_info.CommandQueue = queue;
    init_info.NumFramesInFlight = static_cast<int>(buffer_count_);
    init_info.RTVFormat = desc.Format;
    init_info.DSVFormat = DXGI_FORMAT_UNKNOWN;
    init_info.UserData = this;
    init_info.SrvDescriptorHeap = srv_heap_;
    init_info.SrvDescriptorAllocFn = &Dx12Renderer::srv_alloc;
    init_info.SrvDescriptorFreeFn = &Dx12Renderer::srv_free;
    if (!ImGui_ImplDX12_Init(&init_info)) {
        why = "Dx12Renderer: ImGui_ImplDX12_Init failed";
        return false;
    }
    imgui_initialized_ = true;

    queue_ = queue;  // borrowed - the hook's own contract: never Release()d by this class.
    hwnd_ = hwnd;
    gpu_initialized_ = true;
    return true;
}

void Dx12Renderer::wait_for_gpu_idle() {
    if (!queue_ || !fence_ || !fence_event_) return;
    const UINT64 target = ++fence_value_;
    if (FAILED(queue_->Signal(fence_, target))) return;
    if (fence_->GetCompletedValue() < target) {
        fence_->SetEventOnCompletion(target, fence_event_);
        WaitForSingleObject(fence_event_, 2000);
    }
}

void Dx12Renderer::wait_for_frame_fence(UINT index) {
    if (!fence_ || !fence_event_) return;
    if (index >= frame_fence_values_.size()) return;
    const UINT64 target = frame_fence_values_[index];
    if (target == 0) return;  // this index was never submitted yet - nothing to wait for.
    if (fence_->GetCompletedValue() < target) {
        fence_->SetEventOnCompletion(target, fence_event_);
        WaitForSingleObject(fence_event_, 2000);
    }
}

void Dx12Renderer::release_gpu_resources() {
    if (!gpu_initialized_ && !device_ && back_buffers_.empty() && !rtv_heap_ && !srv_heap_ && !command_list_ &&
        !fence_) {
        return;  // nothing to do (also covers FakeDx12Renderer's no-op override never leaving state)
    }

    wait_for_gpu_idle();

    if (imgui_initialized_) {
        ImGui_ImplDX12_Shutdown();
        ImGui_ImplWin32_Shutdown();
        imgui_initialized_ = false;
    }
    if (ImGui::GetCurrentContext()) ImGui::DestroyContext();

    if (fence_event_) {
        CloseHandle(fence_event_);
        fence_event_ = nullptr;
    }
    if (fence_) {
        fence_->Release();
        fence_ = nullptr;
    }
    if (command_list_) {
        command_list_->Release();
        command_list_ = nullptr;
    }
    for (auto* allocator : command_allocators_) {
        if (allocator) allocator->Release();
    }
    command_allocators_.clear();
    for (auto* buffer : back_buffers_) {
        if (buffer) buffer->Release();
    }
    back_buffers_.clear();
    if (srv_heap_) {
        srv_heap_->Release();
        srv_heap_ = nullptr;
    }
    if (rtv_heap_) {
        rtv_heap_->Release();
        rtv_heap_ = nullptr;
    }
    if (device_) {
        device_->Release();
        device_ = nullptr;
    }
    queue_ = nullptr;  // borrowed; never owned, just forget it.
    hwnd_ = nullptr;
    buffer_count_ = 0;
    rtv_descriptor_size_ = 0;
    frame_fence_values_.clear();
    gpu_initialized_ = false;
}

bool Dx12Renderer::get_back_buffer_size(IDXGISwapChain* swap_chain, UINT& width, UINT& height) const {
    width = 0;
    height = 0;
    if (!swap_chain) return false;
    IDXGISwapChain1* swap_chain1 = nullptr;
    if (FAILED(swap_chain->QueryInterface(IID_IDXGISwapChain1, reinterpret_cast<void**>(&swap_chain1))) ||
        !swap_chain1) {
        return false;
    }
    DXGI_SWAP_CHAIN_DESC1 desc{};
    const HRESULT hr = swap_chain1->GetDesc1(&desc);
    swap_chain1->Release();
    if (FAILED(hr)) return false;
    width = desc.Width;
    height = desc.Height;
    return true;
}

bool Dx12Renderer::get_swap_chain_buffer_desc(IDXGISwapChain* swap_chain, UINT& count, UINT& width,
                                               UINT& height) const {
    count = 0;
    width = 0;
    height = 0;
    if (!swap_chain) return false;
    IDXGISwapChain1* swap_chain1 = nullptr;
    if (FAILED(swap_chain->QueryInterface(IID_IDXGISwapChain1, reinterpret_cast<void**>(&swap_chain1))) ||
        !swap_chain1) {
        return false;
    }
    DXGI_SWAP_CHAIN_DESC1 desc{};
    const HRESULT hr = swap_chain1->GetDesc1(&desc);
    swap_chain1->Release();
    if (FAILED(hr)) return false;
    count = desc.BufferCount;
    width = desc.Width;
    height = desc.Height;
    return true;
}

void Dx12Renderer::release_back_buffer_resources() {
    for (auto*& buffer : back_buffers_) {
        if (buffer) {
            buffer->Release();
            buffer = nullptr;
        }
    }
    back_buffers_.clear();
    // rtv_heap_ itself is deliberately left alone here - it is only destroyed/recreated in
    // recreate_back_buffer_resources(), and only if the new buffer count actually differs from its
    // current capacity. Dropping the per-buffer COM references above is what the real DXGI contract
    // requires before the original ResizeBuffers call; the heap object surviving in the meantime
    // holds no back-buffer reference of its own (a descriptor heap owns no resource references).
}

bool Dx12Renderer::recreate_back_buffer_resources(IDXGISwapChain* swap_chain, UINT new_count, std::string& why) {
    if (!gpu_initialized_ || !device_) {
        why = "Dx12Renderer: cannot recreate back-buffer resources after ResizeBuffers - GPU resources "
              "are not initialized";
        return false;
    }

    // Partial-acquisition safety net: draw_frame()'s only guards are back_buffers_.empty() and a
    // size-only bounds check against command_allocators_ - neither catches a null *entry* inside a
    // correctly-sized vector. If GetBuffer()/CreateCommandAllocator() fails partway through either
    // loop below, we must never leave a vector sized to new_count with some valid and some null
    // entries (the next GetCurrentBackBufferIndex() could land on a null one and crash). On any
    // failure, release whatever was successfully acquired so far (don't leak it) and clear both
    // vectors back to empty, so draw_frame()'s existing .empty()/.size() guards stay effective until
    // a full reinit rebuilds everything from scratch.
    auto fail = [&](std::string reason) -> bool {
        why = std::move(reason);
        for (auto*& buffer : back_buffers_) {
            if (buffer) {
                buffer->Release();
                buffer = nullptr;
            }
        }
        back_buffers_.clear();
        for (auto*& allocator : command_allocators_) {
            if (allocator) {
                allocator->Release();
                allocator = nullptr;
            }
        }
        command_allocators_.clear();
        return false;
    };

    // A D3D12 descriptor heap's NumDescriptors is fixed at creation time - a changed buffer count
    // cannot be handled by re-populating the existing RTV heap, it must be destroyed and recreated.
    if (new_count != buffer_count_ || !rtv_heap_) {
        if (rtv_heap_) {
            rtv_heap_->Release();
            rtv_heap_ = nullptr;
        }
        D3D12_DESCRIPTOR_HEAP_DESC rtv_heap_desc{};
        rtv_heap_desc.NumDescriptors = new_count;
        rtv_heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtv_heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        const HRESULT hr = device_->CreateDescriptorHeap(&rtv_heap_desc, IID_ID3D12DescriptorHeap,
                                                           reinterpret_cast<void**>(&rtv_heap_));
        if (FAILED(hr)) {
            return fail("Dx12Renderer: CreateDescriptorHeap (RTV) failed while recreating for the new "
                        "ResizeBuffers count");
        }
        rtv_descriptor_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    }

    IDXGISwapChain1* swap_chain1 = nullptr;
    if (FAILED(swap_chain->QueryInterface(IID_IDXGISwapChain1, reinterpret_cast<void**>(&swap_chain1))) ||
        !swap_chain1) {
        return fail("Dx12Renderer: resized swap chain does not implement IDXGISwapChain1 - cannot GetBuffer");
    }

    back_buffers_.assign(new_count, nullptr);
    for (UINT i = 0; i < new_count; ++i) {
        const HRESULT hr =
            swap_chain1->GetBuffer(i, IID_ID3D12Resource, reinterpret_cast<void**>(&back_buffers_[i]));
        if (FAILED(hr)) {
            swap_chain1->Release();
            return fail("Dx12Renderer: IDXGISwapChain1::GetBuffer failed for buffer " + std::to_string(i) +
                        " after ResizeBuffers");
        }
        device_->CreateRenderTargetView(back_buffers_[i], nullptr, rtv_handle_for(i));
    }
    swap_chain1->Release();

    // Per-back-buffer-index command allocators and frame_fence_values_ must track the new buffer
    // count too: wait_for_frame_fence()/draw_frame() index frame_fence_values_/command_allocators_
    // by back-buffer index, which is only meaningful sized to the current buffer count - a stale
    // fence value recorded before the resize must never be waited on against a resized/recreated
    // index array.
    if (new_count != command_allocators_.size()) {
        for (auto* allocator : command_allocators_) {
            if (allocator) allocator->Release();
        }
        command_allocators_.assign(new_count, nullptr);
        for (UINT i = 0; i < new_count; ++i) {
            const HRESULT hr = device_->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT, IID_ID3D12CommandAllocator,
                reinterpret_cast<void**>(&command_allocators_[i]));
            if (FAILED(hr)) {
                return fail("Dx12Renderer: CreateCommandAllocator failed for buffer " + std::to_string(i) +
                            " after ResizeBuffers");
            }
        }
    }
    frame_fence_values_.assign(new_count, 0);

    buffer_count_ = new_count;
    return true;
}

D3D12_CPU_DESCRIPTOR_HANDLE Dx12Renderer::rtv_handle_for(UINT buffer_index) const {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(buffer_index) * rtv_descriptor_size_;
    return handle;
}

void Dx12Renderer::srv_alloc(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* out_cpu,
                              D3D12_GPU_DESCRIPTOR_HANDLE* out_gpu) {
    auto* self = static_cast<Dx12Renderer*>(info->UserData);
    *out_cpu = self->srv_heap_->GetCPUDescriptorHandleForHeapStart();
    *out_gpu = self->srv_heap_->GetGPUDescriptorHandleForHeapStart();
}

void Dx12Renderer::srv_free(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_GPU_DESCRIPTOR_HANDLE) {
    // One static descriptor, reused for the lifetime of the ImGui context - nothing to free.
}

void Dx12Renderer::draw_frame(IDXGISwapChain* swap_chain) {
    if (!gpu_initialized_ || !command_list_ || back_buffers_.empty()) return;

    IDXGISwapChain3* swap_chain3 = nullptr;
    if (FAILED(swap_chain->QueryInterface(IID_IDXGISwapChain3, reinterpret_cast<void**>(&swap_chain3))) ||
        !swap_chain3) {
        // Without IDXGISwapChain3 we cannot safely know which back buffer is current - skip this
        // frame rather than guess and risk rendering into (or barrier-transitioning) the wrong one.
        return;
    }
    const UINT index = swap_chain3->GetCurrentBackBufferIndex();
    swap_chain3->Release();
    if (index >= back_buffers_.size() || index >= command_allocators_.size()) return;

    // Resetting a command allocator while the GPU may still be executing commands previously
    // recorded into it is illegal per the D3D12 contract - wait for this specific index's last
    // recorded fence value (if any) before touching its allocator. Per-index, not a blanket
    // wait-for-idle: this only blocks when that particular allocator's prior submission hasn't
    // finished yet, not on every frame.
    wait_for_frame_fence(index);

    ID3D12CommandAllocator* allocator = command_allocators_[index];
    allocator->Reset();
    command_list_->Reset(allocator, nullptr);

    D3D12_RESOURCE_BARRIER to_rt{};
    to_rt.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    to_rt.Transition.pResource = back_buffers_[index];
    to_rt.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    to_rt.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    to_rt.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1, &to_rt);

    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle_for(index);
    command_list_->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    ID3D12DescriptorHeap* heaps[] = {srv_heap_};
    command_list_->SetDescriptorHeaps(1, heaps);

    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    // Drawn here, inside draw_frame() (i.e. inside handle_before_present()), not after the real
    // Present call: anything drawn after Present lands in the next back buffer and is overwritten
    // by the game's own next frame, so it would never be visible.
    if (menu_toggle_.is_open()) {
        kt::render::draw_proof_of_life(frame_count_, status_);
    }
    ImGui::Render();
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), command_list_);

    D3D12_RESOURCE_BARRIER to_present{};
    to_present.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    to_present.Transition.pResource = back_buffers_[index];
    to_present.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    to_present.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    to_present.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1, &to_present);

    command_list_->Close();
    ID3D12CommandList* lists[] = {command_list_};
    queue_->ExecuteCommandLists(1, lists);

    if (fence_) {
        const UINT64 value = ++fence_value_;
        if (SUCCEEDED(queue_->Signal(fence_, value)) && index < frame_fence_values_.size()) {
            // Record what this submission will reach, so a later draw_frame() for this same
            // back-buffer index knows to wait_for_frame_fence() before Reset()-ing its allocator.
            frame_fence_values_[index] = value;
        }
    }
}

}  // namespace kt
