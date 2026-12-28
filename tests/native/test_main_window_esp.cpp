// ESP-1: the ESP must be driven every frame regardless of the menu. This runs MainWindow::frame() against a
// real, headless ImGui context (no GPU backend) with a recording ESP source, and pins that set_request() is
// called whether the menu is closed or open - so the ESP cannot regress into being gated by the menu window
// or by which page is selected (set_request runs before, and independently of, draw_window).
#include "test.hpp"

#include <windows.h>

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "config/options.hpp"
#include "contracts/esp.hpp"
#include "core/log.hpp"
#include "core/paths.hpp"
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

// INDEP-3: a provider that throws from one chosen call (frame, set_request or unavailable_reason). When it
// stops throwing it behaves like RecordingEsp, so recovery can be driven in the same test.
struct ThrowingEsp final : IEspSource {
    enum class Where { Frame, SetRequest, Reason };
    Where where = Where::Frame;
    bool throwing = true;
    mutable int frame_calls = 0;
    int set_calls = 0;
    EspRequest last;
    std::string unavailable_reason() const override {
        if (throwing && where == Where::Reason) throw std::runtime_error("esp reason boom");
        return {};
    }
    void set_request(const EspRequest& r) override {
        ++set_calls;
        last = r;
        if (throwing && where == Where::SetRequest) throw std::runtime_error("esp set_request boom");
    }
    EspFrame frame() const override {
        ++frame_calls;
        if (throwing && where == Where::Frame) throw std::runtime_error("esp frame boom");
        EspFrame f;
        f.valid = true;
        f.camera = {{0, 0, 1.7}, {0, 1, 0}, 60};
        f.entities = std::make_shared<const std::vector<EspEntity>>(std::vector<EspEntity>{{'p', {0, 10, 0}, "", "Jan"}});
        return f;
    }
};

std::size_t count_occurrences(const std::string& haystack, const std::string& needle) {
    std::size_t n = 0, at = 0;
    while ((at = haystack.find(needle, at)) != std::string::npos) ++n, at += needle.size();
    return n;
}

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

namespace {
// Builds the services + window used by the isolation tests; the menu is open on the ESP page by default.
struct Fixture {
    LiveOptions options;
    UiServices s;
    MainWindow win;
    MenuToggle toggle;
    Fixture(ThrowingEsp& esp, bool menu_open = true) {
        options.set("ui.menu_key", 0x2D);
        options.set("esp.enabled", 1);  // the ESP asks for people
        options.set("cross.enabled", 1);
        options.set("cross.size", 12);
        s.options = &options;
        s.esp = &esp;
        if (menu_open) toggle.on_key(0x2D, true, false);
    }
    // Runs one frame and returns the background draw list's vertex count for that frame.
    int one_frame() {
        ImGui::NewFrame();
        win.frame(s, toggle, 0, RendererStatus::Active);
        const int bg = ImGui::GetBackgroundDrawList()->VtxBuffer.Size;
        ImGui::Render();
        return bg;
    }
};
}  // namespace

TEST(esp_exception_in_frame_never_leaves_main_window_and_menu_and_crosshair_still_draw) {
    Headless g;
    ThrowingEsp esp;
    esp.where = ThrowingEsp::Where::Frame;
    Fixture f(esp);

    // The throwing ESP frame must not escape MainWindow::frame; the menu and crosshair draw in the SAME
    // frame. draw_in_boundary is not expected to throw either, so reaching here at all is the first check.
    const int with_cross = f.one_frame();
    ImGuiWindow* menu = ImGui::FindWindowByName("KCD2Trainer-V2");
    CHECK(menu != nullptr && menu->DrawList->VtxBuffer.Size > 0);  // the menu really drew content

    // The crosshair really drew: with it off the only background content is the ESP error status, with it on
    // there is strictly more (the crosshair lines) - so the ESP exception did not suppress the crosshair.
    f.options.set("cross.enabled", 0);
    const int without_cross = f.one_frame();
    CHECK(with_cross > without_cross);

    // The status carries the concrete reason from the exception, not a stale line.
    CHECK(f.win.esp_status().find("esp frame boom") != std::string::npos);
    CHECK(f.win.esp_status().find("błąd") != std::string::npos);
}

TEST(esp_exception_in_set_request_and_in_unavailable_reason_are_both_contained) {
    for (const auto where : {ThrowingEsp::Where::SetRequest, ThrowingEsp::Where::Reason}) {
        Headless g;
        ThrowingEsp esp;
        esp.where = where;
        Fixture f(esp);
        f.one_frame();  // must not throw out of frame()
        ImGuiWindow* menu = ImGui::FindWindowByName("KCD2Trainer-V2");
        CHECK(menu != nullptr && menu->DrawList->VtxBuffer.Size > 0);
        CHECK(f.win.esp_status().find("błąd") != std::string::npos);
    }
}

TEST(a_repeating_esp_exception_is_logged_once_over_many_frames) {
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring logp = std::wstring(tmp) + L"test_esp_overlay_log_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
                              std::to_wstring(GetTickCount64()) + L".log";
    kt::log::open(logp);
    {
        Headless g;
        ThrowingEsp esp;
        esp.where = ThrowingEsp::Where::Frame;
        Fixture f(esp, /*menu_open=*/false);
        for (int i = 0; i < 100; ++i) f.one_frame();
    }
    kt::log::close();
    std::string text;
    CHECK(paths::read_file(logp, text));
    CHECK_EQ(count_occurrences(text, "overlay: esp threw"), std::size_t(1));  // one entry for 100 identical failures
    DeleteFileW(logp.c_str());
}

TEST(esp_recovers_on_its_own_once_the_provider_stops_throwing) {
    Headless g;
    ThrowingEsp esp;
    esp.where = ThrowingEsp::Where::Frame;
    Fixture f(esp);
    f.one_frame();
    CHECK(f.win.esp_status().find("błąd") != std::string::npos);  // failing

    esp.throwing = false;       // the provider is healthy again
    const int before = esp.frame_calls;
    f.one_frame();              // the ESP tries every frame, so it comes back on its own
    CHECK(esp.frame_calls > before);
    CHECK(f.win.esp_status().find("błąd") == std::string::npos);     // back to an ordinary status
    CHECK(f.win.esp_status().rfind("ESP:", 0) == 0);                 // ...the normal "ESP: N obiektów..." line
}
