// UI-3: MainWindow::frame() runs headlessly against a real (GPU-less) ImGui context, both inside a KCD:MP
// session and outside one, and draws without throwing - the menu window still gets content. This guards the
// Status-page rewrite and the removal of the companion card / diagnostics table / feature table against a
// regression in the frame path under either session state. The exact three-line Status content is pinned by
// test_status_page.cpp (status_page_lines), which is all draw_status() now renders.
#include "test.hpp"

#include <windows.h>

#include <imgui.h>
#include <imgui_internal.h>

#include "config/options.hpp"
#include "contracts/data_source.hpp"
#include "render/input_toggle.hpp"
#include "render/main_window.hpp"
#include "render/renderer.hpp"

using namespace kt;
using namespace kt::render;

namespace {

struct FakeMultiplayer final : IMultiplayerSource {
    MultiplayerState state;
    DataSourceStatus status() const override { return DataSourceStatus::Available; }
    std::string unavailable_reason() const override { return {}; }
    MultiplayerState get_multiplayer_state() const override { return state; }
};

struct Headless {
    Headless() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(1280, 720);
        io.DeltaTime = 1.0f / 60.0f;
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigErrorRecoveryEnableAssert = false;
        unsigned char* px = nullptr;
        int w = 0, h = 0;
        io.Fonts->GetTexDataAsRGBA32(&px, &w, &h);
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
    }
    ~Headless() { ImGui::DestroyContext(); }
};

// Runs one frame with the menu open and returns whether the menu window drew any content.
bool frame_draws(const UiServices& s, RendererStatus status) {
    MainWindow win;
    MenuToggle toggle;
    toggle.on_key(0x2D, true, false);  // VK_INSERT: open the menu
    ImGui::NewFrame();
    win.frame(s, toggle, 0, status);
    ImGui::Render();
    ImGuiWindow* menu = ImGui::FindWindowByName("KCD2Trainer-V2");
    return menu != nullptr && menu->DrawList->VtxBuffer.Size > 0;
}

}  // namespace

TEST(main_window_frame_draws_outside_a_kcdmp_session) {
    Headless g;
    LiveOptions options;
    options.set("ui.menu_key", 0x2D);
    UiServices s;
    s.options = &options;
    CHECK(frame_draws(s, RendererStatus::Active));
}

TEST(main_window_frame_draws_in_a_kcdmp_session) {
    Headless g;
    LiveOptions options;
    options.set("ui.menu_key", 0x2D);
    FakeMultiplayer mp;
    mp.state.is_multiplayer = true;
    mp.state.client_version = "0.54.0";
    UiServices s;
    s.options = &options;
    s.multiplayer = &mp;
    s.player_state = &mp;
    CHECK(frame_draws(s, RendererStatus::Active));
}
