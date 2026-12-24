// Dx12Renderer's device/swap-chain identity-tracking state machine, proven without a real GPU via
// FakeDx12Renderer: it overrides the seams that talk to kt::render::install() and real D3D12/ImGui
// (do_install/reinit_gpu_resources/release_gpu_resources/get_back_buffer_size/draw_frame), and
// drives the real, production handle_create_swap_chain/handle_before_present/handle_present
// methods via simulate_* helpers that stand in for the real trampoline callbacks. The live-GPU
// correctness of the real D3D12/ImGui calls (reinit_gpu_resources/draw_frame's actual bodies) is
// not exercised here - see Task 10's real-game run for that.
#include "render/dx12_renderer.hpp"
#include "render/item_browser_panel.hpp"
#include "data/mp_data_source.hpp"
#include "engine/sp_data_source.hpp"
#include "items/item_repository.hpp"
#include "test.hpp"

#include <atomic>
#include <cstdint>
#include <thread>

using namespace kt;

namespace {

IDXGISwapChain1* fake_swap_chain(int id) { return reinterpret_cast<IDXGISwapChain1*>(static_cast<std::uintptr_t>(id)); }
IDXGISwapChain* fake_swap_chain_base(int id) { return reinterpret_cast<IDXGISwapChain*>(static_cast<std::uintptr_t>(id)); }

class FakeDx12Renderer : public Dx12Renderer {
public:
    void set_install_result(bool ok, std::string why) {
        install_ok_ = ok;
        install_why_ = std::move(why);
    }

    void simulate_create_swap_chain(int id) {
        handle_create_swap_chain(fake_hwnd_, fake_queue_, fake_swap_chain(id));
    }

    // Fix 3 coverage: lets a test create a pending entry for a DIFFERENT window than fake_hwnd_ (a
    // genuinely different swap chain/window, as opposed to the same-hwnd-recreation legitimate
    // rebind case every other simulate_create_swap_chain() call exercises).
    void simulate_create_swap_chain_for_hwnd(int id, HWND hwnd) {
        handle_create_swap_chain(hwnd, fake_queue_, fake_swap_chain(id));
    }

    HWND fake_hwnd_for_test() const { return fake_hwnd_; }

    void simulate_present(int id, HRESULT hr) {
        IDXGISwapChain* sc = fake_swap_chain_base(id);
        handle_before_present(sc);
        handle_present(sc, hr);
    }

    // Stands in for the real trampoline_on_resize_buffers -> handle_resize_buffers call. `new_count`
    // /`width`/`height` stand in for what a real IDXGISwapChain1::GetDesc1() call would report after
    // the real ResizeBuffers call - get_swap_chain_buffer_desc() (overridden below) hands these back
    // instead of touching a real swap chain. Before `before=false` is ever asked, the "default fake
    // buffer count" (2) is what a normal (non-resize) reinit sees too - see the ctor default below.
    void simulate_resize_buffers(int id, bool before, UINT new_count, UINT width, UINT height) {
        desc_count_ = new_count;
        desc_width_ = width;
        desc_height_ = height;
        handle_resize_buffers(fake_swap_chain_base(id), before);
    }

    // Makes the next get_swap_chain_buffer_desc() call (i.e. the next before=false handling) report
    // failure, standing in for "ResizeBuffers appears to have failed" - GetDesc1 itself failing, or
    // reporting a zero buffer count/size, in production.
    void simulate_resize_buffers_desc_failure() { desc_should_fail_ = true; }

    // Returns whether draw_frame() actually ran for this call (i.e. the back buffer was not
    // zero-sized) - standing in for "a frame was drawn, nothing was divided by zero."
    bool simulate_present_with_buffer_size(int id, UINT width, UINT height) {
        override_size_ = true;
        override_width_ = width;
        override_height_ = height;
        drew_this_call_ = false;
        IDXGISwapChain* sc = fake_swap_chain_base(id);
        handle_before_present(sc);
        const bool drew = drew_this_call_;
        handle_present(sc, S_OK);
        override_size_ = false;
        return drew;
    }

    int reinit_calls_for_test() const { return reinit_calls_; }
    // Final-audit fix (Minor): lets a test confirm release_gpu_resources() actually runs on a
    // failed reinit, not just a successful teardown/resize - the real bug this guards against left
    // partial GPU resources (device_/back_buffers_/etc.) held until the next retry attempt.
    int release_calls_for_test() const { return release_calls_; }

    // Stands in for recreate_back_buffer_resources()'s real GetBuffer/CreateCommandAllocator loops
    // failing partway through (e.g. a transient OOM) - lets a test drive handle_resize_buffers()'s
    // failure branch without needing a real D3D12 object.
    void set_recreate_back_buffer_result(bool ok, std::string why) {
        recreate_ok_ = ok;
        recreate_why_ = std::move(why);
    }

    // Finding I3: lets a test drive reinit_gpu_resources() failures on demand, without needing a
    // real D3D12 object, to exercise handle_before_present()'s retry backoff.
    void set_reinit_result(bool ok, std::string why) {
        reinit_ok_ = ok;
        reinit_why_ = std::move(why);
    }

    // I-4 (independent review, Important): lets a test simulate the bound hwnd becoming an invalid
    // window (e.g. the game recreated its window on a display-mode/monitor change) without a real
    // ::IsWindow() call, which would always report a fake test HWND as invalid regardless of intent.
    void set_bound_window_alive(bool alive) { window_alive_ = alive; }

    // What the menu key does, and whether the menu would then swallow input.
    bool press_menu_key_for_test() {
        menu_toggle_for_test().on_key(menu_toggle_for_test().open_key(), true, false);
        return menu_toggle_for_test().is_open();
    }

    void simulate_present_queue(int id, std::uintptr_t queue) {
        handle_present_queue(fake_swap_chain_base(id), reinterpret_cast<ID3D12CommandQueue*>(queue));
    }
    std::uintptr_t last_reinit_queue_for_test() const { return last_reinit_queue_; }

    // Late injection: what the real implementation reads out of a swap chain it never saw created.
    void set_existing_swap_chain_findable(bool v) { findable_ = v; }

protected:
    bool find_existing_swap_chain(IDXGISwapChain* sc, HWND& hwnd, ID3D12CommandQueue*& queue,
                                  IDXGISwapChain1*& sc1) override {
        if (!findable_) return false;
        hwnd = fake_hwnd_;
        queue = fake_queue_;
        sc1 = static_cast<IDXGISwapChain1*>(sc);
        return true;
    }
    bool do_install(std::string& why) override {
        why = install_why_;
        return install_ok_;
    }
    void do_remove() override {}

    bool reinit_gpu_resources(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain,
                               std::string& why) override {
        ++reinit_calls_;
        last_reinit_queue_ = reinterpret_cast<std::uintptr_t>(queue);
        // C-1 (independent review, Critical): match production's own reinit_gpu_resources() null
        // check (dx12_renderer.cpp's real implementation fails immediately with "missing
        // hwnd/queue/swap-chain" if any of these is null). Before this fix, this fake silently
        // ignored null arguments and returned success/failure based only on reinit_ok_ - which hid a
        // real regression (Fix 4 erasing a pending entry on consume meant a later same-pointer
        // rebind, after a transient failure cleared current_swap_chain_, had no pending entry left
        // to supply hwnd/queue/swap_chain1 from, so production would have called this with nulls
        // forever) that this fidelity gap let the existing recovery tests pass despite the bug.
        if (!hwnd || !queue || !swap_chain) {
            why = "FakeDx12Renderer: missing hwnd/queue/swap-chain (matches production's own check)";
            return false;
        }
        if (!reinit_ok_) {
            why = reinit_why_;
            return false;
        }
        return true;
    }
    void release_gpu_resources() override { ++release_calls_; }

    bool get_back_buffer_size(IDXGISwapChain*, UINT& width, UINT& height) const override {
        if (override_size_) {
            width = override_width_;
            height = override_height_;
            return true;
        }
        width = 1920;
        height = 1080;
        return true;
    }

    void draw_frame(IDXGISwapChain*) override { drew_this_call_ = true; }

    // ---- resize-handling seam: no real D3D12 object is ever touched through these ----
    bool get_swap_chain_buffer_desc(IDXGISwapChain*, UINT& count, UINT& width, UINT& height) const override {
        if (desc_should_fail_) return false;
        count = desc_count_;
        width = desc_width_;
        height = desc_height_;
        return true;
    }
    void release_back_buffer_resources() override {}
    bool recreate_back_buffer_resources(IDXGISwapChain*, UINT, std::string& why) override {
        if (!recreate_ok_) {
            why = recreate_why_;
            return false;
        }
        return true;
    }

    // I-4: real implementation calls ::IsWindow(hwnd); fake stands in with a settable bool so a test
    // can simulate the bound window dying without a real HWND.
    bool is_window_alive(HWND) const override { return window_alive_; }

    // V1 focus-steal port: real implementation calls the real IDXGISwapChain::GetFullscreenState()
    // against `swap_chain` - this file's fake "swap chains" are bare integers (reinterpret_cast,
    // never dereferenced), so a real call would be undefined behavior. Fake stands in with a
    // settable bool, same pattern as is_window_alive() just above.
    bool query_exclusive_fullscreen_state(IDXGISwapChain*) const override { return fake_exclusive_fullscreen_; }

public:
    void set_exclusive_fullscreen_for_test(bool v) { fake_exclusive_fullscreen_ = v; }

private:
    bool install_ok_ = true;
    std::string install_why_;
    HWND fake_hwnd_ = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x1000));
    ID3D12CommandQueue* fake_queue_ = reinterpret_cast<ID3D12CommandQueue*>(static_cast<std::uintptr_t>(0x2000));
    int reinit_calls_ = 0;
    int release_calls_ = 0;
    bool override_size_ = false;
    UINT override_width_ = 0;
    UINT override_height_ = 0;
    bool drew_this_call_ = false;
    // "default fake buffer count" a normal (non-resize) reinit sees via get_swap_chain_buffer_desc().
    UINT desc_count_ = 2;
    UINT desc_width_ = 1920;
    UINT desc_height_ = 1080;
    bool desc_should_fail_ = false;
    bool recreate_ok_ = true;
    std::string recreate_why_;
    bool reinit_ok_ = true;
    std::string reinit_why_;
    std::uintptr_t last_reinit_queue_ = 0;
    bool findable_ = false;
    bool window_alive_ = true;  // I-4: default alive, matching every pre-existing test's assumption.
    // V1 focus-steal port: default false, matching DXGI's own non-fullscreen default state.
    bool fake_exclusive_fullscreen_ = false;
};

}  // namespace

TEST(dx12_renderer_starts_as_not_implemented) {
    Dx12Renderer r;
    CHECK(r.status() == RendererStatus::NotImplemented);
    CHECK(!r.unavailable_reason().empty());
}

// Independent review (Minor): nothing previously exercised set_player_state_source() at all. The
// full draw_frame() integration (the player_state_source_ ? ... : ... branch) stays outside any
// host test - same pre-existing boundary as every other real-GPU call this class makes, since
// FakeDx12Renderer's draw_frame() override is a no-op - but the setter itself is plain state and
// is worth covering directly.
TEST(dx12_renderer_set_player_state_source_stores_what_it_is_given) {
    Dx12Renderer r;
    CHECK(r.player_state_source_for_test() == nullptr);
    SinglePlayerDataSource source;
    r.set_player_state_source(&source);
    CHECK(r.player_state_source_for_test() == &source);
    r.set_player_state_source(nullptr);
    CHECK(r.player_state_source_for_test() == nullptr);
}

TEST(dx12_renderer_reports_install_failure_reason_verbatim) {
    FakeDx12Renderer r;
    r.set_install_result(false, "CreateDXGIFactory2 failed");
    CHECK(!r.try_install());
    CHECK(r.status() == RendererStatus::Error);
    CHECK_EQ(r.unavailable_reason(), std::string("CreateDXGIFactory2 failed"));
}

TEST(dx12_renderer_is_active_only_after_a_real_present_callback_fires) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    CHECK(r.try_install());
    r.simulate_create_swap_chain(1);
    CHECK(r.status() == RendererStatus::NotImplemented);  // installed, no Present yet
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
}

TEST(dx12_renderer_reinitializes_synchronously_when_the_swap_chain_identity_changes) {
    // Device-lost recovery: a NEW swap-chain pointer (the game recreating its device) must trigger
    // re-init the next time on_present fires for it - not on a separate thread, not via a retry
    // loop (correction point 3).
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
    const HRESULT device_removed = static_cast<HRESULT>(0x887A0005);
    r.simulate_present(1, device_removed);
    CHECK(r.status() == RendererStatus::Error);
    r.simulate_create_swap_chain(2);  // the game recreated its device/swap chain
    r.simulate_present(2, S_OK);      // same thread, same call, no polling involved
    CHECK(r.status() == RendererStatus::Active);
    CHECK_EQ(r.reinit_count_for_test(), 2);  // confirms re-init actually ran a second time
    CHECK_EQ(r.reinit_calls_for_test(), 2);
}

TEST(dx12_renderer_skips_drawing_on_a_zero_size_back_buffer) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    CHECK(r.simulate_present_with_buffer_size(1, 0, 0) == false);  // drew nothing, no divide-by-zero
}

TEST(dx12_renderer_releases_every_backbuffer_reference_before_resize) {
    // Not just the descriptor-heap slot: ResizeBuffers itself fails if any COM reference to a back
    // buffer is still outstanding (correction point 4) - so the *reference count*, not only the RTV
    // heap's logical size, must reach zero before `before=true` returns.
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.held_buffer_refs_for_test() > 0);
    r.simulate_resize_buffers(1, /*before=*/true, /*new_count=*/2, /*width=*/1920, /*height=*/1080);
    CHECK_EQ(r.held_buffer_refs_for_test(), 0u);
    CHECK_EQ(r.rtv_count_for_test(), 0u);
}

// ---- Problem B (real-game log): a ResizeBuffers call that arrives before this renderer's first
// real Present (i.e. before handle_before_present() has ever run reinit_gpu_resources() for this
// swap chain) used to fall into recreate_back_buffer_resources(), which immediately failed with
// "GPU resources are not initialized" because device_ is only ever set inside
// reinit_gpu_resources() - a real, observed false-Error transition, self-healing only once the
// game's first real Present arrived ~4 seconds later. is_bound_swap_chain() accepts this swap
// chain (it has a pending_swap_chains_ entry from on_create_swap_chain), but current_swap_chain_ is
// still null - the chain was never actually bound/initialized. There is nothing to release and
// nothing to recreate for it: the eventual first bind picks up the then-current dimensions off
// IDXGISwapChain1::GetDesc1() itself. This must be a silent no-op, not an Error, and must not touch
// state meant for a bound chain.
TEST(dx12_renderer_resize_before_first_bind_is_a_silent_noop) {
    // Independent-review minor finding (Problem B, fix-round 2): FakeDx12Renderer's own
    // recreate_back_buffer_resources() override defaults to success (recreate_ok_ = true) and does
    // not model production's real "device_ is null -> fail" gate at all - so without explicitly
    // forcing a failure here, this test would never actually exercise the real production failure
    // mode (recreate_back_buffer_resources() returning false because device_/gpu_initialized_ were
    // never set) that the real-game log showed. set_recreate_back_buffer_result(false, ...) below
    // makes this fake mirror "this would have failed in production before the first bind" - so the
    // assertions below prove the fix skips the resize entirely (recreate_back_buffer_resources() is
    // never even reached), not merely that this fake happened not to fail on its own.
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);  // on_create_swap_chain seen - but never presented/bound yet
    CHECK(r.status() == RendererStatus::NotImplemented);  // installed, no Present yet (honest status)
    r.set_recreate_back_buffer_result(false, "GPU resources are not initialized");

    r.simulate_resize_buffers(1, /*before=*/true, /*new_count=*/2, /*width=*/1920, /*height=*/1080);
    r.simulate_resize_buffers(1, /*before=*/false, /*new_count=*/2, /*width=*/1920, /*height=*/1080);

    CHECK(r.status() == RendererStatus::NotImplemented);  // no false Error transition
    CHECK_EQ(r.reinit_calls_for_test(), 0);                // never attempted a reinit for this resize
    CHECK(r.current_swap_chain_for_test() == nullptr);     // still genuinely unbound
    CHECK_EQ(r.held_buffer_refs_for_test(), 0u);           // untouched - nothing was ever bound
    CHECK_EQ(r.rtv_count_for_test(), 0u);

    // The eventual first real Present must still work normally afterward - this fix must not wedge
    // the renderer, only skip the premature resize. set_recreate_back_buffer_result(false, ...)
    // above only affects handle_resize_buffers()'s own recreate call, not reinit_gpu_resources(), so
    // this still succeeds.
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
}

TEST(dx12_renderer_recreates_rtv_heap_when_buffer_count_changes) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);  // default fake buffer count (2)
    r.simulate_resize_buffers(1, true, /*new_count=*/3, 2560, 1440);
    r.simulate_resize_buffers(1, false, /*new_count=*/3, 2560, 1440);
    CHECK_EQ(r.rtv_count_for_test(), 3u);  // not still sized for the old count
    CHECK_EQ(r.held_buffer_refs_for_test(), 3u);
    CHECK(r.status() == RendererStatus::Active);  // resize alone must not leave the renderer in Error
}

TEST(dx12_renderer_resize_round_trip_preserves_active_status_across_multiple_resizes) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    r.simulate_resize_buffers(1, true, 2, 1920, 1080);
    r.simulate_resize_buffers(1, false, 2, 1920, 1080);
    CHECK_EQ(r.rtv_count_for_test(), 2u);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
}

TEST(dx12_renderer_goes_to_error_when_resize_buffers_did_not_actually_take_effect) {
    // HookCallbacks::on_resize_buffers's signature is just (swap_chain, before) - no HRESULT. This
    // renderer must not blindly assume the real ResizeBuffers call succeeded just because
    // `before=false` was asked for; if the swap chain cannot report a valid buffer count/size right
    // after, that is the failure signal, and the renderer goes to Error rather than recreating
    // against stale/wrong state.
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
    r.simulate_resize_buffers(1, true, 2, 1920, 1080);
    r.simulate_resize_buffers_desc_failure();
    r.simulate_resize_buffers(1, false, 2, 1920, 1080);
    CHECK(r.status() == RendererStatus::Error);
    CHECK(!r.unavailable_reason().empty());
}

TEST(dx12_renderer_resize_recreate_failure_sets_error_and_recovers_on_next_present) {
    // If the real recreate_back_buffer_resources() (its GetBuffer/CreateCommandAllocator loops)
    // fails partway through, it must never leave back_buffers_/command_allocators_ sized to the new
    // count with some null entries inside - draw_frame()'s guards only check .empty()/.size(), not
    // individual entries, so a half-filled vector would crash the next frame instead of being safely
    // skipped. This also proves the state-machine half of that fix: on this failure,
    // handle_resize_buffers() must report Error AND reset current_swap_chain_ (same recovery pattern
    // as handle_before_present()'s own reinit-failure branch) so the very next Present against this
    // same, unchanged swap-chain pointer is treated as an identity change and forces a full, clean
    // reinit - instead of the renderer staying permanently wedged against this one failed resize.
    //
    // C-1 (independent review, Critical): this is also the test that exposed the Fix-4 regression -
    // by the time this test's final simulate_present(1, S_OK) runs, Fix 4 has already erased this
    // swap chain's pending_swap_chains_ entry (consumed by the very first successful bind above), so
    // there is no pending entry left to supply hwnd/queue/swap_chain1 from. Before C-1's fix,
    // reinit_gpu_resources() below was called with all-null arguments and - once FakeDx12Renderer's
    // own null check (added for this same review round) matched production's real check - would fail
    // forever instead of recovering. See Dx12Renderer::bound_entry_/bound_key_ in dx12_renderer.hpp.
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
    r.simulate_resize_buffers(1, true, 2, 1920, 1080);
    r.set_recreate_back_buffer_result(false, "simulated GetBuffer failure after ResizeBuffers");
    r.simulate_resize_buffers(1, false, 2, 1920, 1080);
    CHECK(r.status() == RendererStatus::Error);
    CHECK_EQ(r.unavailable_reason(), std::string("simulated GetBuffer failure after ResizeBuffers"));
    CHECK_EQ(r.held_buffer_refs_for_test(), 0u);  // no stale/partial count survives the failure
    CHECK_EQ(r.rtv_count_for_test(), 0u);
    const int reinit_before = r.reinit_calls_for_test();
    r.simulate_present(1, S_OK);  // same swap-chain pointer as ever - no new on_create_swap_chain
    CHECK_EQ(r.reinit_calls_for_test(), reinit_before + 1);  // forced a fresh reinit, not a draw
                                                              // against corrupted leftover state
    CHECK(r.status() == RendererStatus::Active);  // the fresh reinit recovered cleanly
}

TEST(dx12_renderer_recovers_the_same_swap_chain_pointer_after_a_failed_present_device_lost) {
    // C-1 (independent review, Critical), second call site: handle_present()'s FAILED(hr) branch
    // also clears current_swap_chain_ for recovery, with no new on_create_swap_chain in between (the
    // game didn't recreate the swap chain - this is a transient device-lost blip on the SAME
    // pointer). Once Fix 4 erases the pending entry on consume, there is nothing left in
    // pending_swap_chains_ to rebind from; the renderer must still recover via the retained
    // bound_entry_/bound_key_ fallback.
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
    CHECK_EQ(r.pending_swap_chain_count_for_test(), static_cast<std::size_t>(0));  // consumed (Fix 4)

    const HRESULT device_removed = static_cast<HRESULT>(0x887A0005);
    r.simulate_present(1, device_removed);  // device-lost on the SAME pointer - no new create_swap_chain
    CHECK(r.status() == RendererStatus::Error);

    const int reinit_before = r.reinit_calls_for_test();
    r.simulate_present(1, S_OK);  // same pointer as ever - must still be able to recover
    CHECK_EQ(r.reinit_calls_for_test(), reinit_before + 1);
    CHECK(r.status() == RendererStatus::Active);
}

// ---- Finding I3: failed-reinit retry backoff -----------------------------------------------

TEST(dx12_renderer_backs_off_failed_reinit_instead_of_retrying_every_present_call) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);

    r.set_reinit_result(false, "simulated reinit failure");
    r.simulate_present(1, S_OK);  // first attempt against this pointer: always tried immediately
    CHECK_EQ(r.reinit_calls_for_test(), 1);
    CHECK(r.status() == RendererStatus::Error);

    // Many more Present calls against the SAME still-failing swap-chain pointer must not retry on
    // every single one of them - only once kReinitRetryIntervalCalls calls have passed since the
    // last attempt.
    for (int i = 0; i < Dx12Renderer::kReinitRetryIntervalCalls - 1; ++i) {
        r.simulate_present(1, S_OK);
    }
    CHECK_EQ(r.reinit_calls_for_test(), 1);  // still backing off

    // Let the reinit succeed once the backoff window elapses, and confirm the retry actually
    // happens (this is a retry, not a permanent stall).
    r.set_reinit_result(true, "");
    r.simulate_present(1, S_OK);  // the kReinitRetryIntervalCalls-th call since the failure
    CHECK_EQ(r.reinit_calls_for_test(), 2);
    CHECK(r.status() == RendererStatus::Active);
}

// Final-audit fix (Minor, 2026-12-22): a failed reinit_gpu_resources() can leave partial GPU
// resources (device_/back_buffers_/etc.) held - release_gpu_resources() must run again on the
// failure path itself, not just once (unconditionally, before every attempt) at the top of
// handle_before_present(). Confirmed via the delta: a successful attempt only gets the
// unconditional pre-attempt call (+1); a failed attempt must get that SAME pre-attempt call plus
// this fix's own failure-branch call (+2).
TEST(dx12_renderer_releases_gpu_resources_again_on_a_failed_reinit_not_just_before_attempting_it) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);

    r.set_reinit_result(true, "");
    r.simulate_present(1, S_OK);  // successful attempt: exactly the unconditional pre-attempt call
    CHECK_EQ(r.release_calls_for_test(), 1);

    r.simulate_create_swap_chain(2);
    r.set_reinit_result(false, "simulated reinit failure");
    const int release_before = r.release_calls_for_test();
    r.simulate_present(2, S_OK);  // failed attempt: pre-attempt call + this fix's failure-branch call
    CHECK_EQ(r.release_calls_for_test(), release_before + 2);
    CHECK(r.status() == RendererStatus::Error);
}

TEST(dx12_renderer_does_not_back_off_a_brand_new_swap_chain_after_a_different_one_failed) {
    // The backoff must be scoped to the exact failing pointer - a NEW swap chain (the game
    // recreating its device) must always get an immediate first attempt, never delayed by some
    // other, unrelated pointer's own backoff window.
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.set_reinit_result(false, "simulated reinit failure for chain 1");
    r.simulate_present(1, S_OK);
    CHECK_EQ(r.reinit_calls_for_test(), 1);
    CHECK(r.status() == RendererStatus::Error);

    r.set_reinit_result(true, "");
    r.simulate_create_swap_chain(2);
    r.simulate_present(2, S_OK);  // a different pointer - must not be backed off
    CHECK_EQ(r.reinit_calls_for_test(), 2);
    CHECK(r.status() == RendererStatus::Active);
}

// ---- Finding I4: on_present/on_resize_buffers filtered to the bound swap chain --------------

TEST(dx12_renderer_ignores_resize_buffers_for_a_swap_chain_it_is_not_bound_to) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
    const unsigned int refs_before = r.held_buffer_refs_for_test();
    const unsigned int rtv_before = r.rtv_count_for_test();

    // ResizeBuffers(before=true) reported for an unrelated swap chain (id 99) this renderer was
    // never bound (or pending-bound) to - must be ignored entirely, not tear down our own
    // back-buffer references.
    r.simulate_resize_buffers(99, /*before=*/true, 2, 1920, 1080);
    CHECK_EQ(r.held_buffer_refs_for_test(), refs_before);
    CHECK_EQ(r.rtv_count_for_test(), rtv_before);
    CHECK(r.status() == RendererStatus::Active);
}

TEST(dx12_renderer_present_failure_does_not_overwrite_an_unrelated_failed_reinit_reason) {
    // Finding I4 (handle_present filtered to is_bound_swap_chain()) combined with Fix 3
    // (handle_before_present ignoring an unrelated swap chain outright while bound) means an
    // unrelated swap chain (id 99, never passed through on_create_swap_chain) now has NO effect at
    // all on an already-bound, Active renderer - not even an attempted-and-failed reinit. This is a
    // strictly stronger guarantee than this test's pre-Fix-3 version (which asserted only that a
    // reinit failure's *reason* wasn't overwritten); see
    // dx12_renderer_ignores_an_unrelated_swap_chain_presenting_while_bound_and_drawing below for the
    // dedicated Fix 3 coverage.
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);

    r.set_reinit_result(false, "simulated reinit failure for an unrelated swap chain");
    const HRESULT device_removed = static_cast<HRESULT>(0x887A0005);
    r.simulate_present(99, device_removed);
    // Fix 3: id 99 was never seen by on_create_swap_chain and is not the hwnd we're bound to, so
    // handle_before_present(99) must ignore it entirely - no reinit is even attempted, and the
    // already-Active renderer (still bound to chain 1) is left completely untouched.
    CHECK(r.status() == RendererStatus::Active);
    CHECK(r.unavailable_reason().empty());
    CHECK(r.current_swap_chain_for_test() == fake_swap_chain_base(1));
}

// ---- Fix 3 (final whole-branch re-review): handle_before_present must not unconditionally
// rebind/rebuild on every unrelated presenting swap chain ------------------------------------------

TEST(dx12_renderer_ignores_an_unrelated_swap_chain_presenting_while_bound_and_drawing) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
    const int reinit_before = r.reinit_calls_for_test();
    const unsigned long long frames_before = r.frame_count_for_test();

    // Id 99 presenting several times in a row - never seen by on_create_swap_chain (no pending
    // entry) and not our bound hwnd - must never cause a rebind/teardown of the renderer's real,
    // actively-bound-and-drawing state.
    for (int i = 0; i < 5; ++i) {
        r.simulate_present(99, S_OK);
    }

    CHECK_EQ(r.reinit_calls_for_test(), reinit_before);  // no reinit attempt was made for it
    CHECK(r.current_swap_chain_for_test() == fake_swap_chain_base(1));  // still bound to chain 1
    CHECK(r.status() == RendererStatus::Active);

    // Confirm chain 1 is still the one actually being drawn - a real present against it still
    // advances frame_count_.
    r.simulate_present(1, S_OK);
    CHECK_EQ(r.frame_count_for_test(), frames_before + 1);
}

TEST(dx12_renderer_ignores_a_pending_but_differently_hwnd_swap_chain_while_bound) {
    // A swap chain CAN have a pending_swap_chains_ entry (a legitimate on_create_swap_chain was
    // seen for it) and still be unrelated to this renderer's actual binding, if it was created for a
    // different window (e.g. a second overlay's own window). Fix 3 requires this to be ignored too,
    // not just the "no pending entry at all" case.
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
    const int reinit_before = r.reinit_calls_for_test();

    const HWND other_hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x9999));
    r.simulate_create_swap_chain_for_hwnd(99, other_hwnd);  // pending, but a different window
    r.simulate_present(99, S_OK);

    CHECK_EQ(r.reinit_calls_for_test(), reinit_before);
    CHECK(r.current_swap_chain_for_test() == fake_swap_chain_base(1));
    CHECK(r.status() == RendererStatus::Active);
}

TEST(dx12_renderer_rebinds_to_a_new_swap_chain_for_the_same_hwnd_while_still_bound) {
    // The legitimate "bound, same-HWND recreation" rebind case (Fix 3's condition (b)): the game
    // creates a brand-new swap chain object for the SAME window while we are still actively bound to
    // and drawing on the old one - no Present failure/device-lost event on the old chain first. This
    // must still rebind, not be ignored.
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
    const int reinit_before = r.reinit_calls_for_test();

    r.simulate_create_swap_chain(2);  // simulate_create_swap_chain() always uses the same fake hwnd
    r.simulate_present(2, S_OK);

    CHECK_EQ(r.reinit_calls_for_test(), reinit_before + 1);  // the rebind actually happened
    CHECK(r.current_swap_chain_for_test() == fake_swap_chain_base(2));
    CHECK(r.status() == RendererStatus::Active);
}

// ---- Fix 4 (final whole-branch re-review): pending_swap_chains_ must not grow unboundedly --------

TEST(dx12_renderer_erases_pending_entry_once_consumed_by_a_successful_bind) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    CHECK_EQ(r.pending_swap_chain_count_for_test(), static_cast<std::size_t>(1));
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
    // Consumed by the successful bind - must not be left sitting in the map forever.
    CHECK_EQ(r.pending_swap_chain_count_for_test(), static_cast<std::size_t>(0));
}

TEST(dx12_renderer_caps_pending_swap_chains_under_a_flood_of_unconsumed_creations) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    for (int i = 0; i < 50; ++i) {
        r.simulate_create_swap_chain_for_hwnd(i, reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x8000 + i)));
        CHECK(r.pending_swap_chain_count_for_test() <= Dx12Renderer::kMaxPendingSwapChains);
    }
    CHECK_EQ(r.pending_swap_chain_count_for_test(), Dx12Renderer::kMaxPendingSwapChains);
}

// ---- Fix 2 (final whole-branch re-review): handle_before_present()/handle_present()/
// handle_resize_buffers() read/write the same shared state (current_swap_chain_, held_buffer_refs_,
// rtv_count_, bound_hwnd_, ...) and DXGI does not guarantee ResizeBuffers and Present run on the
// same thread. Honest limitation (documented in the report, not just here): this is a stress test
// run from two real std::thread's hammering the renderer's public callback-handling entry points
// concurrently via FakeDx12Renderer's simulate_* helpers - it can catch a GROSS state corruption
// (the held_buffer_refs_ == rtv_count_ invariant below, which every code path that touches either
// field always writes together, going out of sync if interleaved writes from different calls land
// between each other) often enough across many iterations/runs to be worth having, but it is NOT a
// substitute for a real thread sanitizer or a real concurrent-DXGI-callback scenario: the absence of
// a failure here does not prove the absence of a race, only that this particular stress run did not
// expose one. No TSan build configuration exists in this project (checked scripts/test.sh/
// CMakeLists.txt) - see the report's "known limitations" section.
TEST(dx12_renderer_survives_concurrent_present_and_resize_buffers_without_corrupting_shared_state) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);

    constexpr int kIterations = 50000;
    std::vector<std::thread> threads;
    for (int t = 0; t < 2; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < kIterations; ++i) {
                r.simulate_present(1, S_OK);
            }
        });
    }
    for (int t = 0; t < 2; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < kIterations; ++i) {
                r.simulate_resize_buffers(1, /*before=*/true, 2, 1920, 1080);
                r.simulate_resize_buffers(1, /*before=*/false, 2, 1920, 1080);
            }
        });
    }
    for (auto& th : threads) th.join();

    // Every handle_before_present()/handle_resize_buffers() code path that touches either field
    // always writes BOTH held_buffer_refs_ and rtv_count_ to the same value in the same call - if
    // the state_mutex_ added by Fix 2 genuinely serializes these three entry points against each
    // other, this invariant must still hold after unsynchronized concurrent hammering; an
    // interleaved pair of partially-overlapping calls landing their writes to the two fields out of
    // order would violate it.
    CHECK_EQ(r.held_buffer_refs_for_test(), r.rtv_count_for_test());
    // The renderer must still be in a sane, recognized state - not stuck mid-teardown.
    CHECK(r.status() == RendererStatus::Active || r.status() == RendererStatus::Error);
}

// ---- I-4 (independent review, Important): Fix 3's "ignore an unrelated swap chain while bound"
// gate needs a liveness escape - otherwise a bound chain that silently dies (window
// recreated/destroyed on a display-mode change, or just never presents again for any other reason)
// permanently strands the renderer: every later, genuinely-legitimate chain (even for a different
// window) is ignored forever, status stays "Active" with nothing actually drawn.

TEST(dx12_renderer_allows_a_different_hwnd_swap_chain_to_take_over_after_the_bound_chain_goes_dead) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);

    // The bound window is destroyed (e.g. the game recreated its window on a display-mode/monitor
    // change) - no Present failure ever reported it, IsWindow() on the old hwnd now reports dead.
    r.set_bound_window_alive(false);

    const HWND other_hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x7777));
    r.simulate_create_swap_chain_for_hwnd(99, other_hwnd);
    r.simulate_present(99, S_OK);  // the game's real, new chain for the new window

    CHECK(r.current_swap_chain_for_test() == fake_swap_chain_base(99));  // took over, not ignored
    CHECK(r.status() == RendererStatus::Active);
}

TEST(dx12_renderer_allows_a_pending_chain_to_take_over_after_the_bound_chain_stops_presenting_for_a_while) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);

    const HWND other_hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x8888));
    r.simulate_create_swap_chain_for_hwnd(99, other_hwnd);

    // The bound chain (1) never presents again; chain 99 keeps trying every call. The old window is
    // still technically "alive" (IsWindow() true) - only the bounded-wait timeout can apply here.
    // Before the timeout elapses, 99 must still be ignored (same as plain Fix 3 behavior) - exactly
    // kBoundChainLivenessTimeoutCalls calls are allowed to go by ignored first.
    for (int i = 0; i < Dx12Renderer::kBoundChainLivenessTimeoutCalls; ++i) {
        r.simulate_present(99, S_OK);
    }
    CHECK(r.current_swap_chain_for_test() == fake_swap_chain_base(1));  // still the old binding

    r.simulate_present(99, S_OK);  // the call that crosses the timeout
    CHECK(r.current_swap_chain_for_test() == fake_swap_chain_base(99));
    CHECK(r.status() == RendererStatus::Active);
}

TEST(dx12_renderer_resets_the_liveness_timeout_whenever_the_bound_chain_itself_presents) {
    // A second, unrelated-but-coexisting overlay's own chain interleaving with ours must never trip
    // the liveness timeout as long as OUR bound chain keeps presenting too - only a truly dead/
    // replaced bound chain should ever trigger the escape.
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);

    const HWND other_hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x9999));
    r.simulate_create_swap_chain_for_hwnd(99, other_hwnd);

    // Interleave far more than the timeout's worth of calls, but our own bound chain (1) keeps
    // presenting every other call - the timeout must never fire.
    for (int i = 0; i < Dx12Renderer::kBoundChainLivenessTimeoutCalls * 3; ++i) {
        r.simulate_present(99, S_OK);
        r.simulate_present(1, S_OK);
    }
    CHECK(r.current_swap_chain_for_test() == fake_swap_chain_base(1));  // never knocked loose
    CHECK(r.status() == RendererStatus::Active);
}

// ---- I-5 (independent review, Important): status()/unavailable_reason() (public getters) and
// try_install()'s own set_status() calls must also be covered by state_mutex_ - not just the three
// handler entry points. On late injection (the normal startup case), the render thread's first
// Present can race a failing reinit's set_status(Error, ...) against try_install()'s own
// set_status() right after install() arms the hooks, both writing unavailable_reason_ (a
// std::string) concurrently; separately, trainer_entry.cpp calls status() right after install from
// a different thread than the one that will later call simulate_present()/handle_present(). This is
// a stress test, not a proof (same honest caveat as the Fix 2 concurrency test above: a narrow data
// race on adjacent string/enum writes is not reliably reproducible without a sanitizer, and no TSan
// build configuration exists in this project) - it is included anyway as regression coverage and
// documentation of the intended-safe usage pattern.
TEST(dx12_renderer_survives_concurrent_status_reads_and_present_resize_without_crashing) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);

    std::atomic<bool> stop{false};
    std::thread reader([&] {
        while (!stop.load(std::memory_order_relaxed)) {
            (void)r.status();
            (void)r.unavailable_reason();
        }
    });
    for (int i = 0; i < 20000; ++i) {
        r.simulate_present(1, (i % 97 == 0) ? E_FAIL : S_OK);
        if (i % 500 == 0) {
            r.simulate_resize_buffers(1, true, 2, 1920, 1080);
        }
    }
    stop.store(true, std::memory_order_relaxed);
    reader.join();
    // No crash/hang is the primary assertion; the renderer must also still be in a sane, recognized
    // state afterward.
    CHECK(r.status() == RendererStatus::Active || r.status() == RendererStatus::Error);
}

// ---- V1 focus-steal port (V1-audit task): is_exclusive_fullscreen() is the gate win32_input.cpp's
// foreground_action_on_menu_transition() consults before ever calling SetForegroundWindow() on the
// open-menu transition - see this method's own doc comment in dx12_renderer.hpp and win32_input.
// hpp's header comment for the full rationale. query_exclusive_fullscreen_state() (the real
// IDXGISwapChain::GetFullscreenState() call) is faked above since this file's swap-chain
// "pointers" are bare integers, never real COM objects.

TEST(dx12_renderer_is_exclusive_fullscreen_is_true_before_any_swap_chain_is_bound_conservative_default) {
    // Fix-loop round 1 (independent review, Important): flipped from an earlier version that
    // returned false here ("nothing bound, nothing at risk") - wrong, because the DXGI risk this
    // guards against belongs to the GAME's real swap chain, which can be in exclusive fullscreen
    // whether or not THIS renderer's own current_swap_chain_ happens to be bound right now (e.g.
    // mid-reinit or right after a failed Present). "Cannot determine" must default to assuming the
    // unsafe case, so the foreground steal is skipped rather than risked.
    FakeDx12Renderer r;
    CHECK(r.is_exclusive_fullscreen());
}

TEST(dx12_renderer_is_exclusive_fullscreen_matches_the_bound_swap_chains_fake_state) {
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);  // binds current_swap_chain_ to swap chain 1

    r.set_exclusive_fullscreen_for_test(false);
    CHECK(!r.is_exclusive_fullscreen());

    r.set_exclusive_fullscreen_for_test(true);
    CHECK(r.is_exclusive_fullscreen());

    r.set_exclusive_fullscreen_for_test(false);
    CHECK(!r.is_exclusive_fullscreen());
}

TEST(dx12_renderer_is_exclusive_fullscreen_goes_back_to_the_conservative_true_default_after_device_loss_unbinds_it) {
    // handle_present()'s device-removed branch clears current_swap_chain_ back to nullptr - once
    // that happens, is_exclusive_fullscreen() must fall back to its own "nothing bound" default
    // again (now `true`, fix-loop round 1 - see the test above), not keep reporting whatever the
    // now-gone chain last reported (false, in this test's setup).
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    r.set_exclusive_fullscreen_for_test(false);
    CHECK(!r.is_exclusive_fullscreen());

    const HRESULT device_removed = static_cast<HRESULT>(0x887A0005);
    r.simulate_present(1, device_removed);
    CHECK(r.is_exclusive_fullscreen());
}

TEST(dx12_renderer_set_multiplayer_source_stores_what_it_is_given) {
    Dx12Renderer r;
    CHECK(r.multiplayer_source_for_test() == nullptr);
    MultiplayerDataSource source;
    r.set_multiplayer_source(&source);
    CHECK(r.multiplayer_source_for_test() == &source);
    r.set_multiplayer_source(nullptr);
    CHECK(r.multiplayer_source_for_test() == nullptr);
}

TEST(dx12_renderer_set_item_browser_stores_what_it_is_given) {
    Dx12Renderer r;
    CHECK(r.item_browser_for_test() == nullptr);
    kt::items::ItemRepository repo;
    kt::render::ItemBrowserPanel panel(repo);
    r.set_item_browser(&panel);
    CHECK(r.item_browser_for_test() == &panel);
    r.set_item_browser(nullptr);
    CHECK(r.item_browser_for_test() == nullptr);
}

TEST(dx12_renderer_binds_a_swap_chain_created_before_the_hooks) {
    FakeDx12Renderer r;
    CHECK(r.try_install());
    r.set_existing_swap_chain_findable(true);
    r.simulate_present(1, S_OK);  // never seen by the creation hooks
    CHECK(r.status() == RendererStatus::Active);
    CHECK_EQ(r.reinit_calls_for_test(), 1);
}

TEST(dx12_renderer_keeps_looking_until_the_queue_of_an_existing_swap_chain_is_known) {
    FakeDx12Renderer r;
    CHECK(r.try_install());
    r.simulate_present(1, S_OK);
    CHECK(r.status() != RendererStatus::Active);
    r.set_existing_swap_chain_findable(true);
    for (int i = 0; i < 120; ++i) r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
}

// ResizeBuffers1 may hand the swap chain another queue: drawing on the old one is out of step.
TEST(dx12_renderer_follows_the_present_queue_given_to_resize_buffers1) {
    FakeDx12Renderer r;
    CHECK(r.try_install());
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    r.simulate_present_queue(1, 0x3000);
    r.simulate_present(1, DXGI_ERROR_DEVICE_REMOVED);  // forces a rebind of the same chain
    r.simulate_present(1, S_OK);
    CHECK_EQ(r.last_reinit_queue_for_test(), std::uintptr_t{0x3000});
}

// One queue per buffer (queue 0) cannot be drawn on: only this renderer's own chain is affected.
TEST(dx12_renderer_stops_drawing_when_its_own_chain_gets_a_queue_per_buffer) {
    FakeDx12Renderer r;
    CHECK(r.try_install());
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    r.simulate_present_queue(2, 0);  // somebody else's chain
    CHECK(r.status() == RendererStatus::Active);
    r.simulate_present_queue(1, 0);
    CHECK(r.status() == RendererStatus::Error);
    for (int i = 0; i < 200; ++i) r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Error);
    r.simulate_present_queue(1, 0x3000);  // back to a single queue: draws again
    for (int i = 0; i < 200; ++i) r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);
}

TEST(dx12_renderer_never_binds_a_pending_chain_that_got_a_queue_per_buffer) {
    FakeDx12Renderer r;
    CHECK(r.try_install());
    r.simulate_create_swap_chain(1);
    r.simulate_present_queue(1, 0);  // resized before its first frame
    for (int i = 0; i < 200; ++i) r.simulate_present(1, S_OK);
    CHECK_EQ(r.reinit_calls_for_test(), 0);
}

TEST(dx12_renderer_menu_cannot_be_opened_while_its_chain_cannot_be_drawn_on) {
    FakeDx12Renderer r;
    CHECK(r.try_install());
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    r.simulate_present_queue(1, 0);
    CHECK(!r.press_menu_key_for_test());
    r.simulate_present_queue(1, 0x3000);
    for (int i = 0; i < 200; ++i) r.simulate_present(1, S_OK);
    CHECK(r.press_menu_key_for_test());
}

TEST(dx12_renderer_can_take_over_a_pending_chain_that_went_back_to_one_queue) {
    FakeDx12Renderer r;
    CHECK(r.try_install());
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    r.simulate_create_swap_chain(2);
    r.simulate_present_queue(2, 0);
    r.simulate_present_queue(2, 0x3000);
    r.set_bound_window_alive(false);  // chain 1 is gone
    r.simulate_present(2, S_OK);
    CHECK_EQ(r.reinit_calls_for_test(), 2);
}

TEST(dx12_renderer_another_chain_recovering_does_not_unblock_the_menu) {
    FakeDx12Renderer r;
    CHECK(r.try_install());
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    r.simulate_create_swap_chain(2);
    r.simulate_present_queue(2, 0);
    r.simulate_present_queue(1, 0);
    r.simulate_present_queue(2, 0x3000);
    CHECK(!r.press_menu_key_for_test());
}
