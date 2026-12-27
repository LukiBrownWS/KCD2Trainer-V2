#include "render/dx12_renderer.hpp"

#include "catalog/item_catalog.hpp"
#include "render/dx12_hook.hpp"
#include "render/item_browser_panel.hpp"
#include "render/ui_font.hpp"
#include "render/win32_input.hpp"

#include "core/log.hpp"

#include <cstring>

#include <chrono>
#include <cstdio>
#include <limits>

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

// Finding I3: set_status() logs on a transition; this names each status for that log line.
const char* status_name(RendererStatus status) {
    switch (status) {
        case RendererStatus::Active: return "Active";
        case RendererStatus::Error: return "Error";
        case RendererStatus::NotImplemented: return "NotImplemented";
    }
    return "Unknown";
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
        {
            // M-4 (independent review, minor - done anyway, cheap): release_gpu_resources() touches
            // the same back_buffers_/command_allocators_/rtv_heap_ fields the three handler entry
            // points guard with state_mutex_. wait_for_quiescence() above already bounds how long any
            // in-flight trampoline call can still be touching them (2s timeout), so this lock cannot
            // deadlock against a handler that is genuinely still running - it can only ever be
            // acquired uncontended by this point, or briefly wait out that bounded window.
            std::lock_guard<std::mutex> state_lock(state_mutex_);
            release_gpu_resources();  // renderer's own fence wait, DX12-object teardown, ImGui_ImplDX12_Shutdown
        }
        // Finding C1: the ImGui context and its Win32 backend outlive every reinit cycle - they are
        // only ever torn down here, once, as this renderer itself is being destroyed.
        shutdown_imgui_context_and_win32_backend();
        do_remove();              // kt::render::remove()
    }
    if (s_active == this) s_active = nullptr;
}

RendererStatus Dx12Renderer::status() const {
    // I-5 (independent review, Important): status_ is written under state_mutex_ by set_status()'s
    // callers (handle_before_present/handle_present/handle_resize_buffers, and try_install() below);
    // this getter is called from arbitrary other threads (e.g. trainer_entry.cpp, right after hooks
    // are armed, from a thread different from whichever thread later calls handle_present()). Reading
    // without the lock is a data race on a concurrently-written field. set_status() itself is never
    // called from status()/unavailable_reason(), so taking the lock here cannot deadlock against it.
    std::lock_guard<std::mutex> lock(state_mutex_);
    return status_;
}

std::string Dx12Renderer::unavailable_reason() const {
    std::lock_guard<std::mutex> lock(state_mutex_);  // I-5: see status()'s comment just above.
    return unavailable_reason_;
}

void Dx12Renderer::set_status(RendererStatus status, std::string reason) {
    // Finding I3: log only on an actual status *transition*, never every frame/call - handle_present()
    // calls set_status(Active, ...) on every frame a draw actually happened, which would otherwise
    // spam trainer.log at frame rate. A real transition (Active<->Error, NotImplemented->Error, etc.)
    // is exactly what a tester following docs/MANUAL_SMOKE_TEST_STAGE2A.md needs visible in the log.
    const RendererStatus previous = status_;
    status_ = status;
    unavailable_reason_ = (status == RendererStatus::Active) ? std::string() : std::move(reason);
    if (status == previous) return;
    const std::string transition =
        std::string("Dx12Renderer: status ") + status_name(previous) + " -> " + status_name(status);
    if (status == RendererStatus::Active) {
        kt::log::info(transition);
    } else {
        kt::log::warn(transition + " - " + unavailable_reason_);
    }
}

bool Dx12Renderer::try_install() {
    std::string why;
    if (!do_install(why)) {
        install_succeeded_ = false;
        // I-5: take state_mutex_ around this call - on late injection (the normal startup case), the
        // render thread's first Present can race a failing reinit's own set_status(Error, ...) call
        // (inside handle_before_present(), already under state_mutex_) against this one. Locking
        // HERE rather than inside set_status() itself is deliberate: set_status() is also called from
        // the three handler entry points, which already hold state_mutex_ - locking inside it too
        // would self-deadlock (std::mutex is non-recursive). try_install() is never called from
        // inside those entry points (confirmed: it is only ever called once, from trainer_entry.cpp,
        // before any Present/ResizeBuffers callback can occur), so this lock cannot nest with theirs.
        std::lock_guard<std::mutex> lock(state_mutex_);
        set_status(RendererStatus::Error,
                   why.empty() ? "Dx12Renderer: install failed for an unspecified reason" : why);
        return false;
    }
    install_succeeded_ = true;
    // Honest status contract: installed is not the same as Active. Active is only reported once a
    // real, non-dummy Present has gone through handle_present().
    {
        std::lock_guard<std::mutex> lock(state_mutex_);  // I-5: see the comment above.
        set_status(RendererStatus::NotImplemented, "hook installed, waiting for the first real Present");
    }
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
    callbacks.on_draw_failed = &Dx12Renderer::trampoline_on_draw_failed;
    callbacks.on_present_queue = &Dx12Renderer::trampoline_on_present_queue;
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

void Dx12Renderer::trampoline_on_draw_failed() {
    // An invisible menu must not keep the mouse and keyboard from the game.
    if (!s_active) return;
    s_active->menu_toggle_.disable();
    kt::render::return_focus_to_game();
}

void Dx12Renderer::trampoline_on_present_queue(IDXGISwapChain* swap_chain, ID3D12CommandQueue* queue) {
    if (s_active) s_active->handle_present_queue(swap_chain, queue);
}

void Dx12Renderer::trampoline_on_resize_buffers(IDXGISwapChain* swap_chain, bool before) {
    if (s_active) s_active->handle_resize_buffers(swap_chain, before);
}

// ---- the state machine (shared by production and FakeDx12Renderer's simulate_*) ----------------

void Dx12Renderer::handle_create_swap_chain(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain) {
    if (!swap_chain) return;
    // Finding C2 (small instance #4): whatever thread creates a swap chain inserts here; the
    // Present thread reads it (handle_before_present()/is_bound_swap_chain()) - guard with a mutex.
    std::lock_guard<std::mutex> lock(pending_swap_chains_mutex_);
    void* key = reinterpret_cast<void*>(swap_chain);
    if (pending_swap_chains_.find(key) == pending_swap_chains_.end()) {
        // Fix 4: cap unconsumed entries - evict the oldest unconsumed one before inserting a new
        // entry that would otherwise exceed kMaxPendingSwapChains. A pathological flood of
        // swap-chain creations that are never consumed (e.g. the hwnd this renderer eventually
        // binds to never matches any of them) must not grow this map for the rest of the game
        // process's lifetime.
        if (pending_swap_chains_.size() >= kMaxPendingSwapChains && !pending_order_.empty()) {
            void* oldest = pending_order_.front();
            pending_order_.erase(pending_order_.begin());
            pending_swap_chains_.erase(oldest);
        }
        pending_order_.push_back(key);
    }
    pending_swap_chains_[key] = PendingSwapChain{hwnd, queue, swap_chain};
}

void Dx12Renderer::erase_pending_locked(void* key) {
    pending_swap_chains_.erase(key);
    for (auto it = pending_order_.begin(); it != pending_order_.end(); ++it) {
        if (*it == key) {
            pending_order_.erase(it);
            break;
        }
    }
}

std::size_t Dx12Renderer::pending_swap_chain_count_for_test() const {
    std::lock_guard<std::mutex> lock(pending_swap_chains_mutex_);
    return pending_swap_chains_.size();
}

bool Dx12Renderer::is_bound_swap_chain(IDXGISwapChain* swap_chain) const {
    // Finding I4: used to filter handle_present()'s device-lost branch and handle_resize_buffers()
    // entirely to the swap chain this renderer is actually bound to (or, if not yet bound, one it
    // has at least seen a matching on_create_swap_chain for) - never a swap chain belonging to some
    // other, unrelated caller of the same hooked vtable slots.
    if (!swap_chain) return false;
    if (swap_chain == current_swap_chain_) return true;
    if (current_swap_chain_ != nullptr) return false;
    std::lock_guard<std::mutex> lock(pending_swap_chains_mutex_);
    return pending_swap_chains_.count(reinterpret_cast<void*>(swap_chain)) != 0;
}

bool Dx12Renderer::find_existing_swap_chain(IDXGISwapChain* swap_chain, HWND& hwnd, ID3D12CommandQueue*& queue,
                                            IDXGISwapChain1*& swap_chain1) {
    ID3D12CommandQueue* found = kt::render::find_queue_of_swap_chain(swap_chain);
    if (!found) return false;
    DXGI_SWAP_CHAIN_DESC desc{};
    IDXGISwapChain1* one = nullptr;
    if (FAILED(swap_chain->GetDesc(&desc)) || !desc.OutputWindow ||
        FAILED(swap_chain->QueryInterface(IID_IDXGISwapChain1, reinterpret_cast<void**>(&one))) || !one)
        return false;
    one->Release();  // borrowed, as from the creation hook
    hwnd = desc.OutputWindow;
    queue = found;
    swap_chain1 = one;
    kt::log::info("Dx12Renderer: adopting a swap chain created before the hooks (late injection)");
    return true;
}

void Dx12Renderer::handle_present_queue(IDXGISwapChain* swap_chain, ID3D12CommandQueue* queue) {
    if (!swap_chain) return;
    void* key = reinterpret_cast<void*>(swap_chain);
    {
        std::lock_guard<std::mutex> state_lock(state_mutex_);
        if (queue) {
            {
                std::lock_guard<std::mutex> lock(pending_swap_chains_mutex_);
                if (auto it = pending_swap_chains_.find(key); it != pending_swap_chains_.end()) it->second.queue = queue;
            }
            if (key == bound_key_) bound_entry_.queue = queue;  // a later rebind must use it too
            // only the chain this renderer draws on holds the menu blocked
            if (unsupported_.erase(key) && key == bound_key_) menu_toggle_.set_blocked(false);
            if (swap_chain == current_swap_chain_) {
                queue_ = queue;  // borrowed, like the creation hook's
                kt::log::info("Dx12Renderer: drawing on the queue given to ResizeBuffers1");
            }
            return;
        }
        // No single queue to draw on: never bind this chain, whether or not it is bound yet.
        bool was_pending = false;
        {
            std::lock_guard<std::mutex> lock(pending_swap_chains_mutex_);
            was_pending = pending_swap_chains_.count(key) != 0;  // kept: unsupported_ alone bars it
        }
        if (key != bound_key_ && !was_pending) return;  // a chain this renderer never heard of
        unsupported_.insert(key);
        if (key != bound_key_) return;  // not drawing on it: nothing to take down
        release_gpu_resources();
        current_swap_chain_ = nullptr;
        menu_toggle_.set_blocked(true);  // an invisible menu must not keep the input
        set_status(RendererStatus::Error, "ResizeBuffers1 gave the buffers different queues - not supported");
    }
    kt::render::return_focus_to_game();  // outside the lock: the window thread takes it too
}

void Dx12Renderer::handle_before_present(IDXGISwapChain* swap_chain) {
    // Fix 2: serializes this entire body against handle_present()/handle_resize_buffers() - see
    // state_mutex_'s own doc comment in dx12_renderer.hpp for why this is deadlock-free (no
    // re-entrant path) and does not conflict with pending_swap_chains_mutex_'s lock ordering.
    std::lock_guard<std::mutex> state_lock(state_mutex_);
    frame_submitted_this_call_ = false;
    if (!swap_chain) return;

    if (swap_chain == current_swap_chain_) {
        // I-4: the bound chain is the one presenting right now - proof of liveness, regardless of
        // whether the draw below actually happens (a zero-size back buffer still means the bound
        // chain itself is alive and calling Present).
        calls_since_bound_chain_presented_ = 0;
    }

    if (unsupported_.count(reinterpret_cast<void*>(swap_chain))) return;
    if (swap_chain != current_swap_chain_) {
        HWND hwnd = nullptr;
        ID3D12CommandQueue* queue = nullptr;
        IDXGISwapChain1* swap_chain1 = nullptr;
        bool has_pending = false;
        void* key = reinterpret_cast<void*>(swap_chain);
        {
            // Finding C2 (small instance #4): the Present thread reads what some other thread may
            // have inserted via handle_create_swap_chain() - guard with the same mutex.
            std::lock_guard<std::mutex> lock(pending_swap_chains_mutex_);
            auto it = pending_swap_chains_.find(key);
            if (it != pending_swap_chains_.end()) {
                has_pending = true;
                hwnd = it->second.hwnd;
                queue = it->second.queue;
                swap_chain1 = it->second.swap_chain1;
            }
        }

        // Fix 3 (final whole-branch re-review): a renderer already bound to a swap chain must not
        // be knocked loose by some entirely unrelated D3D12 swap chain presenting in the same
        // process (a second overlay, a different window, a D3D11 caller sharing the same hooked
        // vtable slots). A legitimate rebind while already bound is only the same-HWND device-lost-
        // recovery/recreation case - the pending entry's hwnd matches the hwnd we are currently
        // bound to (bound_hwnd_).
        //
        // I-4 (independent review, Important): that gate alone can permanently strand the renderer
        // if the bound chain silently dies (window destroyed/recreated with no Present failure ever
        // reported, or any other reason it simply stops presenting) - every later, genuinely
        // legitimate chain would be ignored forever, status stuck "Active" with nothing actually
        // drawn. Add a liveness escape: if the bound hwnd is no longer a valid window
        // (is_window_alive() false - the fast path, e.g. the window was destroyed), OR the bound
        // chain hasn't itself presented in kBoundChainLivenessTimeoutCalls calls (the slow,
        // bounded-wait path), treat the renderer as effectively unbound for the purpose of this
        // gate - but ONLY for a chain that actually has a pending entry (there is still nothing to
        // rebind a never-seen, unrelated chain from, dead bound chain or not).
        if (current_swap_chain_ != nullptr) {
            const bool bound_chain_seems_dead = !is_window_alive(bound_hwnd_) ||
                                                 calls_since_bound_chain_presented_ >= kBoundChainLivenessTimeoutCalls;
            const bool legitimate_same_hwnd_rebind = has_pending && hwnd == bound_hwnd_;
            const bool liveness_escape_rebind = bound_chain_seems_dead && has_pending;
            if (!legitimate_same_hwnd_rebind && !liveness_escape_rebind) {
                if (calls_since_bound_chain_presented_ < std::numeric_limits<int>::max()) {
                    ++calls_since_bound_chain_presented_;
                }
                return;  // ignored outright - no teardown, no reinit attempt, no draw for it;
                         // current_swap_chain_/bound_hwnd_/status are left completely untouched.
            }
        }
        // (While UNbound - current_swap_chain_ == nullptr, covering both "the very first real
        // Present we ever see" and "the game recreated its device after a loss" - any pending entry
        // is a legitimate rebind target, same as before Fix 3/I-4; there is nothing to knock loose.)

        // C-1 (independent review, Critical): no pending entry survives for this pointer (Fix 4
        // erased it when it was first consumed), but this is the SAME pointer we were last
        // successfully bound to - fall back to the retained bound_entry_ rather than attempting
        // reinit_gpu_resources() with null hwnd/queue/swap_chain1 forever. Only applies while
        // UNbound (current_swap_chain_ == nullptr already returned/continued past the check above
        // for the bound case) - i.e. this chain's own binding was cleared by a transient
        // Present/ResizeBuffers failure, not replaced by a genuinely different chain.
        if (!has_pending && key == bound_key_ && bound_key_ != nullptr) {
            hwnd = bound_entry_.hwnd;
            queue = bound_entry_.queue;
            swap_chain1 = bound_entry_.swap_chain1;
            has_pending = true;  // treat as found for the rest of this method (erase below is then a
                                  // harmless no-op, since this key isn't actually in the map anymore)
        }

        // Finding I3: frame-count-based backoff - if this exact swap-chain pointer already failed a
        // reinit attempt recently, do not retry on literally every single Present call; wait until
        // kReinitRetryIntervalCalls calls have passed since the last attempt. (Any OTHER swap-chain
        // pointer - including a brand new one the game just created - is never subject to this
        // backoff: it always gets an immediate first attempt, same as before this fix.)
        if (swap_chain == last_failed_swap_chain_) {
            if (++calls_since_last_failed_reinit_ < kReinitRetryIntervalCalls) {
                return;
            }
            calls_since_last_failed_reinit_ = 0;
        }

        // Late injection: no creation was ever seen. Only while unbound - never to take over from a
        // chain this renderer already draws on. After the backoff, so it is retried with it.
        if (!has_pending && current_swap_chain_ == nullptr)
            has_pending = find_existing_swap_chain(swap_chain, hwnd, queue, swap_chain1);

        // Run synchronously, right here, on this same call/thread - never a retry loop, never a
        // background thread.
        release_gpu_resources();
        std::string why;
        if (!reinit_gpu_resources(hwnd, queue, swap_chain1, why)) {
            // Final-audit finding (Minor): reinit_gpu_resources() can fail partway through (e.g.
            // GetBuffer/CreateCommandAllocator failing after GetDevice/CreateDescriptorHeap already
            // succeeded), leaving device_/rtv_heap_/back_buffers_/etc. partially populated with live
            // COM references. Without this call, those stayed held until the next retry attempt (up
            // to kReinitRetryIntervalCalls calls later) - blocking the game's own ResizeBuffers via
            // our dangling back-buffer references in the meantime. release_gpu_resources() is
            // null-safe per-resource and already called once just above (line 340), right before
            // this reinit attempt, so calling it again here on a partial failure is always safe
            // (worst case, its own early-return guard makes it a no-op).
            release_gpu_resources();
            current_swap_chain_ = nullptr;
            last_failed_swap_chain_ = swap_chain;
            calls_since_last_failed_reinit_ = 0;
            set_status(RendererStatus::Error,
                       why.empty() ? "Dx12Renderer: failed to (re)initialize GPU/ImGui resources" : why);
            return;
        }
        last_failed_swap_chain_ = nullptr;
        calls_since_last_failed_reinit_ = 0;
        current_swap_chain_ = swap_chain;
        menu_toggle_.set_blocked(false);  // drawing again, possibly on another chain
        bound_hwnd_ = hwnd;
        // C-1: remember this successful bind's full entry, keyed by this pointer, so a later
        // same-pointer rebind (after a transient failure clears current_swap_chain_ with no new
        // on_create_swap_chain in between) always has somewhere to recover hwnd/queue/swap_chain1
        // from, even once Fix 4 has erased the original pending_swap_chains_ entry below.
        bound_key_ = key;
        bound_entry_ = PendingSwapChain{hwnd, queue, swap_chain1};
        calls_since_bound_chain_presented_ = 0;  // I-4: this chain is presenting right now
        ++reinit_count_;
        frame_count_ = 0;  // proof-of-life label is "frames presented since last (re)init"

        // Fix 4: erase the pending entry now that it has actually been consumed by a successful
        // bind - don't leave an already-bound entry sitting in the map for the rest of the game
        // process's lifetime. (A no-op if this bind came from the C-1 bound_entry_ fallback above,
        // since that key is already absent from the map.)
        if (has_pending) {
            std::lock_guard<std::mutex> lock(pending_swap_chains_mutex_);
            erase_pending_locked(key);
        }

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
    // Fix 2: see handle_before_present()'s own comment above.
    std::lock_guard<std::mutex> state_lock(state_mutex_);
    // Finding I4: a Present (successful or failed) reported for a swap chain this renderer is not
    // bound to (and never pending-bound to, if not yet bound at all) must not touch our own state -
    // e.g. a second overlay or a D3D11 caller sharing the same hooked vtable slots, or - before
    // handle_before_present() ever rebinds us to it - some other chain's own Present.
    if (!is_bound_swap_chain(swap_chain)) return;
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
    // Fix 2: see handle_before_present()'s own comment above.
    std::lock_guard<std::mutex> state_lock(state_mutex_);
    if (!swap_chain) return;
    // Finding I4: same filtering as handle_present() above - a resize reported for a swap chain
    // this renderer is not bound (or pending-bound) to must not release/rebuild our own back-buffer
    // state, up to and including a cross-device GetBuffer()/CreateRenderTargetView() call against a
    // foreign swap chain's buffers if that chain belongs to a different device.
    if (!is_bound_swap_chain(swap_chain)) return;

    // Problem B (real-game log): is_bound_swap_chain() above also accepts a swap chain this
    // renderer has only ever seen an on_create_swap_chain for - never actually bound via a
    // successful reinit_gpu_resources() call (current_swap_chain_ is still null, or some other
    // pointer, right now). CryEngine-family games (KCD2's own engine family) commonly call
    // ResizeBuffers once, right after creating a swap chain at a default size, before the first
    // real Present - i.e. before handle_before_present() has ever run reinit_gpu_resources() for
    // this chain. device_ (recreate_back_buffer_resources()'s own gate below) is only ever set
    // inside reinit_gpu_resources(), so proceeding here used to fail immediately with "GPU
    // resources are not initialized" - a real, observed false Error transition that self-healed
    // only once the game's first real Present arrived. There is genuinely nothing to release (no
    // GPU resources exist yet for this chain) and nothing to recreate (the eventual first bind via
    // handle_before_present() already picks up the then-current dimensions straight off
    // IDXGISwapChain1::GetDesc1() itself) - so this is an honest no-op, not a masked error, and it
    // must not touch current_swap_chain_/held_buffer_refs_/rtv_count_, which are only meaningful
    // for the chain this renderer is actually bound to. A resize on the chain this renderer IS
    // bound to (swap_chain == current_swap_chain_) falls through to the unchanged logic below.
    if (swap_chain != current_swap_chain_) {
        return;
    }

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
    srv_heap_desc.NumDescriptors = 2;  // the ImGui font atlas, the item icons.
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

    // Finding C1: the ImGui context and its Win32 backend are created once, for the HWND's entire
    // lifetime - not torn down and recreated on every reinit the way they used to be. See this
    // method's own doc comment in dx12_renderer.hpp.
    if (!ensure_imgui_context_and_win32_backend(hwnd, why)) {
        return false;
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
    dx12_backend_initialized_ = true;

    queue_ = queue;  // borrowed - the hook's own contract: never Release()d by this class.
    hwnd_ = hwnd;
    gpu_initialized_ = true;
    return true;
}

void Dx12Renderer::release_win32_backend_if_hwnd_changed(HWND hwnd) {
    if (!win32_backend_initialized_ || imgui_backend_hwnd_ == hwnd) return;
    // A reinit bound to a different window than the one the Win32 backend/subclass are currently
    // live for (rare, but not impossible - e.g. the game recreating its window along with its
    // device) - shut the stale backend/subclass down first so ensure_imgui_context_and_win32_backend()
    // can cleanly rebind to the new hwnd.
    kt::render::remove_win32_input();
    ImGui_ImplWin32_Shutdown();
    win32_backend_initialized_ = false;
    imgui_backend_hwnd_ = nullptr;
}

bool Dx12Renderer::ensure_imgui_context_and_win32_backend(HWND hwnd, std::string& why) {
    // Finding C1: created exactly once, for the HWND's entire lifetime - never destroyed and
    // recreated on an ordinary reinit (that used to be exactly what let win32_input.cpp's subclass
    // call ImGui::GetIO() against a destroyed context between a release and the next reinit).
    if (!imgui_context_initialized_) {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        // Finding I1: ImGui's own defaults are relative to the game process's current working
        // directory, which would write imgui.ini/imgui.log into the game's own install folder -
        // this project's rule is that all trainer data stays under
        // %LOCALAPPDATA%\KCD2Trainer-V2. This stage has no settings UI yet, so disabling
        // persistence entirely is simplest/safest; Stage 2B can revisit if persisted window
        // positions are ever wanted.
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        // ESP-1: error recovery stays on (default) so a mis-stacked frame is rewound instead of crashing,
        // but its assert is turned off - a recoverable UI error must never halt the game we are injected in.
        io.ConfigErrorRecoveryEnableAssert = false;
        kt::render::add_ui_font(io);  // Stage 3: Polish/Czech item names need Latin Extended-A glyphs
        kt::render::apply_theme();
        imgui_context_initialized_ = true;
    }

    release_win32_backend_if_hwnd_changed(hwnd);

    if (!win32_backend_initialized_) {
        if (!ImGui_ImplWin32_Init(hwnd)) {
            why = "Dx12Renderer: ImGui_ImplWin32_Init failed";
            return false;
        }
        win32_backend_initialized_ = true;
        imgui_backend_hwnd_ = hwnd;
    }

    // (Re-)subclass this hwnd's WndProc now that ImGui_ImplWin32 is live for it - idempotent if
    // already installed for this same hwnd (install_win32_input()'s own contract). Not fatal if it
    // fails: the renderer still draws, just without INSERT/ESC toggle or click-through gating for
    // this window - logged, not treated as a reinit failure.
    // V1 focus-steal port: wires Dx12Renderer::is_exclusive_fullscreen() (via the trampoline, same
    // pattern as the hook callbacks above) into win32_input.cpp's open-transition logic, so it never
    // has to call SetForegroundWindow() while KCD2 is in DXGI exclusive fullscreen - see
    // win32_input.hpp's own header comment and is_exclusive_fullscreen()'s doc comment above.
    if (!kt::render::install_win32_input(hwnd, menu_toggle_, &Dx12Renderer::trampoline_is_exclusive_fullscreen)) {
        kt::log::warn("Dx12Renderer: failed to install the WndProc input subclass - INSERT/ESC menu "
                       "toggle and click-through gating will not function for this window");
    }
    return true;
}

void Dx12Renderer::shutdown_imgui_context_and_win32_backend() {
    // Finding C1: the counterpart to ensure_imgui_context_and_win32_backend() - called only from
    // the destructor (see that call site's own comment for why production code never reaches this
    // via any other path).
    if (win32_backend_initialized_) {
        ImGui_ImplWin32_Shutdown();
        win32_backend_initialized_ = false;
        imgui_backend_hwnd_ = nullptr;
    }
    if (imgui_context_initialized_) {
        if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
        imgui_context_initialized_ = false;
    }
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

    // Finding C1: ImGui_ImplDX12 is tied to the device/queue being released below, so it is torn
    // down on every reinit/device-loss cycle, same as before this fix - but the ImGui context and
    // its Win32 backend (ImGui_ImplWin32_Init/Shutdown, CreateContext/DestroyContext) are
    // deliberately NOT touched here anymore; they live for the HWND's entire lifetime (see
    // shutdown_imgui_context_and_win32_backend(), called only from the destructor).
    if (dx12_backend_initialized_) {
        ImGui_ImplDX12_Shutdown();
        dx12_backend_initialized_ = false;
    }

    release_item_icons();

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

bool Dx12Renderer::is_window_alive(HWND hwnd) const {
    return hwnd != nullptr && ::IsWindow(hwnd) != FALSE;
}

// V1 focus-steal port: see this method's own doc comment in dx12_renderer.hpp. Fix-loop round 1:
// "nothing bound yet" now defaults to true (cannot determine -> assume exclusive fullscreen -> skip
// the foreground steal), not false - see the doc comment for why the risk exists regardless of
// whether THIS renderer happens to have a chain bound right now.
bool Dx12Renderer::is_exclusive_fullscreen() const {
    std::lock_guard<std::mutex> lock(state_mutex_);  // I-5 pattern: see status()'s own comment above.
    if (!current_swap_chain_) return true;
    return query_exclusive_fullscreen_state(current_swap_chain_);
}

void Dx12Renderer::set_player_state_source(const IDataSource* source) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    ui_.player_state = source;
}

const IDataSource* Dx12Renderer::player_state_source_for_test() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return ui_.player_state;
}

void Dx12Renderer::set_ui_services(const std::function<void(kt::render::UiServices&)>& change) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    change(ui_);
}

void Dx12Renderer::set_item_browser(kt::render::ItemBrowserPanel* panel) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    ui_.items = panel;
}

kt::render::ItemBrowserPanel* Dx12Renderer::item_browser_for_test() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return ui_.items;
}

void Dx12Renderer::set_multiplayer_source(const IMultiplayerSource* source) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    ui_.multiplayer = source;
}

const IMultiplayerSource* Dx12Renderer::multiplayer_source_for_test() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return ui_.multiplayer;
}

// Fix-loop round 1: GetFullscreenState() failing now defaults to true (cannot determine -> assume
// exclusive fullscreen), not false - see this method's own doc comment in dx12_renderer.hpp.
bool Dx12Renderer::query_exclusive_fullscreen_state(IDXGISwapChain* swap_chain) const {
    BOOL fullscreen = FALSE;
    const HRESULT hr = swap_chain->GetFullscreenState(&fullscreen, nullptr);
    if (FAILED(hr)) return true;
    return fullscreen != FALSE;
}

bool Dx12Renderer::trampoline_is_exclusive_fullscreen() {
    // V1 focus-steal port: `true` ("cannot determine -> assume exclusive fullscreen -> skip the
    // steal") if s_active is null - this is now the SAME conservative direction is_exclusive_
    // fullscreen() itself uses for its own "nothing bound yet" case (fix-loop round 1 flipped that
    // to match - see this function's own doc comment in dx12_renderer.hpp), not the opposite of it.
    return !s_active || s_active->is_exclusive_fullscreen();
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

void Dx12Renderer::release_item_icons() {
    ui_.icon_texture = 0;
    if (icon_texture_) icon_texture_->Release();
    if (icon_upload_) icon_upload_->Release();
    icon_texture_ = icon_upload_ = nullptr;
    icon_upload_fence_ = 0;
    icon_upload_failed_ = false;
}

// Called while command_list_ is recording this frame, before anything is drawn. Does nothing until the
// items worker has read the icons, and at most one upload per device. A failure costs only the icons.
void Dx12Renderer::upload_item_icons() {
    if (icon_upload_ && icon_upload_fence_ && fence_->GetCompletedValue() >= icon_upload_fence_) {
        icon_upload_->Release();
        icon_upload_ = nullptr;
    }
    if (icon_texture_ || icon_upload_failed_ || !ui_.items) return;
    const auto atlas = ui_.items->icon_atlas();
    if (!atlas) return;
    const auto failed = [this](const char* what, HRESULT hr) {
        release_item_icons();
        icon_upload_failed_ = true;
        kt::log::warn(std::string("Dx12Renderer: item icons not shown - ") + what + " failed (HRESULT " +
                      std::to_string(static_cast<long>(hr)) + ")");
    };

    D3D12_RESOURCE_DESC tex{};
    tex.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    tex.Width = items::IconAtlas::kWidth;
    tex.Height = atlas->height;
    tex.DepthOrArraySize = 1;
    tex.MipLevels = 1;
    tex.Format = DXGI_FORMAT_BC7_UNORM;
    tex.SampleDesc.Count = 1;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    HRESULT hr = device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &tex, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                  IID_ID3D12Resource, reinterpret_cast<void**>(&icon_texture_));
    if (FAILED(hr)) return failed("creating the texture", hr);

    D3D12_RESOURCE_DESC buf{};
    buf.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buf.Width = atlas->bc7.size();
    buf.Height = buf.DepthOrArraySize = buf.MipLevels = 1;
    buf.SampleDesc.Count = 1;
    buf.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    hr = device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buf, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                          IID_ID3D12Resource, reinterpret_cast<void**>(&icon_upload_));
    if (FAILED(hr)) return failed("creating the upload buffer", hr);
    void* mapped = nullptr;
    const D3D12_RANGE nothing_read{0, 0};
    hr = icon_upload_->Map(0, &nothing_read, &mapped);
    if (FAILED(hr)) return failed("mapping the upload buffer", hr);
    std::memcpy(mapped, atlas->bc7.data(), atlas->bc7.size());
    icon_upload_->Unmap(0, nullptr);

    static_assert(items::IconAtlas::kRowPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT == 0);
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource = icon_upload_;
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint.Footprint = {tex.Format, items::IconAtlas::kWidth, atlas->height, 1, items::IconAtlas::kRowPitch};
    to.pResource = icon_texture_;
    to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    command_list_->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    D3D12_RESOURCE_BARRIER ready{};
    ready.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    ready.Transition.pResource = icon_texture_;
    ready.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    ready.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    ready.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    command_list_->ResourceBarrier(1, &ready);

    const UINT step = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = srv_heap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = srv_heap_->GetGPUDescriptorHandleForHeapStart();
    cpu.ptr += step;
    gpu.ptr += step;
    device_->CreateShaderResourceView(icon_texture_, nullptr, cpu);
    ui_.icon_texture = gpu.ptr;
    kt::log::info("Dx12Renderer: " + std::to_string(atlas->cells.size()) + " item icons uploaded");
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

    // Finding C2: replay every raw Win32 message the window thread queued since the last frame
    // through ImGui_ImplWin32_WndProcHandler() here, on the Present thread, immediately before
    // NewFrame() - this is the only place ImGui_ImplWin32_WndProcHandler() is ever called now; the
    // window-thread subclass (win32_input.cpp) never calls it directly anymore.
    kt::render::drain_input_queue_for_imgui();

    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    // Problem A cursor handling (real-game report): drive ImGuiIO::MouseDrawCursor from the same
    // menu-open read used for drawing the window below - a single read, so the cursor-visibility
    // decision and the draw decision can never diverge within one frame. Never ShowCursor()/
    // ClipCursor() here - see desired_mouse_draw_cursor()'s own doc comment in win32_input.hpp for
    // why.
    const bool menu_open = menu_toggle_.is_open();
    ImGui::GetIO().MouseDrawCursor = kt::render::desired_mouse_draw_cursor(menu_open);
    // Drawn here, inside draw_frame() (i.e. inside handle_before_present()), not after the real
    // Present call: anything drawn after Present lands in the next back buffer and is overwritten
    // by the game's own next frame, so it would never be visible.
    // draw_frame() runs here already holding state_mutex_ (see handle_before_present() above), so ui_ is
    // read directly. The window only draws snapshots and queues work - no game access, no I/O.
    // frame() runs with the menu closed too: key binds, ESP, crosshair, notices.
    if (menu_open) upload_item_icons();
    main_window_.frame(ui_, menu_toggle_, frame_count_, status_);
    ImGui::Render();
    // Finding C2: publish this frame's want-capture flags for the window thread's should_swallow()
    // to read via atomics, instead of that thread ever reading ImGui::GetIO() itself.
    {
        const ImGuiIO& io = ImGui::GetIO();
        kt::render::publish_want_capture_flags(io.WantCaptureMouse, io.WantCaptureKeyboard);
    }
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
            if (icon_upload_ && icon_upload_fence_ == 0) icon_upload_fence_ = value;
        }
    }
}

}  // namespace kt
