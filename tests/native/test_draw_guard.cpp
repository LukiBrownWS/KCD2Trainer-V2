// ESP-1: draw_in_boundary() must swallow an exception thrown mid-draw AND rewind ImGui's stacks, so a
// failing section leaves no half-open window / unbalanced id stack behind and the exception never reaches
// DrawLatch. Runs against a real, headless ImGui context (no GPU backend).
#include "test.hpp"

#include <stdexcept>
#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include "render/draw_guard.hpp"

using namespace kt::render;

namespace {
// A headless ImGui frame: a context with a built font atlas and a display size, between NewFrame/Render.
struct HeadlessImGui {
    HeadlessImGui() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(1280, 720);
        io.DeltaTime = 1.0f / 60.0f;
        io.IniFilename = nullptr;  // do not write imgui.ini into the working directory
        io.LogFilename = nullptr;
        io.ConfigErrorRecoveryEnableAssert = false;  // a recoverable error must never abort() the test
        unsigned char* pixels = nullptr;
        int w = 0, h = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
    }
    ~HeadlessImGui() { ImGui::DestroyContext(); }
};
int window_stack() { return ImGui::GetCurrentContext()->CurrentWindowStack.Size; }
}  // namespace

TEST(draw_in_boundary_runs_a_clean_body_and_reports_no_error) {
    HeadlessImGui g;
    ImGui::NewFrame();
    int ran = 0;
    const std::string why = draw_in_boundary([&] { ImGui::TextUnformatted("hello"); ++ran; });
    CHECK(why.empty());
    CHECK_EQ(ran, 1);
    ImGui::Render();
}

TEST(draw_in_boundary_recovers_the_imgui_stack_after_a_page_throws) {
    HeadlessImGui g;
    ImGui::NewFrame();
    ImGui::Begin("root");
    const int before = window_stack();
    const std::string why = draw_in_boundary([] {
        ImGui::BeginChild("page", ImVec2(100, 100));
        ImGui::PushID("deep");
        ImGui::BeginGroup();
        throw std::runtime_error("boom");  // a page blows up half way through its content
    });
    CHECK_EQ(why, std::string("boom"));          // the reason is carried back
    CHECK_EQ(window_stack(), before);            // the child window was rewound: no leak onto the stack
    // a clean boundary afterwards still draws: the context was not left poisoned
    CHECK(draw_in_boundary([] { ImGui::TextUnformatted("still works"); }).empty());
    ImGui::End();
    ImGui::Render();  // reaching Render() without an assert/crash is itself the proof the frame is balanced
}

TEST(draw_in_boundary_reports_a_reason_for_a_non_std_throw) {
    HeadlessImGui g;
    ImGui::NewFrame();
    ImGui::Begin("root");
    const std::string why = draw_in_boundary([] {
        ImGui::BeginChild("page", ImVec2(50, 50));
        throw 42;  // not a std::exception
    });
    CHECK(!why.empty());
    ImGui::End();
    ImGui::Render();
}
