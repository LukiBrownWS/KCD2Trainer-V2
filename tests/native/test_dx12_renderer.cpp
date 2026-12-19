// Dx12Renderer's device/swap-chain identity-tracking state machine, proven without a real GPU via
// FakeDx12Renderer: it overrides the seams that talk to kt::render::install() and real D3D12/ImGui
// (do_install/reinit_gpu_resources/release_gpu_resources/get_back_buffer_size/draw_frame), and
// drives the real, production handle_create_swap_chain/handle_before_present/handle_present
// methods via simulate_* helpers that stand in for the real trampoline callbacks. The live-GPU
// correctness of the real D3D12/ImGui calls (reinit_gpu_resources/draw_frame's actual bodies) is
// not exercised here - see Task 10's real-game run for that.
#include "render/dx12_renderer.hpp"
#include "test.hpp"

#include <cstdint>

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

protected:
    bool do_install(std::string& why) override {
        why = install_why_;
        return install_ok_;
    }
    void do_remove() override {}

    bool reinit_gpu_resources(HWND, ID3D12CommandQueue*, IDXGISwapChain1*, std::string& why) override {
        ++reinit_calls_;
        if (!reinit_ok_) {
            why = reinit_why_;
            return false;
        }
        return true;
    }
    void release_gpu_resources() override {}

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

private:
    bool install_ok_ = true;
    std::string install_why_;
    HWND fake_hwnd_ = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x1000));
    ID3D12CommandQueue* fake_queue_ = reinterpret_cast<ID3D12CommandQueue*>(static_cast<std::uintptr_t>(0x2000));
    int reinit_calls_ = 0;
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
};

}  // namespace

TEST(dx12_renderer_starts_as_not_implemented) {
    Dx12Renderer r;
    CHECK(r.status() == RendererStatus::NotImplemented);
    CHECK(!r.unavailable_reason().empty());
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
    FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    CHECK(r.status() == RendererStatus::Active);

    // A second, unrelated swap chain (id 99) has its own before_present-triggered reinit fail -
    // current_swap_chain_ is cleared and the specific failure reason is recorded.
    r.set_reinit_result(false, "simulated reinit failure for an unrelated swap chain");
    const HRESULT device_removed = static_cast<HRESULT>(0x887A0005);
    r.simulate_present(99, device_removed);
    CHECK(r.status() == RendererStatus::Error);
    // Finding I4: handle_present()'s device-lost branch must be filtered to is_bound_swap_chain() -
    // it must not run (and overwrite the reinit failure's own specific reason with a generic
    // "device lost" one) for a swap chain this renderer is not bound or pending-bound to.
    CHECK_EQ(r.unavailable_reason(), std::string("simulated reinit failure for an unrelated swap chain"));
}
