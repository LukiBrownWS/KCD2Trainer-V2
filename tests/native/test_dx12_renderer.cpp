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

protected:
    bool do_install(std::string& why) override {
        why = install_why_;
        return install_ok_;
    }
    void do_remove() override {}

    bool reinit_gpu_resources(HWND, ID3D12CommandQueue*, IDXGISwapChain1*, std::string&) override {
        ++reinit_calls_;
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
