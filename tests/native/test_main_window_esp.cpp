// ESP-1: the ESP must be driven every frame regardless of the menu. This runs MainWindow::frame() against a
// real, headless ImGui context (no GPU backend) with a recording ESP source, and pins that set_request() is
// called whether the menu is closed or open - so the ESP cannot regress into being gated by the menu window
// or by which page is selected (set_request runs before, and independently of, draw_window).
#include "test.hpp"

#include <string>

#include <imgui.h>

#include "config/options.hpp"
#include "contracts/esp.hpp"
#include "render/input_toggle.hpp"
#include "render/main_window.hpp"
#include "render/renderer.hpp"

using namespace kt;
using namespace kt::render;

namespace {

struct RecordingEsp final : IEspSource {
    int calls = 0;
    EspRequest last;
    std::string unavailable_reason() const override { return {}; }
    void set_request(const EspRequest& r) override {
        ++calls;
        last = r;
    }
    EspFrame frame() const override {
        EspFrame f;
        f.valid = true;
        f.camera = {{0, 0, 1.7}, {0, 1, 0}, 60};
        f.entities = std::make_shared<const std::vector<EspEntity>>(std::vector<EspEntity>{{'p', {0, 10, 0}, "", "Jan"}});
        return f;
    }
};

struct Headless {
    Headless() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(1280, 720);
        io.DeltaTime = 1.0f / 60.0f;
        io.IniFilename = nullptr;  // do not write imgui.ini into the working directory
        io.LogFilename = nullptr;
        io.ConfigErrorRecoveryEnableAssert = false;
        unsigned char* px = nullptr;
        int w = 0, h = 0;
        io.Fonts->GetTexDataAsRGBA32(&px, &w, &h);
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
    }
    ~Headless() { ImGui::DestroyContext(); }
};

}  // namespace

TEST(main_window_drives_the_esp_whether_the_menu_is_open_or_closed) {
    Headless g;
    RecordingEsp esp;
    LiveOptions options;
    options.set("ui.menu_key", 0x2D);  // VK_INSERT, so on_key below opens the menu
    options.set("esp.enabled", 1);     // the ESP asks for people
    UiServices s;
    s.options = &options;
    s.esp = &esp;
    MainWindow win;
    MenuToggle toggle;

    const auto one_frame = [&] {
        ImGui::NewFrame();
        win.frame(s, toggle, 0, RendererStatus::Active);
        ImGui::Render();
    };

    // Menu closed: there is no menu window and no page at all, yet the ESP is still driven.
    CHECK(!toggle.is_open());
    one_frame();
    CHECK_EQ(esp.calls, 1);
    CHECK(esp.last.any() && esp.last.kinds.find('p') != std::string::npos);

    // Menu open (on the default page): the ESP is still driven, before/independently of the window.
    toggle.on_key(0x2D, true, false);
    CHECK(toggle.is_open());
    one_frame();
    CHECK_EQ(esp.calls, 2);
    CHECK(esp.last.any());

    // The request follows the options, not the menu state: turn the ESP off, it asks for nothing.
    options.set("esp.enabled", 0);
    one_frame();
    CHECK_EQ(esp.calls, 3);
    CHECK(!esp.last.any());
}
